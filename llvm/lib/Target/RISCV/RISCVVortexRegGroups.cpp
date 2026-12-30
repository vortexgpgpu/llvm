//===-- RISCVVortexRegGroups.cpp - Window groups for register arrays ------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// An array kept in registers after full unrolling and SROA (a sorting
// network's keys, a multi-word integer's limbs, a hash state) spreads over
// every register window: the allocator gives each element's successive values
// whatever register is free, so an instruction that combines two elements
// names two windows and needs a window write. With at least two windows above
// window zero, SROA annotates each value it stores into a promoted slice of an aggregate
// with !alloca.slot (TargetTransformInfo::shouldAnnotateAllocaSlots), and
// instruction selection notes the slot of each virtual register
// (MachineFunction::getVRegAllocaSlots). This pass turns the slots into
// register groups: consecutive slices form a chunk that fits one window, a
// value computed only from one chunk's values joins that chunk, and each chunk
// gets a window of its own, from the highest window down, away from the
// low-first allocation of everything else. Only arrays that are mostly
// combined with themselves are grouped; an array combined mostly with outside
// values would only move its straddles. The allocation hints then prefer the
// chunk's window (RISCVRegisterInfo::getRegAllocationHints).
//
//===----------------------------------------------------------------------===//

#include "RISCV.h"
#include "RISCVMachineFunctionInfo.h"
#include "RISCVSubtarget.h"
#include "llvm/ADT/DenseSet.h"
#include "llvm/ADT/SmallSet.h"
#include "llvm/ADT/Statistic.h"
#include "llvm/CodeGen/MachineFunctionPass.h"
#include "llvm/CodeGen/MachineRegisterInfo.h"
#include "llvm/IR/Constants.h"
#include "llvm/IR/Metadata.h"
#include "llvm/Support/Debug.h"

using namespace llvm;

#define DEBUG_TYPE "riscv-vortex-group-regs"
#define PASS_NAME "RISC-V Vortex register window groups"

STATISTIC(NumSlotRegs, "Number of virtual registers with an !alloca.slot");
STATISTIC(NumGrouped, "Number of virtual registers given a register group");

/// Fewest promoted slices an aggregate needs to form groups: a small struct
/// is left to the allocator.
static constexpr unsigned MinSlices = 24;
/// Bytes of consecutive slices that form one group (one window).
static constexpr unsigned ChunkBytes = 64;

namespace {

class RISCVVortexRegGroups : public MachineFunctionPass {
public:
  static char ID;
  RISCVVortexRegGroups() : MachineFunctionPass(ID) {}
  bool runOnMachineFunction(MachineFunction &MF) override;
  StringRef getPassName() const override { return PASS_NAME; }
  void getAnalysisUsage(AnalysisUsage &AU) const override {
    AU.setPreservesAll();
    MachineFunctionPass::getAnalysisUsage(AU);
  }
};

} // end anonymous namespace

char RISCVVortexRegGroups::ID = 0;
INITIALIZE_PASS(RISCVVortexRegGroups, DEBUG_TYPE, PASS_NAME, false, false)

FunctionPass *llvm::createRISCVVortexRegGroupsPass() {
  return new RISCVVortexRegGroups();
}

/// The chunk key of a slice: the aggregate number and the slice offset in
/// units of ChunkBytes.
static unsigned chunkKey(unsigned Aggregate, unsigned Offset) {
  return Aggregate << 16 | Offset / ChunkBytes;
}

/// The chunk MI's result joins from the virtual registers it reads: for a
/// PHI or a copy (an array element carried around a loop) the first source
/// in a chunk, for any other instruction the chunk all its sources share.
static std::optional<unsigned>
sourceChunk(const MachineInstr &MI,
            const DenseMap<Register, unsigned> &Chunks) {
  bool Carry = MI.isPHI() || MI.isCopy();
  std::optional<unsigned> Common;
  for (const MachineOperand &MO : MI.uses()) {
    if (!MO.isReg() || !MO.getReg().isVirtual())
      continue;
    auto It = Chunks.find(MO.getReg());
    if (Carry && It != Chunks.end())
      return It->second;
    if (Carry)
      continue;
    if (It == Chunks.end() || (Common && *Common != It->second))
      return std::nullopt;
    Common = It->second;
  }
  return Common;
}

/// Whether aggregate Group (Members maps each value of an aggregate to the
/// aggregate) is mostly combined with itself: some instructions read two of
/// its values, at least as many as read one of them with a value of no
/// aggregate (loads and stores, which only address memory with the other
/// value, do not count).
static bool isMostlyInternal(const MachineFunction &MF,
                             const DenseMap<Register, unsigned> &Members,
                             unsigned Group) {
  unsigned Internal = 0, External = 0;
  for (const MachineBasicBlock &MBB : MF)
    for (const MachineInstr &MI : MBB) {
      if (MI.isCopy() || MI.isPHI() || MI.mayLoadOrStore())
        continue;
      unsigned In = 0, Out = 0;
      for (const MachineOperand &MO : MI.uses()) {
        if (!MO.isReg() || !MO.getReg().isVirtual())
          continue;
        auto It = Members.find(MO.getReg());
        if (It == Members.end())
          ++Out;
        else
          In += It->second == Group;
      }
      Internal += In >= 2;
      External += In == 1 && Out > 0;
    }
  LLVM_DEBUG(dbgs() << MF.getName() << ": aggregate " << Group << " internal "
                    << Internal << " external " << External << '\n');
  return Internal > 0 && Internal >= External;
}

bool RISCVVortexRegGroups::runOnMachineFunction(MachineFunction &MF) {
  if (MF.getVRegAllocaSlots().empty())
    return false;
  // The aggregate and offset of each virtual register's slot.
  DenseMap<Register, std::pair<unsigned, unsigned>> SlotOf;
  DenseMap<unsigned, SmallSet<unsigned, 32>> Slices;
  for (auto &[Reg, MD] : MF.getVRegAllocaSlots()) {
    auto *Aggregate = mdconst::dyn_extract<ConstantInt>(MD->getOperand(0));
    auto *Offset = mdconst::dyn_extract<ConstantInt>(MD->getOperand(1));
    if (!Aggregate || !Offset)
      continue;
    SlotOf[Reg] = {unsigned(Aggregate->getZExtValue()),
                   unsigned(Offset->getZExtValue())};
    Slices[Aggregate->getZExtValue()].insert(Offset->getZExtValue());
    ++NumSlotRegs;
  }
  MF.clearVRegAllocaSlots();
  // With one window above window zero there is no window to choose. A chunk
  // fills a window, so a partly used last window takes none.
  unsigned Windows =
      RISCV::getVortexMaxRegs(MF.getSubtarget<RISCVSubtarget>()) / 32;
  if (Windows < 3)
    return false;
  DenseSet<unsigned> Grouped;
  for (auto &[Aggregate, Offsets] : Slices)
    if (Offsets.size() >= MinSlices)
      Grouped.insert(Aggregate);
  // Slot values, then values computed from one chunk only, in program order
  // so a chain of such values joins its chunk; sweep again so a PHI joins the
  // chunk of the value its loop's back edge carries.
  DenseMap<Register, unsigned> Chunks;
  for (bool Grew = true; Grew;) {
    Grew = false;
    for (MachineBasicBlock &MBB : MF) {
      for (MachineInstr &MI : MBB) {
        std::optional<unsigned> Source;
        if (!MI.isCall() && !MI.isInlineAsm())
          Source = sourceChunk(MI, Chunks);
        for (const MachineOperand &MO : MI.defs()) {
          if (!MO.isReg() || !MO.getReg().isVirtual())
            continue;
          std::optional<unsigned> C = Source;
          auto It = SlotOf.find(MO.getReg());
          if (It != SlotOf.end() && Grouped.contains(It->second.first))
            C = chunkKey(It->second.first, It->second.second);
          if (C && Chunks.try_emplace(MO.getReg(), *C).second)
            Grew = true;
        }
      }
    }
  }
  // Keep the aggregates whose values (with those computed from them) are
  // combined with each other at least as often as with outside values.
  DenseMap<Register, unsigned> Members;
  for (auto &[Reg, C] : Chunks)
    Members[Reg] = C >> 16;
  DenseSet<unsigned> Internal;
  for (unsigned Aggregate : Grouped)
    if (isMostlyInternal(MF, Members, Aggregate))
      Internal.insert(Aggregate);
  SmallVector<Register, 32> Dropped;
  for (auto &[Reg, C] : Chunks)
    if (!Internal.contains(C >> 16))
      Dropped.push_back(Reg);
  for (Register Reg : Dropped)
    Chunks.erase(Reg);
  NumGrouped += Chunks.size();
  if (Chunks.empty())
    return false;
  // One window per chunk, from the highest window down, round robin over
  // windows 1..Windows-1, in chunk order (deterministic).
  SmallVector<unsigned, 16> Keys;
  for (auto &[Reg, C] : Chunks)
    Keys.push_back(C);
  llvm::sort(Keys);
  Keys.erase(llvm::unique(Keys), Keys.end());
  DenseMap<unsigned, unsigned> Window;
  for (unsigned I = 0, E = Keys.size(); I != E; ++I)
    Window[Keys[I]] = Windows - 1 - I % (Windows - 1);
  MF.getInfo<RISCVMachineFunctionInfo>()->setVortexGroups(std::move(Chunks),
                                                          std::move(Window));
  return false;
}
