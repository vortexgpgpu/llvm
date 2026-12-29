//===- SlotIndexesTest.cpp - SlotIndexes range checkpoint tests -----------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#include "llvm/CodeGen/SlotIndexes.h"
#include "llvm/ADT/STLExtras.h"
#include "llvm/CodeGen/CodeGenTargetMachineImpl.h"
#include "llvm/CodeGen/MachineBasicBlock.h"
#include "llvm/CodeGen/MachineFunction.h"
#include "llvm/CodeGen/MachineModuleInfo.h"
#include "llvm/CodeGen/TargetFrameLowering.h"
#include "llvm/CodeGen/TargetInstrInfo.h"
#include "llvm/CodeGen/TargetLowering.h"
#include "llvm/CodeGen/TargetSubtargetInfo.h"
#include "llvm/IR/Module.h"
#include "llvm/MC/TargetRegistry.h"
#include "llvm/Support/raw_ostream.h"
#include "llvm/Target/TargetOptions.h"
#include "gtest/gtest.h"

using namespace llvm;

namespace {
// Include helper functions to ease the manipulation of MachineFunctions.
#include "MFCommon.inc"

class SlotIndexesTest : public testing::Test {
protected:
  LLVMContext Ctx;
  Module Mod{"Module", Ctx};
  std::unique_ptr<MachineFunction> MF = createMachineFunction(Ctx, Mod);
  MCInstrDesc MCID = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
  MachineBasicBlock *MBB = nullptr;
  SmallVector<MachineInstr *, 16> MIs;

  // A function of one block of N instructions, followed by a second block of
  // two, so that renumbering can run past the first block.
  void build(unsigned N) {
    MBB = MF->CreateMachineBasicBlock();
    MF->push_back(MBB);
    for (unsigned I = 0; I < N; ++I) {
      MachineInstr *MI = MF->CreateMachineInstr(MCID, DebugLoc());
      MBB->push_back(MI);
      MIs.push_back(MI);
    }
    MachineBasicBlock *Next = MF->CreateMachineBasicBlock();
    MF->push_back(Next);
    for (unsigned I = 0; I < 2; ++I)
      Next->push_back(MF->CreateMachineInstr(MCID, DebugLoc()));
    MBB->addSuccessor(Next);
  }

  // The index list, entry by entry (the entries' numbers and instructions),
  // and each instruction's index.
  std::string state(const SlotIndexes &SI) const {
    std::string S;
    raw_string_ostream OS(S);
    const MachineBasicBlock &Last = MF->back();
    for (SlotIndex I = SI.getMBBStartIdx(&MF->front()),
                   E = SI.getMBBEndIdx(&Last);
         I != E; I = I.getNextIndex()) {
      OS << I;
      if (const MachineInstr *MI = SI.getInstructionFromIndex(I))
        OS << '#' << (is_contained(MIs, MI) ? find(MIs, MI) - MIs.begin() : -1);
      OS << ' ';
    }
    OS << "| ";
    for (const MachineInstr *MI : MIs)
      OS << SI.getInstructionIndex(*MI) << ' ';
    return S;
  }

  // What LiveIntervals::handleMove does to the indexes of a moved
  // instruction.
  void moveBefore(SlotIndexes &SI, MachineInstr *MI,
                  MachineBasicBlock::iterator Where) {
    MBB->splice(Where, MBB, MI->getIterator());
    SI.removeMachineInstrFromMaps(*MI);
    SI.insertMachineInstrInMaps(*MI);
  }

  // Puts the instructions [First, Last] back in their order, from the top of
  // the range, as a reverted reordering does.
  void putBack(SlotIndexes &SI, unsigned First, unsigned Last) {
    MachineBasicBlock::iterator Pos = MIs[First]->getIterator();
    for (MachineInstr *MI :
         make_range(MIs.begin() + First, MIs.begin() + Last + 1)) {
      if (MI->getIterator() != Pos)
        moveBefore(SI, MI, Pos);
      Pos = std::next(MI->getIterator());
    }
  }
};

// Instructions moved within a range and put back in their order get new
// entries and numbers; restoreRange gives the index list back as it was.
TEST_F(SlotIndexesTest, RestoreRange) {
  build(8);
  SlotIndexes SI(*MF);
  std::string Before = state(SI);

  SlotIndexes::RangeCheckpoint C;
  SI.checkpointRange(MBB, MIs[2]->getIterator(), MIs[6]->getIterator(), C);
  EXPECT_TRUE(C.isActive());
  // Reverse the range [2, 5], then put it back.
  for (unsigned I = 3; I <= 5; ++I)
    moveBefore(SI, MIs[I], MIs[2]->getIterator());
  putBack(SI, 2, 5);
  EXPECT_NE(state(SI), Before);
  SI.restoreRange(C);
  EXPECT_FALSE(C.isActive());
  EXPECT_EQ(state(SI), Before);
}

// Moves that use up the gaps between the numbers make SlotIndexes renumber
// the entries that follow, past the range if need be; restoreRange puts those
// numbers back too.
TEST_F(SlotIndexesTest, RestoreRangeAfterRenumbering) {
  build(6);
  SlotIndexes SI(*MF);
  std::string Before = state(SI);
  auto Number = [&](const MachineInstr *MI) {
    std::string S;
    raw_string_ostream(S) << SI.getInstructionIndex(*MI);
    return S;
  };
  std::string Outside = Number(MIs[5]);

  SlotIndexes::RangeCheckpoint C;
  SI.checkpointRange(MBB, MIs[1]->getIterator(), MIs[4]->getIterator(), C);
  // Each move of the range's last instruction in front of the one before it
  // takes a number between the two, until a gap runs out and the list
  // renumbers the entries after the range.
  unsigned K = 0;
  for (; K < 1000 && Number(MIs[5]) == Outside; ++K) {
    moveBefore(SI, MIs[3], MIs[2]->getIterator());
    moveBefore(SI, MIs[2], MIs[3]->getIterator());
  }
  ASSERT_LT(K, 1000u);
  putBack(SI, 1, 3);
  SI.restoreRange(C);
  EXPECT_EQ(Number(MIs[5]), Outside);
  EXPECT_EQ(state(SI), Before);
}

// A checkpoint discarded leaves the indexes as the moves made them, and the
// renumbering is no longer recorded.
TEST_F(SlotIndexesTest, DiscardCheckpoint) {
  build(4);
  SlotIndexes SI(*MF);

  SlotIndexes::RangeCheckpoint C;
  SI.checkpointRange(MBB, MIs[0]->getIterator(), MBB->end(), C);
  moveBefore(SI, MIs[3], MIs[0]->getIterator());
  std::string Moved = state(SI);
  SI.discardCheckpoint(C);
  EXPECT_FALSE(C.isActive());
  EXPECT_EQ(state(SI), Moved);

  // A new checkpoint can be taken once the previous one ended.
  SlotIndexes::RangeCheckpoint C2;
  SI.checkpointRange(MBB, MIs[3]->getIterator(), MBB->end(), C2);
  SI.discardCheckpoint(C2);
}

} // end namespace
