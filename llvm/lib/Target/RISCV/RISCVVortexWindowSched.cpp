//===-- RISCVVortexWindowSched.cpp - Window-friendly pre-RA scheduling ----===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// With Vortex register windows, each operand field switches window only when
// consecutive instructions take that field from different 32-register blocks.
// Unrolled code runs many independent copies of one computation; scheduling
// them a step at a time instead of a copy at a time keeps each field in one
// block across a phase. After register pressure, this strategy prefers the
// candidate at the lowest DAG level, then the opcode just scheduled.
//
// With -riscv-vortex-window-sched-gate, level order is kept for the regions
// that need the registers above x31. A region whose pressure in its original
// order fits in x0..x31 is scheduled as without windows: the generic
// directions and heuristics, with the integer pressure held to what x0..x31
// hold ahead of them. That removes the window writes level order brings into
// such regions, but level order is also what hides the latency of loads and
// long operations here (the generic heuristics see the default latencies), so
// the gate is off by default.
//
//===----------------------------------------------------------------------===//

#include "RISCV.h"
#include "RISCVRegisterInfo.h"
#include "MCTargetDesc/RISCVMCTargetDesc.h"
#include "llvm/ADT/DenseMap.h"
#include "llvm/CodeGen/MachineScheduler.h"
#include "llvm/CodeGen/RegisterClassInfo.h"
#include "llvm/Support/CommandLine.h"
#include <climits>

using namespace llvm;

static cl::opt<bool> PressureGate(
    "riscv-vortex-window-sched-gate", cl::Hidden, cl::init(false),
    cl::desc("Vortex: schedule in level order only the regions whose integer "
             "pressure in program order exceeds x0..x31; the others as "
             "without windows"));

namespace {

class VortexWindowSchedStrategy : public GenericScheduler {
  const RegisterClassInfo *RCI;
  unsigned LastOpc = 0;
  bool HaveLast = false;
  // The region needs more than window zero: schedule it in level order.
  bool LevelOrder = true;
  // The generic directions, which a region that fits in window zero keeps.
  bool GenericTopDown = false, GenericBottomUp = false;
  // Per pressure set, the limit with only x0..x31: the set's limit less the
  // units of the allocatable registers above x31 in it. UINT_MAX for the
  // sets the integer registers do not count toward.
  std::vector<unsigned> LowLimits;
  const MachineFunction *LowLimitsMF = nullptr;
  // Increase above LowLimits of each candidate, per direction, until the
  // next node is scheduled.
  mutable DenseMap<const SUnit *, int> LowExcess[2];

  void computeLowLimits() {
    const MachineFunction &MF = DAG->MF;
    if (LowLimitsMF == &MF)
      return;
    LowLimitsMF = &MF;
    const MachineRegisterInfo &MRI = MF.getRegInfo();
    unsigned NumSets = TRI->getNumRegPressureSets();
    std::vector<unsigned> High(NumSets, 0);
    unsigned Weight = TRI->getRegClassWeight(&RISCV::GPRRegClass).RegWeight;
    for (MCPhysReg Reg : RISCV::GPRRegClass) {
      if (TRI->getEncodingValue(Reg) < 32 || MRI.isReserved(Reg))
        continue;
      for (const int *PS = TRI->getRegUnitPressureSets(
               *TRI->regunits(Reg).begin());
           *PS != -1; ++PS)
        High[*PS] += Weight;
    }
    LowLimits.assign(NumSets, UINT_MAX);
    for (const int *PS = TRI->getRegClassPressureSets(&RISCV::GPRRegClass);
         *PS != -1; ++PS) {
      unsigned Limit = RCI->getRegPressureSetLimit(*PS);
      LowLimits[*PS] = Limit > High[*PS] ? Limit - High[*PS] : 0;
    }
  }

  // Whether the region's integer pressure, in its original order, exceeds
  // what x0..x31 hold.
  bool needsWindows() const {
    if (!DAG->isTrackingPressure())
      return true;
    const std::vector<unsigned> &Max = DAG->getRegPressure().MaxSetPressure;
    for (unsigned PS = 0, E = LowLimits.size(); PS < E; ++PS)
      if (Max[PS] > LowLimits[PS])
        return true;
    return false;
  }

  // How far scheduling C next raises the integer pressure of its zone above
  // what x0..x31 hold (0 if it stays within).
  int lowExcess(const SchedCandidate &C) const {
    auto [It, New] = LowExcess[C.AtTop].try_emplace(C.SU, 0);
    if (!New)
      return It->second;
    RegPressureDelta D;
    if (C.AtTop)
      const_cast<RegPressureTracker &>(DAG->getTopRPTracker())
          .getMaxDownwardPressureDelta(C.SU->getInstr(), D, {}, LowLimits);
    else
      DAG->getBotRPTracker().getUpwardPressureDelta(
          C.SU->getInstr(), DAG->getPressureDiff(C.SU), D, {}, LowLimits);
    if (D.CurrentMax.isValid() && D.CurrentMax.getUnitInc() > 0)
      It->second = D.CurrentMax.getUnitInc();
    return It->second;
  }

  // Level order widens the live set (every chain's next value at once); it
  // only applies while the integer register file is under three quarters full.
  bool haveRoom() const {
    if (!DAG->isTrackingPressure())
      return true;
    const std::vector<unsigned> &Cur =
        DAG->getTopRPTracker().getRegSetPressureAtPos();
    for (const int *PS = TRI->getRegClassPressureSets(&RISCV::GPRRegClass);
         *PS != -1; ++PS)
      if (4 * Cur[*PS] > 3 * RCI->getRegPressureSetLimit(*PS))
        return false;
    return true;
  }

public:
  VortexWindowSchedStrategy(const MachineSchedContext *C)
      : GenericScheduler(C), RCI(C->RegClassInfo) {}

  void initialize(ScheduleDAGMI *Dag) override {
    GenericScheduler::initialize(Dag);
    HaveLast = false;
    // The pressure of the original order is known once the DAG is built,
    // after initPolicy chose the direction.
    LowExcess[0].clear();
    LowExcess[1].clear();
    if (DAG->isTrackingPressure())
      computeLowLimits();
    LevelOrder = !PressureGate || needsWindows();
    if (!LevelOrder) {
      RegionPolicy.OnlyTopDown = GenericTopDown;
      RegionPolicy.OnlyBottomUp = GenericBottomUp;
    }
  }

  // Levels are only uniform across chains from the top: a reduction at the
  // bottom gives every chain a different height.
  void initPolicy(MachineBasicBlock::iterator Begin,
                  MachineBasicBlock::iterator End,
                  unsigned NumRegionInstrs) override {
    GenericScheduler::initPolicy(Begin, End, NumRegionInstrs);
    GenericTopDown = RegionPolicy.OnlyTopDown;
    GenericBottomUp = RegionPolicy.OnlyBottomUp;
    RegionPolicy.OnlyTopDown = true;
    RegionPolicy.OnlyBottomUp = false;
  }

  void schedNode(SUnit *SU, bool IsTopNode) override {
    GenericScheduler::schedNode(SU, IsTopNode);
    LowExcess[0].clear();
    LowExcess[1].clear();
    LastOpc = SU->getInstr()->getOpcode();
    HaveLast = true;
  }

protected:
  bool tryCandidate(SchedCandidate &Cand, SchedCandidate &TryCand,
                    SchedBoundary *Zone) const override {
    // A region that fits in window zero: keep it there, then as without
    // windows.
    if (!LevelOrder) {
      if (Cand.isValid() && DAG->isTrackingPressure() &&
          tryLess(lowExcess(TryCand), lowExcess(Cand), TryCand, Cand,
                  RegExcess))
        return TryCand.Reason != NoCand;
      return GenericScheduler::tryCandidate(Cand, TryCand, Zone);
    }
    if (Cand.isValid() && HaveLast) {
      if (!haveRoom())
        return GenericScheduler::tryCandidate(Cand, TryCand, Zone);
      if (DAG->isTrackingPressure() &&
          tryPressure(TryCand.RPDelta.Excess, Cand.RPDelta.Excess, TryCand,
                      Cand, RegExcess, TRI, DAG->MF))
        return TryCand.Reason != NoCand;
      // One step of every independent chain before the next step: lowest
      // level (depth top-down, height bottom-up) first.
      if (Zone) {
        bool Top = Zone->isTop();
        unsigned TryLvl = Top ? TryCand.SU->getDepth() : TryCand.SU->getHeight();
        unsigned CandLvl = Top ? Cand.SU->getDepth() : Cand.SU->getHeight();
        if (tryLess(TryLvl, CandLvl, TryCand, Cand, Cluster))
          return TryCand.Reason != NoCand;
      }
      bool TrySame = TryCand.SU->getInstr()->getOpcode() == LastOpc;
      bool CandSame = Cand.SU->getInstr()->getOpcode() == LastOpc;
      if (tryGreater(TrySame, CandSame, TryCand, Cand, Cluster))
        return TryCand.Reason != NoCand;
    }
    return GenericScheduler::tryCandidate(Cand, TryCand, Zone);
  }
};

} // end anonymous namespace

ScheduleDAGMILive *llvm::createVortexWindowSchedLive(MachineSchedContext *C) {
  ScheduleDAGMILive *DAG =
      new ScheduleDAGMILive(C, std::make_unique<VortexWindowSchedStrategy>(C));
  DAG->addMutation(createCopyConstrainDAGMutation(DAG->TII, DAG->TRI));
  return DAG;
}
