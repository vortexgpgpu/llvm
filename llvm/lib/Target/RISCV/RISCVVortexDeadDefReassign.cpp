//===-- RISCVVortexDeadDefReassign.cpp - Keep dead defs off near writes ---===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// A Vortex warp issues in order behind a scoreboard that holds an instruction
// while a register it writes is still pending from an earlier instruction
// (an output dependence), as it does for a register it reads. A write is
// pending until its producer commits, so the next write of a register waits
// out the latency of the last one even when nothing reads that value: a load
// into the register a CSR read just wrote issues only once the CSR read
// commits, where a load into another register issues in the next slot.
//
// A value read later already orders that next write behind its reads, but a
// dead value (the output of a volatile inline asm statement nothing reads, as
// a work-item builtin leaves for the dimensions a kernel does not use) holds
// its register for nothing. The allocator sees a dead def's interval end at
// the def and gives the register to the next value, often the very next
// instruction's. Once every value has a register, this pass moves each dead
// def that an instruction writing the same register follows within the
// def's latency, or that follows a dead write of its register still in
// flight, to a register where neither happens. The scans follow the control
// flow into the blocks before and after the def's, on the worst path. A dead
// value has no readers, so the move changes no other instruction and no bank
// conflict. Like the bank reassignment, it stays in the value's 32-register
// block, so no window prefix is added, and never takes a callee-saved
// register nothing uses yet.
//
// Distances are counted in the instructions as they stand after allocation:
// the identity copies the rewriter deletes and the window writes the window
// pass inserts later move the real distance by those instructions.
//
//===----------------------------------------------------------------------===//

#include "RISCV.h"
#include "RISCVRegisterInfo.h"
#include "RISCVSubtarget.h"
#include "RISCVVortexAssignment.h"
#include "llvm/ADT/DenseMap.h"
#include "llvm/ADT/Statistic.h"
#include "llvm/CodeGen/LiveIntervals.h"
#include "llvm/CodeGen/LiveRegMatrix.h"
#include "llvm/CodeGen/MachineFunctionPass.h"
#include "llvm/CodeGen/RegisterClassInfo.h"
#include "llvm/CodeGen/TargetSchedule.h"
#include "llvm/CodeGen/VirtRegMap.h"
#include "llvm/InitializePasses.h"
#include "llvm/Support/Debug.h"

using namespace llvm;

#define DEBUG_TYPE "riscv-vortex-dead-def-reassign"
#define PASS_NAME "RISC-V Vortex dead definition reassignment"

STATISTIC(NumReassigned,
          "Number of dead definitions moved to another register");

static cl::opt<bool> EnableDeadDefReassign(
    "riscv-vortex-enable-dead-def-reassign", cl::Hidden, cl::init(true),
    cl::desc("Move dead register definitions after allocation so that no "
             "nearby write of the same register waits for them on the Vortex "
             "scoreboard"));

namespace {

// How far back a write can still be in flight, in issue slots: past the
// longest latency of the model (an XLEN 64 division).
constexpr unsigned MaxLookBack = 16;
// How many blocks a scan follows past the def's own.
constexpr unsigned MaxBlocks = 4;

class RISCVVortexDeadDefReassign : public MachineFunctionPass {
  const RISCVRegisterInfo *TRI = nullptr;
  const MachineRegisterInfo *MRI = nullptr;
  VirtRegMap *VRM = nullptr;
  LiveIntervals *LIS = nullptr;
  RegisterClassInfo RCI;
  TargetSchedModel SchedModel;
  VortexAssignment Asg;

  using Assignment = VortexAssignment::Moves;

  // The blocks a scan entered, by depth, with the shortest distance it
  // entered them at. A scan's wait only grows with a shorter distance and
  // more depth left, so an entry no shorter and no shallower than an earlier
  // one finds nothing new: skipping it keeps the result and bounds the scan
  // to a few entries per block whatever the fan-out of the CFG.
  using Visited =
      DenseMap<std::pair<const MachineBasicBlock *, unsigned>, unsigned>;
  static bool enter(Visited &Seen, const MachineBasicBlock &MBB, unsigned Dist,
                    unsigned Depth);

  // The register MO names, with the registers of Moves moved; none for an
  // unassigned virtual register.
  MCRegister physOf(const MachineOperand &MO, Assignment Moves) const {
    Register Reg = MO.getReg();
    if (Reg.isPhysical())
      return Reg.asMCReg();
    if (!Reg.isVirtual() || !VRM->hasPhys(Reg))
      return MCRegister();
    return Asg.physOf(Reg, Moves);
  }

  bool touches(const MachineInstr &MI, MCRegister Phys, bool Defs,
               Assignment Moves) const {
    for (const MachineOperand &MO : MI.operands()) {
      if (!MO.isReg() || !MO.getReg() || MO.isDef() != Defs ||
          (!Defs && MO.isUndef()))
        continue;
      MCRegister R = physOf(MO, Moves);
      if (R && TRI->regsOverlap(R, Phys))
        return true;
    }
    return false;
  }

  unsigned latency(const MachineInstr &MI) const {
    return std::max(1u, SchedModel.computeInstrLatency(&MI));
  }

  // Issue slots lost to output dependences on Phys if Def's dead value were
  // in Phys, with the registers of Moves moved: the next write of Phys before
  // Def completes, and Def behind an earlier dead write of Phys in flight.
  unsigned stalls(const MachineInstr &Def, MCRegister Phys,
                  Assignment Moves) const;
  unsigned waitOfNextWrite(const MachineBasicBlock &MBB,
                           MachineBasicBlock::const_iterator I, MCRegister Phys,
                           Assignment Moves, unsigned Lat, unsigned Dist,
                           unsigned Depth, Visited &Seen) const;
  unsigned waitForLastWrite(const MachineBasicBlock &MBB,
                            MachineBasicBlock::const_reverse_iterator I,
                            MCRegister Phys, Assignment Moves, unsigned Dist,
                            unsigned Depth, Visited &Seen) const;

  bool tryMove(MachineInstr &Def, Register Reg);

public:
  static char ID;
  RISCVVortexDeadDefReassign() : MachineFunctionPass(ID) {}

  bool runOnMachineFunction(MachineFunction &MF) override;

  StringRef getPassName() const override { return PASS_NAME; }

  void getAnalysisUsage(AnalysisUsage &AU) const override {
    AU.addRequired<LiveIntervalsWrapperPass>();
    AU.addRequired<VirtRegMapWrapperLegacy>();
    AU.addRequired<LiveRegMatrixWrapperLegacy>();
    AU.setPreservesAll();
    MachineFunctionPass::getAnalysisUsage(AU);
  }
};

} // end anonymous namespace

char RISCVVortexDeadDefReassign::ID = 0;

INITIALIZE_PASS_BEGIN(RISCVVortexDeadDefReassign, DEBUG_TYPE, PASS_NAME, false,
                      false)
INITIALIZE_PASS_DEPENDENCY(LiveIntervalsWrapperPass)
INITIALIZE_PASS_DEPENDENCY(VirtRegMapWrapperLegacy)
INITIALIZE_PASS_DEPENDENCY(LiveRegMatrixWrapperLegacy)
INITIALIZE_PASS_END(RISCVVortexDeadDefReassign, DEBUG_TYPE, PASS_NAME, false,
                    false)

FunctionPass *llvm::createRISCVVortexDeadDefReassignPass() {
  return new RISCVVortexDeadDefReassign();
}

bool RISCVVortexDeadDefReassign::enter(Visited &Seen,
                                       const MachineBasicBlock &MBB,
                                       unsigned Dist, unsigned Depth) {
  for (unsigned D = 0; D <= Depth; ++D) {
    auto It = Seen.find({&MBB, D});
    if (It != Seen.end() && It->second <= Dist)
      return false;
  }
  auto [It, New] = Seen.try_emplace({&MBB, Depth}, Dist);
  if (!New)
    It->second = std::min(It->second, Dist);
  return true;
}

// The issue slots the next write of Phys after I, at distance Dist from a
// producer of latency Lat, waits for that producer; on into the successors
// when the block ends, taking the worst path.
unsigned RISCVVortexDeadDefReassign::waitOfNextWrite(
    const MachineBasicBlock &MBB, MachineBasicBlock::const_iterator I,
    MCRegister Phys, Assignment Moves, unsigned Lat, unsigned Dist,
    unsigned Depth, Visited &Seen) const {
  for (MachineBasicBlock::const_iterator E = MBB.end(); I != E; ++I) {
    if (I->isMetaInstruction())
      continue;
    if (++Dist > Lat)
      return 0;
    if (touches(*I, Phys, /*Defs=*/true, Moves))
      return Lat - Dist + 1;
  }
  unsigned Wait = 0;
  if (Depth < MaxBlocks)
    for (const MachineBasicBlock *Succ : MBB.successors())
      if (enter(Seen, *Succ, Dist, Depth + 1))
        Wait = std::max(Wait, waitOfNextWrite(*Succ, Succ->begin(), Phys, Moves,
                                              Lat, Dist, Depth + 1, Seen));
  return Wait;
}

// The issue slots an instruction right after I waits for the last write of
// Phys before it that nothing read since (a read in between would have
// waited for it already), Dist instructions back; on into the predecessors
// when the block starts, taking the worst path.
unsigned RISCVVortexDeadDefReassign::waitForLastWrite(
    const MachineBasicBlock &MBB, MachineBasicBlock::const_reverse_iterator I,
    MCRegister Phys, Assignment Moves, unsigned Dist, unsigned Depth,
    Visited &Seen) const {
  for (MachineBasicBlock::const_reverse_iterator E = MBB.rend(); I != E; ++I) {
    if (I->isMetaInstruction())
      continue;
    if (++Dist > MaxLookBack)
      return 0;
    if (touches(*I, Phys, /*Defs=*/false, Moves))
      return 0;
    if (touches(*I, Phys, /*Defs=*/true, Moves)) {
      unsigned L = latency(*I);
      return L >= Dist ? L - Dist + 1 : 0;
    }
  }
  unsigned Wait = 0;
  if (Depth < MaxBlocks)
    for (const MachineBasicBlock *Pred : MBB.predecessors())
      if (enter(Seen, *Pred, Dist, Depth + 1))
        Wait = std::max(Wait, waitForLastWrite(*Pred, Pred->rbegin(), Phys,
                                               Moves, Dist, Depth + 1, Seen));
  return Wait;
}

unsigned RISCVVortexDeadDefReassign::stalls(const MachineInstr &Def,
                                            MCRegister Phys,
                                            Assignment Moves) const {
  const MachineBasicBlock &MBB = *Def.getParent();
  Visited After, Before;
  // The next write of Phys waits for Def to commit. A write in the slot right
  // after a latency-1 producer still waits: the scoreboard frees the register
  // a cycle after the commit, past the point a reader could issue.
  return waitOfNextWrite(MBB, std::next(Def.getIterator()), Phys, Moves,
                         latency(Def), 0, 0, After) +
         // Def waits for an earlier dead write of Phys in flight.
         waitForLastWrite(MBB, std::next(Def.getReverseIterator()), Phys, Moves,
                          0, 0, Before);
}

bool RISCVVortexDeadDefReassign::tryMove(MachineInstr &Def, Register Reg) {
  MCRegister Cur = VRM->getPhys(Reg);
  std::pair<Register, MCRegister> AtCur[] = {{Reg, Cur}};
  unsigned CurStalls = stalls(Def, Cur, AtCur);
  if (!CurStalls)
    return false;

  const LiveInterval &LI = LIS->getInterval(Reg);
  unsigned CurEnc = TRI->getEncodingValue(Cur);
  MCRegister Best;
  unsigned BestStalls = CurStalls;
  for (MCPhysReg Cand : RCI.getOrder(MRI->getRegClass(Reg))) {
    if (Cand == Cur || MRI->isReserved(Cand) ||
        TRI->getEncodingValue(Cand) / 32 != CurEnc / 32 ||
        Asg.isUnusedCSR(Cand) || Asg.fixedInterference(LI, Cand) ||
        !Asg.interfering(LI, Cand, 1).empty())
      continue;
    std::pair<Register, MCRegister> AtCand[] = {{Reg, Cand}};
    unsigned S = stalls(Def, Cand, AtCand);
    if (S < BestStalls) {
      BestStalls = S;
      Best = Cand;
      if (!S)
        break;
    }
  }
  if (!Best)
    return false;
  LLVM_DEBUG(dbgs() << "Moving dead " << printReg(Reg, TRI) << " from "
                    << printReg(Cur, TRI) << " to " << printReg(Best, TRI)
                    << ", stall slots " << CurStalls << " -> " << BestStalls
                    << " in " << Def);
  Asg.reassign(Reg, Best);
  ++NumReassigned;
  return true;
}

bool RISCVVortexDeadDefReassign::runOnMachineFunction(MachineFunction &MF) {
  if (skipFunction(MF.getFunction()))
    return false;
  const RISCVSubtarget &ST = MF.getSubtarget<RISCVSubtarget>();
  if (!EnableDeadDefReassign || !ST.hasVendorXVortex())
    return false;

  TRI = ST.getRegisterInfo();
  MRI = &MF.getRegInfo();
  VRM = &getAnalysis<VirtRegMapWrapperLegacy>().getVRM();
  LIS = &getAnalysis<LiveIntervalsWrapperPass>().getLIS();
  LiveRegMatrix &LRM = getAnalysis<LiveRegMatrixWrapperLegacy>().getLRM();
  RCI.runOnMachineFunction(MF);
  SchedModel.init(&ST);
  Asg.init(MF, *VRM, *LIS, LRM, RCI);

  bool Changed = false;
  for (MachineBasicBlock &MBB : MF) {
    for (MachineInstr &MI : MBB) {
      if (MI.isMetaInstruction())
        continue;
      for (const MachineOperand &MO : MI.all_defs()) {
        if (!MO.isDead() || MO.isTied())
          continue;
        Register Reg = MO.getReg();
        if (!Reg.isVirtual() || !VRM->hasPhys(Reg) || !LIS->hasInterval(Reg) ||
            !MRI->hasOneDef(Reg) || !MRI->use_nodbg_empty(Reg))
          continue;
        Changed |= tryMove(MI, Reg);
      }
    }
  }
  return Changed;
}
