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
// exceeds the allocatable registers by more than that order does, or, where
// register groups are live and the integer registers half full, when it
// raises the integer pressure at all (VortexScheduleDAGMILive).
//
// Both also see the true latency of the values a single-block loop carries
// to its next iteration (LoopCarriedExitLatency below).
//
//===----------------------------------------------------------------------===//

#include "MCTargetDesc/RISCVMCTargetDesc.h"
#include "RISCV.h"
#include "RISCVRegisterInfo.h"
#include "llvm/ADT/DenseMap.h"
#include "llvm/CodeGen/LiveIntervals.h"
#include "llvm/CodeGen/MachineScheduler.h"
#include "llvm/CodeGen/MacroFusion.h"
#include "llvm/CodeGen/RegisterClassInfo.h"
#include "llvm/CodeGen/RegisterPressure.h"
#include "llvm/CodeGen/ScheduleDAGMutation.h"
#include "llvm/Support/CommandLine.h"
#include "llvm/Support/Debug.h"
#include <climits>

#define DEBUG_TYPE "riscv-vortex-window-sched"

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

static cl::opt<bool> RevertAll(
    "riscv-vortex-sched-revert-all", cl::Hidden, cl::init(false),
    cl::desc("Vortex (testing): put every region back in its original order "
             "after scheduling it, as if no schedule were kept"));

static cl::opt<bool> CriticalFirst(
    "riscv-vortex-sched-critical-first", cl::Hidden, cl::init(true),
    cl::desc("Vortex: while instructions wait on a latency, pick the one on "
             "the longest remaining path before clustering and "
             "register-pressure ties"));

static cl::opt<bool> LoadFirst(
    "riscv-vortex-sched-load-first", cl::Hidden, cl::init(true),
    cl::desc("Vortex: a load is not put after an instruction that the model "
             "finds no more critical (equal depth and height, clustering "
             "deciding) or, in level order, after a reader of a load"));

// A heuristic threshold, not a measured one: the integer pressure, in
// percent of a GPR pressure set's limit, from which a region with live
// register groups keeps its original order if its schedule raises the
// integer or window-0 pressure at all (see VortexScheduleDAGMILive).
static cl::opt<unsigned> GroupGuardPercent(
    "riscv-vortex-sched-group-guard-percent", cl::Hidden, cl::init(50),
    cl::desc("Vortex: integer pressure (percent of the limit) from which a "
             "region with live register groups keeps its original order if "
             "its schedule raises the integer pressure at all"));

static cl::opt<bool> LoopCarriedLatency(
    "riscv-vortex-sched-loop-carried-latency", cl::Hidden, cl::init(true),
    cl::desc("Vortex: in a single-block loop, a value carried to the next "
             "iteration must be ready only when its first reader there "
             "issues, not when the block ends"));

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
  // Candidate orders the rules that widen the live set decided in this
  // region: the critical-first pick and load-first's reader rule.
  mutable unsigned CriticalFirstPicks = 0;
  mutable unsigned ReaderFirstPicks = 0;
  bool WideningRulesOff = false;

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

  // The warp issues in order, so a dependent chain whose next instruction
  // waits on a latency stalls the warp unless independent instructions fill
  // the wait. A list scheduler that gives the issue slot to a clustered load
  // or a register-pressure tie instead of the chain's next instruction pushes
  // the chain toward the end of the zone, where nothing is left to fill its
  // latencies and the chain's instructions issue back to back, each waiting
  // on the last. So while some instruction is waiting on a latency (the
  // zone's Pending queue is not empty) or the zone is latency limited, the
  // instruction with the longest path still to schedule (its depth
  // bottom-up, its height top-down) goes first. Only the generic checks that
  // keep the pressure within the registers precede it.
  bool tryCriticalFirst(SchedCandidate &Cand, SchedCandidate &TryCand,
                        SchedBoundary *Zone) const {
    bool Waiting =
        CriticalFirst && !WideningRulesOff &&
        (TryCand.Policy.ReduceLatency || (Zone && !Zone->Pending.empty()));
    if ((Waiting || LoadFirst) && Zone && Cand.isValid() &&
        biasPhysReg(TryCand.SU, TryCand.AtTop) ==
            biasPhysReg(Cand.SU, Cand.AtTop)) {
      SchedCandidate T = TryCand, C = Cand;
      bool Decided = DAG->isTrackingPressure() &&
                     (tryPressure(T.RPDelta.Excess, C.RPDelta.Excess, T, C,
                                  RegExcess, TRI, DAG->MF) ||
                      tryPressure(T.RPDelta.CriticalMax, C.RPDelta.CriticalMax,
                                  T, C, RegCritical, TRI, DAG->MF));
      bool Top = Zone->isTop();
      if (!Decided && Waiting &&
          tryGreater(Top ? TryCand.SU->getHeight() : TryCand.SU->getDepth(),
                     Top ? Cand.SU->getHeight() : Cand.SU->getDepth(), TryCand,
                     Cand, Top ? TopPathReduce : BotPathReduce)) {
        ++CriticalFirstPicks;
        return TryCand.Reason != NoCand;
      }
      // Load-first is a rule of its own, not part of critical-first; when a
      // rejected region is scheduled again, its tie rule stays on and its
      // reader rule is off (see tryLoadFirst).
      if (!Decided && LoadFirst && tryLoadFirst(Cand, TryCand, Top))
        return TryCand.Reason != NoCand;
    }
    return GenericScheduler::tryCandidate(Cand, TryCand, Zone);
  }

  // A load the latency model counts at its cache-hit latency, a lower bound:
  // a miss takes many times longer. Not inline assembly, whose memory flag
  // only orders it (the CSR reads).
  static bool isLoad(const SUnit *SU) {
    const MachineInstr *MI = SU->getInstr();
    return MI->mayLoad() && !MI->mayStore() && !MI->isInlineAsm();
  }

  static bool readsLoad(const SUnit *SU) {
    for (const SDep &D : SU->Preds)
      if (D.getKind() == SDep::Data && D.getSUnit()->isInstr() &&
          isLoad(D.getSUnit()))
        return true;
    return false;
  }

  // A load's modeled latency is its least, a cache hit; a miss takes many
  // times longer, and the warp, issuing in order, stops at the first reader
  // of a load that has not returned. Two orders the model cannot tell apart
  // must therefore not put a load after another instruction:
  // - Equally critical: at the same depth and height, one a load, ld/st
  //   clustering must not be what puts the load after the other. Clustering
  //   keeps memory operations together for later peepholes; the generic
  //   heuristics apply it before latency, so it breaks such ties. Picking its
  //   pair's partner from the bottom places a load below the equally
  //   critical instructions, and from the top a store ahead of an equally
  //   critical load. With either order equal in the model, starting the load
  //   first is never worse. Ties clustering does not decide keep the generic
  //   order.
  // - Level order, top-down: one step of every chain before the next ranks a
  //   load's reader by the load's hit latency, so it can come before a load
  //   of another chain whose address takes longer to compute. Issued first,
  //   the reader holds that load behind the first one: on a miss the two
  //   misses serialize instead of overlapping. A ready load goes before a
  //   ready reader of a load. This can start every load of a region ahead of
  //   its readers, so it is off when a rejected region is scheduled again to
  //   keep the pressure down (see VortexScheduleDAGMILive::schedule); the tie
  //   rule, which only swaps two equally critical instructions, stays on.
  // Top-down the load is picked first, bottom-up last.
  bool decideLoadFirst(SchedCandidate &Cand, SchedCandidate &TryCand, bool Top,
                       const char *Why) const {
    bool TryLoad = isLoad(TryCand.SU), CandLoad = !TryLoad;
    DEBUG_WITH_TYPE("riscv-vortex-load-first",
                    dbgs() << "Vortex load first " << Why << ": SU("
                           << (TryLoad ? TryCand.SU : Cand.SU)->NodeNum << ") "
                           << (Top ? "before" : "after") << " SU("
                           << (TryLoad ? Cand.SU : TryCand.SU)->NodeNum
                           << ")\n");
    return tryGreater(Top ? TryLoad : CandLoad, Top ? CandLoad : TryLoad,
                      TryCand, Cand, Top ? TopPathReduce : BotPathReduce);
  }

  bool tryLoadFirst(SchedCandidate &Cand, SchedCandidate &TryCand,
                    bool Top) const {
    const SUnit *T = TryCand.SU, *C = Cand.SU;
    bool TryLoad = isLoad(T), CandLoad = isLoad(C);
    if (TryLoad == CandLoad)
      return false;
    // The reader rule starts loads ahead of the readers of earlier ones, so,
    // like level order, it applies only while the registers have room.
    if (LevelOrder && Top && !WideningRulesOff && haveRoom() &&
        readsLoad(TryLoad ? C : T)) {
      ++ReaderFirstPicks;
      return decideLoadFirst(Cand, TryCand, Top, "before a reader of a load");
    }
    if (T->getDepth() != C->getDepth() || T->getHeight() != C->getHeight())
      return false;
    const SUnit *Next =
        Top ? DAG->getNextClusterSucc() : DAG->getNextClusterPred();
    bool TryNext = T == Next, CandNext = C == Next;
    if (TryNext == CandNext)
      return false;
    // The pick clustering makes agrees with the load going first.
    bool NextLoad = TryNext ? TryLoad : CandLoad;
    if (Top == NextLoad)
      return false;
    return decideLoadFirst(Cand, TryCand, Top, "on an equally critical tie");
  }

public:
  // Whether a rule that widens the live set decided any candidate order in
  // the region last scheduled, and a switch to schedule a region without
  // them. The reader rule starts loads ahead of the readers of earlier ones
  // as critical-first starts the longest paths: a schedule either shaped
  // that is rejected is scheduled again without both (see
  // VortexScheduleDAGMILive::schedule).
  bool widenedLiveSet() const {
    return CriticalFirstPicks != 0 || ReaderFirstPicks != 0;
  }
  void setWideningRulesOff(bool Off) { WideningRulesOff = Off; }

  VortexWindowSchedStrategy(const MachineSchedContext *C)
      : GenericScheduler(C), RCI(C->RegClassInfo) {}

  void initialize(ScheduleDAGMI *Dag) override {
    GenericScheduler::initialize(Dag);
    CriticalFirstPicks = 0;
    ReaderFirstPicks = 0;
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
      return tryCriticalFirst(Cand, TryCand, Zone);
    }
    if (Cand.isValid() && HaveLast) {
      if (!haveRoom())
        return tryCriticalFirst(Cand, TryCand, Zone);
      if (DAG->isTrackingPressure() &&
          tryPressure(TryCand.RPDelta.Excess, Cand.RPDelta.Excess, TryCand,
                      Cand, RegExcess, TRI, DAG->MF))
        return TryCand.Reason != NoCand;
      if (LoadFirst && Zone && tryLoadFirst(Cand, TryCand, Zone->isTop()))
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
    return tryCriticalFirst(Cand, TryCand, Zone);
  }
};

// Vortex issues in order and its long-latency operations (loads, multiplies,
// FP) take several issue slots, so the scheduler hides them by starting
// independent work early, which keeps more values live. Where that overflows
// the registers the allocator has, the spill code costs more than the latency
// saved. After scheduling a region,
// if any pressure set exceeds its allocatable limit by more than in the
// region's original order, the original order is restored.
//
// The pressure sets count registers, not where they can go, and register
// groups make that matter. A group (a fragment, a wide access) takes an
// aligned run of registers in one window, so the free registers fragment, and
// the operands an instruction can only name in x0..x31 (inline assembly, the
// barrier operands) compete for window 0 with the groups the allocator puts
// there first, its order being low first. A tensor-core loop can stay well
// under the integer and window-0 limits in every region, yet a schedule that
// keeps a few more window-0 operands live across its fragment loads makes the
// allocator spill in the loop. Where the allocator can fail that far under
// the limit, the limit says little, so, as a heuristic, in a region where a
// group is live and the integer registers are at least half full
// (GroupGuardPercent), a schedule that raises the pressure of the integer
// registers or of the window-0 operands at all is not kept either.
//
// The same holds, at any pressure, in a region that builds a group lane by
// lane (a lane-offset quad of inline-assembly adds, a zeroed accumulator):
// the group takes its whole aligned run from its first lane on, and where the
// schedule spreads the lanes among other values the run's placement against
// them is what the allocator gets wrong: a loop preheader that builds a
// window-0 quad of lane offsets, its lanes interleaved with the address
// arithmetic at the same maximum pressure, can make the allocator split the
// loop's accumulator between two octets and spill.
class VortexScheduleDAGMILive : public ScheduleDAGMILive {
  // The register groups of the function (see groups()). The scheduler is
  // created for each function.
  SmallVector<Register, 8> Groups;
  bool GroupsKnown = false;

  // The Vortex strategy, when the DAG schedules with it.
  VortexWindowSchedStrategy *Vortex = nullptr;

public:
  using ScheduleDAGMILive::ScheduleDAGMILive;
  void setVortexStrategy(VortexWindowSchedStrategy *S) { Vortex = S; }

  void schedule() override {
    if (!RevertOverPressure) {
      ScheduleDAGMILive::schedule();
      return;
    }
    // The region's instructions, debug instructions included: restoring the
    // original order puts them back too, so that debug information does not
    // change which order is kept.
    SmallVector<MachineInstr *, 32> Orig;
    unsigned NumInstrs = 0;
    for (MachineInstr &MI : make_range(RegionBegin, RegionEnd)) {
      Orig.push_back(&MI);
      NumInstrs += !MI.isDebugInstr();
    }
    if (NumInstrs < 2) {
      ScheduleDAGMILive::schedule();
      return;
    }
    std::vector<unsigned> BeforeMax;
    std::vector<unsigned> Before = maxExcess(BeforeMax);
    bool HalfFull = halfFull(BeforeMax);
    bool Builds = !HalfFull && buildsGroup();
    bool Tight = (HalfFull || Builds) && groupsLive();
    SlotIndexes &Indexes = *LIS->getSlotIndexes();
    SlotIndexes::RangeCheckpoint Checkpoint;
    Indexes.checkpointRange(BB, RegionBegin, RegionEnd, Checkpoint);
    ScheduleDAGMILive::schedule();
    bool Retry = Vortex && Vortex->widenedLiveSet();
    if (!rejects(NumInstrs, Before, BeforeMax, Tight, HalfFull, "",
                 Retry ? ", scheduled again without critical-first"
                       : ", original order kept")) {
      Indexes.discardCheckpoint(Checkpoint);
      return;
    }
    restore(Orig, Checkpoint);
    // The critical-first pick starts every chain's longest path early, which
    // can take more registers than the region has where many independent
    // chains are ready at once (unrolled transcendental chains). A schedule
    // it shaped that is not kept falls back to the order the other
    // heuristics give, which keep the pressure down, before the original
    // order: an over-the-limit original order with no interleaving can stall
    // the warp on every instruction.
    if (!Retry)
      return;
    Indexes.checkpointRange(BB, RegionBegin, RegionEnd, Checkpoint);
    Vortex->setWideningRulesOff(true);
    ScheduleDAGMILive::schedule();
    Vortex->setWideningRulesOff(false);
    if (rejects(NumInstrs, Before, BeforeMax, Tight, HalfFull,
                " without critical-first", ", original order kept"))
      restore(Orig, Checkpoint);
    else
      Indexes.discardCheckpoint(Checkpoint);
  }

private:
  // Whether the schedule of the region, as it stands, is not kept: it raises
  // the excess over the allocatable limit, or, in a tight region with groups,
  // the integer pressure at all.
  bool rejects(unsigned NumInstrs, ArrayRef<unsigned> Before,
               ArrayRef<unsigned> BeforeMax, bool Tight, bool HalfFull,
               const char *What, const char *Then) {
    std::vector<unsigned> AfterMax;
    std::vector<unsigned> After = maxExcess(AfterMax);
    bool OverLimit = raisesExcess(Before, After);
    bool Raised = Tight && raisesIntegerPressure(BeforeMax, AfterMax);
    LLVM_DEBUG(dbgs() << "Vortex schedule" << What << " of "
                      << printMBBReference(*BB) << " (" << NumInstrs
                      << " instrs"
                      << (!Tight     ? ""
                          : HalfFull ? ", groups live, half full"
                                     : ", builds a group")
                      << ")"
                      << (OverLimit ? ": over the limit"
                          : Raised  ? ": raises the pressure"
                                    : "")
                      << (OverLimit || Raised ? Then : "") << "\n");
    return OverLimit || Raised || RevertAll;
  }

  // Maximum excess per pressure set over its allocatable limit, over the
  // region as it stands: walk it bottom up from the live-outs, the region
  // boundary included, as buildDAGWithRegPressure counts it. Max gets the
  // maximum pressure of each set.
  std::vector<unsigned> maxExcess(std::vector<unsigned> &Max) {
    IntervalPressure P;
    RegPressureTracker T(P);
    T.init(&MF, RegClassInfo, LIS, BB, LiveRegionEnd, ShouldTrackLaneMasks,
           /*TrackUntiedDefs=*/false);
    if (LiveRegionEnd != RegionEnd)
      T.recede();
    // The tracker stops on instructions only, not on debug instructions.
    MachineBasicBlock::iterator Top =
        skipDebugInstructionsForward(RegionBegin, RegionEnd);
    while (T.getPos() != Top)
      T.recede();
    T.closeRegion();
    Max = P.MaxSetPressure;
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

  // Whether a pressure set of all the integer registers is at least
  // GroupGuardPercent full (half full by default).
  bool halfFull(ArrayRef<unsigned> Max) const {
    for (const int *PS = TRI->getRegClassPressureSets(&RISCV::GPRRegClass);
         *PS != -1; ++PS)
      if (unsigned(*PS) < Max.size() &&
          100 * Max[*PS] >=
              GroupGuardPercent * RegClassInfo->getRegPressureSetLimit(*PS))
        return true;
    return false;
  }

  // Whether the schedule raises the pressure of all the integer registers, or
  // of the operands only window 0 holds (a set of x0..x31's registers that
  // the sets of all the integer registers are not).
  bool raisesIntegerPressure(ArrayRef<unsigned> Before,
                             ArrayRef<unsigned> After) const {
    unsigned N = std::min(Before.size(), After.size());
    const int *All = TRI->getRegClassPressureSets(&RISCV::GPRRegClass);
    for (const int *PS = All; *PS != -1; ++PS)
      if (unsigned(*PS) < N && After[*PS] > Before[*PS])
        return true;
    for (const int *PS = TRI->getRegClassPressureSets(&RISCV::GPRLoRegClass);
         *PS != -1; ++PS) {
      bool InAll = false;
      for (const int *A = All; *A != -1; ++A)
        InAll |= *A == *PS;
      if (!InAll && unsigned(*PS) < N && After[*PS] > Before[*PS])
        return true;
    }
    return false;
  }

  // Whether a register group (a value of four registers or more) is live in
  // the region.
  bool groupsLive() {
    MachineBasicBlock::iterator First =
        skipDebugInstructionsForward(RegionBegin, RegionEnd);
    if (First == RegionEnd)
      return false;
    MachineBasicBlock::iterator Last =
        skipDebugInstructionsBackward(std::prev(RegionEnd), First);
    SlotIndex Begin = LIS->getInstructionIndex(*First).getBaseIndex();
    SlotIndex End = LIS->getInstructionIndex(*Last).getDeadSlot();
    for (Register Reg : groups())
      if (LIS->getInterval(Reg).overlaps(Begin, End))
        return true;
    return false;
  }

  // The function's register groups (virtual integer registers of four XLEN
  // registers or more with a live interval), found once per function: the
  // scheduler creates no virtual registers, so a region's check costs the
  // number of groups rather than the number of virtual registers.
  ArrayRef<Register> groups() {
    if (GroupsKnown)
      return Groups;
    GroupsKnown = true;
    unsigned GroupBits = 4 * TRI->getRegSizeInBits(RISCV::GPRRegClass);
    for (unsigned I = 0, N = MRI.getNumVirtRegs(); I != N; ++I) {
      Register Reg = Register::index2VirtReg(I);
      if (MRI.reg_nodbg_empty(Reg) || !LIS->hasInterval(Reg))
        continue;
      const TargetRegisterClass *RC = MRI.getRegClass(Reg);
      if (TRI->getRegSizeInBits(*RC) >= GroupBits && isInteger(RC))
        Groups.push_back(Reg);
    }
    return Groups;
  }

  // Whether the region builds a register group lane by lane: an instruction
  // in it defines a lane (a subregister) of a value of four integer registers
  // or more.
  bool buildsGroup() const {
    unsigned GroupBits = 4 * TRI->getRegSizeInBits(RISCV::GPRRegClass);
    for (const MachineInstr &MI : make_range(RegionBegin, RegionEnd))
      for (const MachineOperand &MO : MI.all_defs()) {
        if (!MO.getReg().isVirtual() || !MO.getSubReg())
          continue;
        const TargetRegisterClass *RC = MRI.getRegClass(MO.getReg());
        if (TRI->getRegSizeInBits(*RC) >= GroupBits && isInteger(RC))
          return true;
      }
    return false;
  }

  // A class of integer registers: scalars (Zfinx values included) and groups.
  bool isInteger(const TargetRegisterClass *RC) const {
    ArrayRef<MCPhysReg> Regs = RC->getRegisters();
    if (Regs.empty())
      return false;
    MCRegUnitRootIterator Root(*TRI->regunits(Regs.front()).begin(), TRI);
    return Root.isValid() && RISCV::GPRF16RegClass.contains(*Root);
  }

  // Move the instructions back into their original order and fix up the
  // liveness flags, as AMDGPU's schedule reverting does, then give the region
  // back the slot indexes it had when Checkpoint was taken. Debug instructions
  // have no slot index and no liveness: they only move.
  //
  // A schedule not kept must leave no trace. The moves there and back give
  // the region's instructions new slot indexes, and the allocator weighs a
  // live range by its length in slot indexes, so without the checkpoint a
  // region scheduled and put back in its order changes the allocation of the
  // whole function from what it is with the region never scheduled. The
  // moves splice within the block: taking an instruction out of it and
  // inserting it again would also move its operands to other places in the
  // registers' use lists, whose order the allocator's spill weights (sums of
  // floating-point numbers) and other passes depend on.
  void restore(ArrayRef<MachineInstr *> Orig,
               SlotIndexes::RangeCheckpoint &Checkpoint) {
    // Rebuild the region from its top: each instruction goes right after the
    // one placed before it.
    RegionEnd = RegionBegin;
    for (MachineInstr *MI : Orig) {
      if (MI->getIterator() != RegionEnd) {
        BB->splice(RegionEnd, BB, MI->getIterator());
        if (!MI->isDebugInstr())
          LIS->handleMove(*MI, true);
      }
      if (MI->isDebugInstr()) {
        RegionEnd = std::next(MI->getIterator());
        continue;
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
    LIS->getSlotIndexes()->restoreRange(Checkpoint);
  }
};

// A value defined in a region and used nowhere in it gets an artificial edge
// to the region's exit whose latency is the def's latency less one: the value
// is assumed to be read right after the region ends. In a single-block loop
// that holds for the loop exit only. On the back edge, which is the path
// taken, the reader is in the next iteration of the block itself, and on an
// in-order machine it issues no earlier than its depth into that iteration:
// an accumulator read by the next iteration's FMA after that iteration's
// loads has the load latency to become ready. The exit edge charges the
// def's latency anyway, so a bottom-up zone places latency-insensitive
// instructions after the def to cover it, and they are no longer there to
// fill the stall that really occurs, between the loads and the FMA (in HIP
// sgemm's inner loop, a 24-cycle load latency left uncovered to cover an
// 8-cycle FMA latency that was already hidden).
//
// For the live-out defs of a single-block loop, lower the exit edge's latency
// by the smallest depth of the instructions that read the carried value at
// the top of the block, as ScheduleDAGMILive::computeCyclicCriticalPath
// measures loop-carried slack. The instructions of the block after the
// region only add to that distance. The latency stays as built when a reader
// of the carried value is outside the region, when the block reads the new
// value after the region, or when the def also defines a value that is not
// loop-carried.
class LoopCarriedExitLatency : public ScheduleDAGMutation {
public:
  void apply(ScheduleDAGInstrs *DAGInstrs) override {
    auto *DAG = static_cast<ScheduleDAGMILive *>(DAGInstrs);
    LiveIntervals *LIS = DAG->getLIS();
    if (!LIS || DAG->SUnits.empty())
      return;
    MachineBasicBlock *BB = DAG->SUnits.front().getInstr()->getParent();
    if (!BB->isSuccessor(BB))
      return;
    SlotIndex Start = LIS->getMBBStartIdx(BB), End = LIS->getMBBEndIdx(BB);

    // The exit latency a live-out def needs, or the latency as built.
    auto Needed = [&](SUnit &SU, unsigned Lat) {
      unsigned Need = 0;
      bool Any = false;
      MachineInstr &MI = *SU.getInstr();
      for (const MachineOperand &MO : MI.all_defs()) {
        Register Reg = MO.getReg();
        if (!Reg.isVirtual() || MO.isDead())
          continue;
        if (MO.getSubReg())
          return Lat;
        const LiveInterval &LI = LIS->getInterval(Reg);
        const VNInfo *Out = LI.getVNInfoBefore(End);
        SlotIndex DefIdx =
            LIS->getInstructionIndex(MI).getRegSlot(MO.isEarlyClobber());
        if (!Out || Out->def != DefIdx)
          return Lat;
        // The value the next iteration reads: the block's live-in PHI value.
        const VNInfo *In = LI.getVNInfoAt(Start);
        if (!In || !In->isPHIDef() || In->def != Start)
          return Lat;
        unsigned MinDepth = UINT_MAX;
        for (MachineInstr &UseMI : DAG->MRI.use_nodbg_instructions(Reg)) {
          if (UseMI.getParent() != BB)
            continue;
          LiveQueryResult LRQ = LI.Query(LIS->getInstructionIndex(UseMI));
          const SUnit *UseSU = DAG->getSUnit(&UseMI);
          // A reader of the new value after the region, in this iteration.
          if (LRQ.valueIn() == Out && !UseSU)
            return Lat;
          if (LRQ.valueIn() != In)
            continue;
          if (!UseSU)
            return Lat;
          MinDepth = std::min(MinDepth, UseSU->getDepth());
        }
        if (MinDepth == UINT_MAX)
          return Lat;
        Need = std::max(Need, Lat > MinDepth ? Lat - MinDepth : 0);
        Any = true;
      }
      return Any ? Need : Lat;
    };

    SmallVector<SDep, 8> Lower;
    for (const SDep &D : DAG->ExitSU.Preds)
      if (D.isArtificial() && D.getLatency() > 0 && D.getSUnit()->isInstr()) {
        unsigned Need = Needed(*D.getSUnit(), D.getLatency());
        if (Need < D.getLatency()) {
          SDep New = D;
          New.setLatency(Need);
          Lower.push_back(New);
        }
      }
    for (SDep &New : Lower) {
      for (const SDep &D : DAG->ExitSU.Preds)
        if (D.isArtificial() && D.getSUnit() == New.getSUnit()) {
          DAG->ExitSU.removePred(D);
          break;
        }
      DAG->ExitSU.addPred(New);
    }
  }
};

} // end anonymous namespace

static void addLoopCarriedLatency(ScheduleDAGMILive *DAG) {
  if (LoopCarriedLatency)
    DAG->addMutation(std::make_unique<LoopCarriedExitLatency>());
}

ScheduleDAGMILive *llvm::createVortexWindowSchedLive(MachineSchedContext *C) {
  auto Strategy = std::make_unique<VortexWindowSchedStrategy>(C);
  VortexWindowSchedStrategy *S = Strategy.get();
  auto *DAG = new VortexScheduleDAGMILive(C, std::move(Strategy));
  DAG->setVortexStrategy(S);
  DAG->addMutation(createCopyConstrainDAGMutation(DAG->TII, DAG->TRI));
  addLoopCarriedLatency(DAG);
  return DAG;
}

ScheduleDAGMILive *llvm::createVortexSchedLive(MachineSchedContext *C) {
  ScheduleDAGMILive *DAG =
      new VortexScheduleDAGMILive(C, std::make_unique<GenericScheduler>(C));
  DAG->addMutation(createCopyConstrainDAGMutation(DAG->TII, DAG->TRI));
  const auto &MacroFusions = C->MF->getSubtarget().getMacroFusions();
  if (!MacroFusions.empty())
    DAG->addMutation(createMacroFusionDAGMutation(MacroFusions));
  addLoopCarriedLatency(DAG);
  return DAG;
}
