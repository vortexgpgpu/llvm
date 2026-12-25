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
// such regions. Level order also interleaves independent chains more evenly
// than the generic heuristics do, even with the Vortex latencies, so the gate
// lost more than it gained on its own; with the window recoloring, the
// latency-ruled reorder and the other register-window defaults it wins (hot
// set geomean cycles -1.4% at 256 and 64 registers), so it is on by default.
//
// Both schedulers, and the generic one for Vortex code tuned with a
// scheduling model, keep a region's original order when their schedule
// exceeds the allocatable registers by more than that order does.
//
//===----------------------------------------------------------------------===//

#include "RISCV.h"
#include "RISCVRegisterInfo.h"
#include "MCTargetDesc/RISCVMCTargetDesc.h"
#include "llvm/ADT/DenseMap.h"
#include "llvm/CodeGen/LiveIntervals.h"
#include "llvm/CodeGen/MachineScheduler.h"
#include "llvm/CodeGen/MacroFusion.h"
#include "llvm/CodeGen/RegisterPressure.h"
#include "llvm/CodeGen/RegisterClassInfo.h"
#include "llvm/Support/CommandLine.h"
#include <climits>

using namespace llvm;

static cl::opt<bool> PressureGate(
    "riscv-vortex-window-sched-gate", cl::Hidden, cl::init(true),
    cl::desc("Vortex: schedule in level order only the regions whose integer "
             "pressure in program order exceeds x0..x31; the others as "
             "without windows"));

static cl::opt<bool> RevertOverPressure(
    "riscv-vortex-sched-revert", cl::Hidden, cl::init(true),
    cl::desc("Vortex: keep a region's original order when its schedule "
             "exceeds the allocatable registers by more than the original"));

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

// Vortex issues in order and its latencies are long (24 cycles for a load),
// so the scheduler hides them by starting independent work early, which keeps
// more values live. Where that overflows the registers the allocator has, the
// spill code costs more than the latency saved. After scheduling a region,
// if any pressure set exceeds its allocatable limit by more than in the
// region's original order, the original order is restored.
class VortexScheduleDAGMILive : public ScheduleDAGMILive {
public:
  using ScheduleDAGMILive::ScheduleDAGMILive;

  void schedule() override {
    if (!RevertOverPressure) {
      ScheduleDAGMILive::schedule();
      return;
    }
    SmallVector<MachineInstr *, 32> Orig;
    for (MachineInstr &MI : make_range(RegionBegin, RegionEnd)) {
      // Restoring debug instructions would need their own bookkeeping.
      if (MI.isDebugInstr()) {
        ScheduleDAGMILive::schedule();
        return;
      }
      Orig.push_back(&MI);
    }
    std::vector<unsigned> Before = maxExcess();
    ScheduleDAGMILive::schedule();
    if (Orig.size() < 2 || !raisesExcess(Before, maxExcess()))
      return;
    restore(Orig);
  }

private:
  // Maximum excess per pressure set over its allocatable limit, over the
  // region as it stands: walk it bottom up from the live-outs, the region
  // boundary included, as buildDAGWithRegPressure counts it.
  std::vector<unsigned> maxExcess() {
    IntervalPressure P;
    RegPressureTracker T(P);
    T.init(&MF, RegClassInfo, LIS, BB, LiveRegionEnd, ShouldTrackLaneMasks,
           /*TrackUntiedDefs=*/false);
    if (LiveRegionEnd != RegionEnd)
      T.recede();
    while (T.getPos() != RegionBegin)
      T.recede();
    T.closeRegion();
    std::vector<unsigned> E(P.MaxSetPressure.size(), 0);
    for (unsigned I = 0, N = E.size(); I != N; ++I) {
      unsigned Limit = RegClassInfo->getRegPressureSetLimit(I);
      if (P.MaxSetPressure[I] > Limit)
        E[I] = P.MaxSetPressure[I] - Limit;
    }
    return E;
  }

  static bool raisesExcess(ArrayRef<unsigned> Before,
                           ArrayRef<unsigned> After) {
    for (unsigned I = 0, N = std::min(Before.size(), After.size()); I != N;
         ++I)
      if (After[I] > Before[I])
        return true;
    return false;
  }

  // Move the instructions back into their original order and fix up the
  // liveness flags, as AMDGPU's schedule reverting does.
  void restore(ArrayRef<MachineInstr *> Orig) {
    // Rebuild the region from its top: each instruction goes right after the
    // one placed before it.
    RegionEnd = RegionBegin;
    for (MachineInstr *MI : Orig) {
      if (MI->getIterator() != RegionEnd) {
        BB->remove(MI);
        BB->insert(RegionEnd, MI);
        LIS->handleMove(*MI, true);
      }
      RegisterOperands RegOpers;
      RegOpers.collect(*MI, *TRI, MRI, ShouldTrackLaneMasks, false);
      if (ShouldTrackLaneMasks) {
        // Scheduling with lane masks rewrote the read-undef flags of
        // subregister defs: recompute them for the original order. Without
        // lane masks they were left alone.
        for (MachineOperand &Op : MI->all_defs())
          Op.setIsUndef(false);
        SlotIndex Idx = LIS->getInstructionIndex(*MI).getRegSlot();
        RegOpers.adjustLaneLiveness(*LIS, MRI, Idx, MI);
      } else {
        RegOpers.detectDeadDefs(*MI, *LIS);
      }
      RegionEnd = std::next(MI->getIterator());
    }
    RegionBegin = Orig.front()->getIterator();
  }
};

} // end anonymous namespace

ScheduleDAGMILive *llvm::createVortexWindowSchedLive(MachineSchedContext *C) {
  ScheduleDAGMILive *DAG = new VortexScheduleDAGMILive(
      C, std::make_unique<VortexWindowSchedStrategy>(C));
  DAG->addMutation(createCopyConstrainDAGMutation(DAG->TII, DAG->TRI));
  return DAG;
}

ScheduleDAGMILive *llvm::createVortexSchedLive(MachineSchedContext *C) {
  ScheduleDAGMILive *DAG =
      new VortexScheduleDAGMILive(C, std::make_unique<GenericScheduler>(C));
  DAG->addMutation(createCopyConstrainDAGMutation(DAG->TII, DAG->TRI));
  const auto &MacroFusions = C->MF->getSubtarget().getMacroFusions();
  if (!MacroFusions.empty())
    DAG->addMutation(createMacroFusionDAGMutation(MacroFusions));
  return DAG;
}
