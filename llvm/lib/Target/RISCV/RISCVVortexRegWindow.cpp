//===-- RISCVVortexRegWindow.cpp - Place Vortex register-window writes ----===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// Vortex register windows give each instruction field (rd, rs1, rs2, rs3) a
// 3-bit window: the register a field names is (window << 5) | field. Register
// allocation sees x0..x(N-1); this pass inserts VX_RWIN so that, at every
// instruction, each field's window equals the block of the register encoded in
// it. Field 0 names x0 only in window 0, so an x0 operand needs window 0.
//
// The window state is zero at function entry, landing pads, calls, returns,
// traps and around divergence (vx_split/vx_join/vx_pred/vx_tmc), and at inline
// asm. A conditional branch also needs the rd window zero: branch relaxation,
// which runs after this pass, may turn it into a branch over a `jal x0`.
//
// A second instance (CheckOnly) runs after that relaxation and replays the
// windows, so an instruction inserted after placement without its windows is
// a build error rather than code that names the wrong registers.
//
// With compressed instructions a `mv` (addi rd, rs, 0) without window
// registers keeps its 32-bit form where the rs1 or rs2 window is not zero:
// c.mv expands to `add rd, x0, rs`, which reads x0 and its source in fields
// the 32-bit form leaves free.
//
// Within a block the placement is exact (dynamic programming over the window
// states). Across blocks a forward dataflow fixes each block's entry state;
// a block whose predecessors disagree starts from an unknown state. A block
// with a single successor prefers to end in the state its successor wants, so
// loop bodies close in the state the loop header needs and the switch into
// that state lands in the preheader.
//
// A window write fuses with the instruction after it only when it is the first
// word of an 8-byte fetch pair (PC % 8 == 0); otherwise it takes a fetch slot
// of its own. Functions are 8-byte aligned so that every instruction's slot is
// known, and once the dataflow has fixed each block's entry and exit states, a
// last pass replans each block in layout order with the slot parity in the
// state: a write costs one in an even slot and more in an odd one, and a
// switch may move to an earlier or later instruction where that puts the
// writes into even slots.
//
// A commutable instruction (add, and, fmul, the multiplicands of fmadd, ...)
// whose two commutable operands sit in different windows also fits the state
// with those two fields' windows swapped; the placement commutes it where that
// saves a write.
//
//===----------------------------------------------------------------------===//

#include "MCTargetDesc/RISCVBaseInfo.h"
#include "RISCV.h"
#include "RISCVInstrInfo.h"
#include "RISCVMachineFunctionInfo.h"
#include "RISCVSubtarget.h"
#include "RISCVVortexWindowModel.h"
#include "llvm/ADT/DenseMap.h"
#include "llvm/ADT/PostOrderIterator.h"
#include "llvm/ADT/Statistic.h"
#include "llvm/CodeGen/MachineBlockFrequencyInfo.h"
#include "llvm/CodeGen/MachineBranchProbabilityInfo.h"
#include "llvm/CodeGen/MachineDominators.h"
#include "llvm/CodeGen/MachineFunctionPass.h"
#include "llvm/CodeGen/MachineInstrBuilder.h"
#include "llvm/CodeGen/MachineLoopInfo.h"
#include "llvm/CodeGen/ScheduleDAGInstrs.h"
#include "llvm/MC/MCInst.h"
#include "llvm/Support/CommandLine.h"
#include "llvm/Support/ErrorHandling.h"
#include <limits>
#include <numeric>
#include <optional>
#include <tuple>

using namespace llvm;
using namespace llvm::RISCVVortexWindows;

#define DEBUG_TYPE "riscv-vortex-reg-window"
#define PASS_NAME "RISC-V Vortex register window placement"

STATISTIC(NumRwin, "Number of vx_rwin instructions inserted");
STATISTIC(NumMoveKept, "Moves kept at 32 bits for the rs2 window");

static cl::opt<bool> FetchParity(
    "riscv-vortex-rwin-parity", cl::Hidden, cl::init(true),
    cl::desc("Align functions to 8 bytes and place window writes where they "
             "fuse with the next instruction (the first word of a fetch pair)"));
static cl::opt<bool> ReorderLatency(
    "riscv-vortex-rwin-reorder-latency", cl::Hidden, cl::init(true),
    cl::desc("Reorder independent instructions so consecutive ones share "
             "register windows, choosing only among those the scheduling "
             "model lets issue with the shortest stall"));
static cl::opt<unsigned> ReorderReach(
    "riscv-vortex-rwin-reorder-reach", cl::Hidden, cl::init(8),
    cl::desc("How far ahead of the earliest unscheduled instruction the "
             "reorder may pick one (0 = anywhere in the region)"));
namespace {
enum ReorderGainMode { GainAlways, GainWindow, GainWindowOrCycles };
} // namespace
static cl::opt<ReorderGainMode> ReorderGain(
    "riscv-vortex-rwin-reorder-gain", cl::Hidden,
    cl::init(GainWindowOrCycles),
    cl::desc("Which reordered regions that issue no later are kept"),
    cl::values(clEnumValN(GainAlways, "always", "all of them"),
               clEnumValN(GainWindow, "window",
                          "those whose window placement costs less"),
               clEnumValN(GainWindowOrCycles, "window-or-cycles",
                          "those that issue sooner or whose window "
                          "placement costs less")));
static cl::opt<bool> ReorderBoundary(
    "riscv-vortex-rwin-reorder-boundary", cl::Hidden, cl::init(true),
    cl::desc("Count the instruction after a region (a branch, vx_pred, ...) "
             "when comparing a reordered region's cycles with its own order's"));
static cl::opt<bool> ReorderTieFill(
    "riscv-vortex-rwin-reorder-tie-fill", cl::Hidden, cl::init(true),
    cl::desc("With -riscv-vortex-rwin-reorder-gain=window-or-cycles, also "
             "keep a tied reorder that issues the region's instructions "
             "sooner in total (it fills a latency shadow) and still ends no "
             "later when the region's loads miss"));
static cl::opt<unsigned> ReorderMissSlots(
    "riscv-vortex-rwin-reorder-miss-slots", cl::Hidden, cl::init(5),
    cl::desc("Slots an L1 miss adds to a load's latency when "
             "-riscv-vortex-rwin-reorder-tie-fill checks a tie"));
static cl::opt<bool> ParityTieBreak(
    "riscv-vortex-rwin-parity-tiebreak", cl::Hidden, cl::init(true),
    cl::desc("With -riscv-vortex-rwin-parity, count a window write that does "
             "not fuse as one write plus a tie-breaking fraction instead of "
             "-riscv-vortex-rwin-alone-cost writes, so that the placement "
             "does not add writes to make others fuse"));
static cl::opt<unsigned> ParityHotFreq(
    "riscv-vortex-rwin-parity-hot-freq", cl::Hidden, cl::init(16),
    cl::desc("With -riscv-vortex-rwin-parity-tiebreak, keep the full "
             "-riscv-vortex-rwin-alone-cost in blocks expected to run at least "
             "this many times: their frequency relative to the function entry "
             "times the function's entry count (a profile's, or the runs per "
             "launch of -riscv-vortex-launch-calls), else times 32 in a "
             "kernel entry and 1 elsewhere (0: in none)"));

namespace {

// With -riscv-vortex-rwin-parity-tiebreak, what a window write that does not
// fuse costs on top of OpUnit: more than a commutation, so that fusing wins a
// tie, and small enough that an extra write pays only if it lets more than
// OpUnit / AloneTieBreak writes of a block fuse.
constexpr uint32_t AloneTieBreak = 2;
// For -riscv-vortex-rwin-parity-hot-freq, the block frequencies of a kernel
// entry count this many times. Relative to its function's entry, a block's
// frequency cannot tell hot code from cold, but a kernel entry is the root
// of every launch: each warp runs it, so its straight-line code is hot. With
// this factor (the threads of one warp, a tuning choice measured on the
// hot set, not a count of fetches, which happen once per warp) only the
// blocks of a kernel entry that run less than once per
// KernelEntryCalls / -riscv-vortex-rwin-parity-hot-freq entries are cold.
constexpr double KernelEntryCalls = 32;

// Dependence graph of a region, built post-RA; the pass orders it itself.
class WindowDAG : public ScheduleDAGInstrs {
public:
  WindowDAG(MachineFunction &MF)
      : ScheduleDAGInstrs(MF, nullptr, /*RemoveKillFlags=*/true) {}
  void schedule() override {}
  /// Moves each debug value of the region back after the instruction it
  /// followed, once the region's instructions are in their new order.
  void placeDebugValues(MachineBasicBlock &MBB);
};

class RISCVVortexRegWindow : public MachineFunctionPass {
public:
  static char ID;
  explicit RISCVVortexRegWindow(bool CheckOnly = false)
      : MachineFunctionPass(ID), CheckOnly(CheckOnly) {}

  bool runOnMachineFunction(MachineFunction &MF) override;
  StringRef getPassName() const override { return PASS_NAME; }
  void getAnalysisUsage(AnalysisUsage &AU) const override {
    AU.setPreservesCFG();
    MachineFunctionPass::getAnalysisUsage(AU);
  }

private:
  bool CheckOnly;
  const RISCVInstrInfo *TII = nullptr;
  std::unique_ptr<WindowModel> Model;

  bool isRegionBoundary(const MachineInstr &MI) const;
  void reorderBlock(MachineBasicBlock &MBB, WindowDAG &DAG);
  void checkPlacement(MachineFunction &MF);
  uint32_t aloneCost(double Freq) const;
  void
  planFetchParity(MachineFunction &MF,
                  const DenseMap<const MachineBasicBlock *, BlockReqs> &Reqs,
                  FunctionPlan &FP);
};

} // end anonymous namespace

char RISCVVortexRegWindow::ID = 0;

INITIALIZE_PASS(RISCVVortexRegWindow, DEBUG_TYPE, PASS_NAME, false, false)

FunctionPass *llvm::createRISCVVortexRegWindowPass(bool CheckOnly) {
  return new RISCVVortexRegWindow(CheckOnly);
}

// Debug instructions never split a region: they would make -g change the
// code (WindowDAG::placeDebugValues puts them back).
bool RISCVVortexRegWindow::isRegionBoundary(const MachineInstr &MI) const {
  const MachineBasicBlock *MBB = MI.getParent();
  if (MI.isDebugInstr())
    return false;
  if (MI.isCall() || MI.isInlineAsm() ||
      TII->isSchedulingBoundary(MI, MBB, *MBB->getParent()))
    return true;
  Req R = Model->requirement(MI);
  bool AllZero = true;
  for (auto W : R.W)
    AllZero &= (W == 0);
  return AllZero;
}

// The cycle after the model issues the last of the region's instructions in
// the order Seq (region indices), one a cycle, each once its operands are
// ready; Issue gets each one's issue cycle. A value a load produces is ready
// MissSlots later than the model's latency (0, or an L1 miss).
static unsigned issueOrder(const ScheduleDAGInstrs &DAG, ArrayRef<unsigned> Seq,
                           unsigned MissSlots, std::vector<unsigned> &Issue) {
  const unsigned NU = Seq.size();
  Issue.assign(NU, 0);
  unsigned Cycle = 0;
  for (unsigned U : Seq) {
    unsigned C = Cycle;
    for (const SDep &D : DAG.SUnits[U].Preds) {
      const SUnit *P = D.getSUnit();
      if (P->NodeNum >= NU)
        continue;
      unsigned Miss = D.getKind() == SDep::Data && P->getInstr()->mayLoad()
                          ? MissSlots
                          : 0;
      C = std::max(C, Issue[P->NodeNum] + D.getLatency() + Miss);
    }
    Issue[U] = C;
    Cycle = C + 1;
  }
  return Cycle;
}

// Post-RA list scheduling of each region (no reordering across calls,
// divergence or other window-zero points): among the instructions whose
// dependences are met, take the earliest one the current windows already
// satisfy, else the earliest one. A phase whose operands span several blocks
// then switches once per block instead of once per element. With a reach, only
// instructions that close to the earliest unscheduled one are candidates, so
// the order keeps the scheduler's spacing of loads and long-latency operations.
// With the latency rule, the candidates are further narrowed to those whose
// operands the scheduling model makes ready soonest, one instruction issuing
// per cycle: the window agreement only breaks the ties of the latency order.
// The new order is kept only for a gain over the region's own order, counted
// up to the instruction after the region (the boundary, gain and tie-fill
// rules below).
void RISCVVortexRegWindow::reorderBlock(MachineBasicBlock &MBB,
                                        WindowDAG &DAG) {
  for (auto I = MBB.begin(), E = MBB.end(); I != E;) {
    if (isRegionBoundary(*I)) {
      ++I;
      continue;
    }
    auto Begin = I;
    unsigned N = 0; // instructions to order, debug ones left out
    while (I != E && !isRegionBoundary(*I)) {
      N += !I->isDebugInstr();
      ++I;
    }
    auto End = I;
    if (N < 3)
      continue;

    DAG.startBlock(&MBB);
    DAG.enterRegion(&MBB, Begin, End, N);
    DAG.buildSchedGraph(nullptr);
    const unsigned NU = DAG.SUnits.size();
    std::vector<Req> R(NU);
    std::vector<unsigned> Preds(NU, 0);
    for (SUnit &SU : DAG.SUnits) {
      R[SU.NodeNum] = Model->requirement(*SU.getInstr());
      for (const SDep &D : SU.Preds)
        if (D.getSUnit()->NodeNum < NU)
          ++Preds[SU.NodeNum];
    }
    SmallVector<unsigned, 32> Ready;
    for (unsigned U = 0; U < NU; ++U)
      if (!Preds[U])
        Ready.push_back(U);
    int8_t Cur[NumFields] = {AnyWin, AnyWin, AnyWin, AnyWin};
    SmallVector<MachineInstr *, 64> Order;
    SmallVector<unsigned, 64> OrderU; // Order as region indices
    // Issue cycle of each scheduled instruction, and the cycle the next one
    // issues in at the earliest.
    std::vector<unsigned> Issue(NU, 0);
    unsigned Cycle = 0;
    auto ReadyCycle = [&](unsigned U) {
      unsigned C = 0;
      for (const SDep &D : DAG.SUnits[U].Preds)
        if (D.getSUnit()->NodeNum < NU)
          C = std::max(C, Issue[D.getSUnit()->NodeNum] + D.getLatency());
      return C;
    };
    while (!Ready.empty()) {
      unsigned BestIdx = 0;
      bool BestFits = false;
      unsigned BestStall = std::numeric_limits<unsigned>::max();
      // every dependence points forward in the original order, so the earliest
      // unscheduled instruction is always ready
      unsigned First = *std::min_element(Ready.begin(), Ready.end());
      for (unsigned K = 0; K < Ready.size(); ++K) {
        if (ReorderReach && Ready[K] > First + ReorderReach)
          continue;
        unsigned Stall = std::max(ReadyCycle(Ready[K]), Cycle) - Cycle;
        const Req &Q = R[Ready[K]];
        bool Fits = true;
        for (unsigned F = 0; F < NumFields; ++F)
          Fits &= Q.W[F] == AnyWin || Cur[F] == AnyWin || Q.W[F] == Cur[F];
        if (std::make_tuple(Stall, !Fits, Ready[K]) <
            std::make_tuple(BestStall, !BestFits, Ready[BestIdx])) {
          BestIdx = K;
          BestFits = Fits;
          BestStall = Stall;
        }
      }
      unsigned U = Ready[BestIdx];
      Ready.erase(Ready.begin() + BestIdx);
      Issue[U] = std::max(ReadyCycle(U), Cycle);
      Cycle = Issue[U] + 1;
      for (unsigned F = 0; F < NumFields; ++F)
        if (R[U].W[F] != AnyWin)
          Cur[F] = R[U].W[F];
      SUnit &SU = DAG.SUnits[U];
      Order.push_back(SU.getInstr());
      OrderU.push_back(U);
      for (const SDep &D : SU.Succs) {
        unsigned S = D.getSUnit()->NodeNum;
        if (S < NU && --Preds[S] == 0)
          Ready.push_back(S);
      }
    }
    assert(Order.size() == N && "region not fully scheduled");
    // The greedy choice above weighs the stall of the next instruction only:
    // taking an instruction that shares the windows before one that starts a
    // longer dependence chain can make that chain stall at its end. The window
    // agreement only breaks ties of the latency order, so an order the model
    // issues later than the region's own order is not kept, and a tie only
    // under the rules below.
    //
    // The instruction after the region (a vx_pred, a branch, a call) issues
    // once the region's results it reads are ready: an order that delays
    // them only moves the stall there. Bounded counts it: the end E of an
    // order whose issue cycles are Iss, with loads MissSlots late.
    auto Bounded = [&](const std::vector<unsigned> &Iss, unsigned E,
                       unsigned MissSlots) {
      if (!ReorderBoundary || End == MBB.end())
        return E;
      const TargetRegisterInfo *TRI = DAG.TRI;
      for (const MachineOperand &MO : End->uses()) {
        if (!MO.isReg() || !MO.getReg() || MO.getReg() == RISCV::X0 ||
            !MO.readsReg())
          continue;
        for (unsigned U = NU; U-- > 0;) {
          const SUnit &SU = DAG.SUnits[U];
          if (!SU.getInstr()->modifiesRegister(MO.getReg(), TRI))
            continue;
          E = std::max(E, Iss[U] + SU.Latency +
                              (SU.getInstr()->mayLoad() ? MissSlots : 0));
          break;
        }
      }
      return E;
    };
    SmallVector<unsigned, 64> GivenU(NU);
    std::iota(GivenU.begin(), GivenU.end(), 0);
    std::vector<unsigned> GivenIssue;
    unsigned Given = issueOrder(DAG, GivenU, 0, GivenIssue);
    Given = Bounded(GivenIssue, Given, 0);
    Cycle = Bounded(Issue, Cycle, 0);
    // A reorder is kept only for a gain the model sees: it issues sooner, or
    // its windows cost fewer writes. A tie is a guess of the slot-rounded
    // model (an ALU pair ties with a load, RISCVSchedVortex.td), and it goes
    // either way on the pipeline: a tied reorder that puts a load's user in
    // front of the instruction a vx_pred waits for delays the vx_pred by the
    // load's real latency. So a tie keeps the region's own order, unless it
    // fills a latency shadow and holds when the loads miss (TieFill below).
    bool Keep = Cycle <= Given;
    uint32_t WinNew = 0, WinGiven = 0;
    if (Keep && ReorderGain != GainAlways) {
      // Each order is costed between the boundaries around the region, with
      // their own window needs (all zero for a call or divergence, the rd
      // window for a branch, none for a CFI), from and to an unknown state.
      // The cost counts window writes: the slot parity the final placement
      // also weighs depends on where the region lands, not on its order.
      const unsigned NS = Model->numStates();
      auto WinCost = [&](auto &&InstrOf) {
        BlockReqs V;
        auto Add = [&](MachineInstr &MI) {
          Req Q = Model->requirement(MI);
          Model->addCommutation(MI, Q);
          V.push_back({&MI, Q});
        };
        if (Begin != MBB.begin())
          Add(*std::prev(Begin));
        for (unsigned K = 0; K < NU; ++K)
          Add(*InstrOf(K));
        if (End != MBB.end())
          Add(*End);
        return Model->planBlock(V, NS, NS).CostToTarget;
      };
      WinNew = WinCost([&](unsigned K) { return Order[K]; });
      WinGiven = WinCost([&](unsigned K) { return DAG.SUnits[K].getInstr(); });
      Keep = WinNew < WinGiven ||
             (ReorderGain == GainWindowOrCycles && Cycle < Given);
    }
    // Every latency of the model is slot-rounded; what sets a load apart is
    // its variance: an L1 miss adds ~26 cycles, ~5 slots. A tie is kept when
    // the reorder issues the region sooner in total, so that it fills a
    // latency shadow the region's own order leaves empty (an independent lui
    // in an fcvt's latency, ahead of the fmul that waits for the fcvt), and
    // still ends no later, boundary included, when every load of the region
    // misses. A reorder that issues a load's user ahead of the instruction
    // the boundary waits for loses under the miss and keeps the given order.
    bool TieFill = false;
    if (!Keep && ReorderTieFill && ReorderGain == GainWindowOrCycles &&
        Cycle == Given && WinNew == WinGiven) {
      uint64_t SumNew = 0, SumGiven = 0;
      for (unsigned U = 0; U < NU; ++U) {
        SumNew += Issue[U];
        SumGiven += GivenIssue[U];
      }
      if (SumNew < SumGiven) {
        std::vector<unsigned> MissIssue;
        unsigned MissNew = issueOrder(DAG, OrderU, ReorderMissSlots, MissIssue);
        MissNew = Bounded(MissIssue, MissNew, ReorderMissSlots);
        unsigned MissGiven =
            issueOrder(DAG, GivenU, ReorderMissSlots, MissIssue);
        MissGiven = Bounded(MissIssue, MissGiven, ReorderMissSlots);
        TieFill = Keep = MissNew <= MissGiven;
      }
    }
    LLVM_DEBUG({
      dbgs() << "reorder " << printMBBReference(MBB) << ": " << NU
             << " instrs, " << Cycle << " cycles against " << Given;
      if (Cycle <= Given && ReorderGain != GainAlways)
        dbgs() << ", window cost " << WinNew << " against " << WinGiven;
      dbgs() << (TieFill ? ", tie fills a shadow" : "")
             << (Keep ? "" : ", order kept") << "\n";
    });
    if (Keep)
      for (MachineInstr *MI : Order)
        MBB.splice(End, &MBB, MI->getIterator());
    DAG.placeDebugValues(MBB);
    DAG.exitRegion();
    DAG.finishBlock();
  }
}

// As ScheduleDAGMI::placeDebugValues: the debug values the dependence graph
// paired with the instruction before them go back after it, top down; the
// region's first one, and the debug instructions it does not pair (labels),
// stay at the region's start, where the reordered instructions left them.
void WindowDAG::placeDebugValues(MachineBasicBlock &MBB) {
  for (auto &[DbgMI, Prev] : reverse(DbgValues))
    MBB.splice(std::next(Prev->getIterator()), &MBB, DbgMI);
  DbgValues.clear();
  FirstDbgValue = nullptr;
}

// Whether MF will hold a window write: one the plan places, or one already in
// the code (the window intrinsics).
static bool hasWindowWrites(const MachineFunction &MF, const FunctionPlan &FP) {
  for (const auto &[MBB, P] : FP.Plans)
    if (P.numOps())
      return true;
  for (const MachineBasicBlock &MBB : MF)
    for (const MachineInstr &MI : MBB)
      if (MI.getOpcode() == RISCV::VX_RWIN || MI.getOpcode() == RISCV::VX_RPFX)
        return true;
  return false;
}

bool RISCVVortexRegWindow::runOnMachineFunction(MachineFunction &MF) {
  const auto &ST = MF.getSubtarget<RISCVSubtarget>();
  unsigned MaxRegs = RISCV::getVortexMaxRegs(ST);
  if (MaxRegs <= 32 || skipFunction(MF.getFunction()))
    return false;

  TII = ST.getInstrInfo();
  Model = std::make_unique<WindowModel>(MF, MaxRegs / 32);

  if (CheckOnly) {
    checkPlacement(MF);
    Model.reset();
    return false;
  }

  if (ReorderLatency) {
    WindowDAG DAG(MF);
    for (auto &MBB : MF)
      reorderBlock(MBB, DAG);
  }

  // Requirements of every block, in order, and the cross-block placement.
  DenseMap<const MachineBasicBlock *, BlockReqs> Reqs;
  for (auto &MBB : MF)
    Reqs[&MBB] = Model->blockRequirements(MBB, namedReg, ReqMode::Exact);
  FunctionPlan FP = Model->planFunction(MF, Reqs);
  auto &Plans = FP.Plans;

  // Fetch parity: with entries and exits fixed, replan every block in layout
  // order from the parity of its first slot (WindowModel::planParity).
  // A function without a window write has nothing to fuse: it keeps its
  // plain alignment and layout, which the 8-byte alignment would only shift
  // against the instruction cache lines.
  if (FetchParity && hasWindowWrites(MF, FP) && Model->parityKnown(MF))
    planFetchParity(MF, Reqs, FP);

  bool Modified = false;
  ReversePostOrderTraversal<MachineFunction *> RPOT(&MF);
  for (auto *MBB : RPOT) {
    for (auto &[MI, R] : Plans[MBB].Prefixes) {
      auto B = BuildMI(*MI->getParent(), MI, MI->getDebugLoc(),
                       TII->get(RISCV::VX_RPFX));
      for (auto W : R.W)
        B.addImm(W > 0 ? W : 0);
      ++NumRwin;
      Modified = true;
    }
    for (auto &[MI, R] : Plans[MBB].Commutes) {
      unsigned Opc = MI->getOpcode();
      if (TII->commuteInstruction(*MI, /*NewMI=*/false, R.OpA, R.OpB) != MI ||
          MI->getOpcode() != Opc)
        report_fatal_error("vortex register windows: cannot commute " +
                           TII->getName(Opc));
      Modified = true;
    }
    for (auto &[MI, S] : Plans[MBB].Inserts) {
      BuildMI(*MI->getParent(), MI, MI->getDebugLoc(),
              TII->get(RISCV::VX_RWIN))
          .addImm(Model->field(S, 0))
          .addImm(Model->field(S, 1))
          .addImm(Model->field(S, 2))
          .addImm(Model->field(S, 3));
      ++NumRwin;
      Modified = true;
    }
  }

  checkPlacement(MF);

  Model.reset();
  return Modified;
}

// Each block's static frequency relative to the function entry (MBFI, from the
// branch probabilities and the loop structure); the pass keeps the CFG.
static DenseMap<const MachineBasicBlock *, double>
blockFrequencies(MachineFunction &MF) {
  MachineDominatorTree MDT(MF);
  MachineLoopInfo MLI(MDT);
  MachineBranchProbabilityInfo MBPI;
  MachineBlockFrequencyInfo MBFI(MF, MBPI, MLI);
  const double EntryFreq = double(MBFI.getEntryFreq().getFrequency());
  DenseMap<const MachineBasicBlock *, double> Freq;
  for (const MachineBasicBlock &MBB : MF)
    Freq[&MBB] = double(MBFI.getBlockFreq(&MBB).getFrequency()) / EntryFreq;
  return Freq;
}

// How many times MF's function runs, the unit of a block's runs for
// -riscv-vortex-rwin-parity-hot-freq: a profile's entry count, or the runs per
// launch of -riscv-vortex-launch-calls (RISCV::getVortexFunctionRuns), which
// also covers callbacks and callees; without either, KernelEntryCalls for a
// kernel entry and 1 for any other.
static double functionRuns(const MachineFunction &MF) {
  const Function &F = MF.getFunction();
  if (std::optional<double> Runs = RISCV::getVortexFunctionRuns(F))
    return *Runs;
  return RISCV::isVortexKernelEntry(F) ? KernelEntryCalls : 1;
}

// What a window write in an odd slot costs in a block that runs Freq times
// (functionRuns times its frequency relative to the function entry):
// -riscv-vortex-rwin-alone-cost writes, or with
// -riscv-vortex-rwin-parity-tiebreak one write and a tie-break, except where
// Freq is at least -riscv-vortex-rwin-parity-hot-freq: there the cycles the
// write costs matter more than its size.
uint32_t RISCVVortexRegWindow::aloneCost(double Freq) const {
  if (!ParityTieBreak || (ParityHotFreq && Freq >= ParityHotFreq))
    return Model->aloneCost();
  return OpUnit + AloneTieBreak;
}

// The fetch-parity replan of WindowModel::planParity over the blocks' Reqs and
// the plan FP, with each block's cost of an unfused write from aloneCost():
// with -riscv-vortex-rwin-parity-hot-freq the block's runs are functionRuns
// times its frequency relative to the entry.
void RISCVVortexRegWindow::planFetchParity(
    MachineFunction &MF,
    const DenseMap<const MachineBasicBlock *, BlockReqs> &Reqs,
    FunctionPlan &FP) {
  MF.ensureAlignment(Align(8));
  const bool ByFreq = ParityTieBreak && ParityHotFreq;
  DenseMap<const MachineBasicBlock *, double> Freq;
  double Calls = 0;
  if (ByFreq) {
    Freq = blockFrequencies(MF);
    Calls = functionRuns(MF);
  }
  auto AloneOf = [&](const MachineBasicBlock &MBB) {
    return aloneCost(ByFreq ? Calls * Freq.lookup(&MBB) : 0);
  };
  Model->planParity(MF, Reqs, FP, /*SizeOf=*/nullptr, /*PrologueWords=*/0,
                    AloneOf);
}

// Whether the AsmPrinter compresses MI to c.mv. The window requirement comes
// from the 32-bit form: `mv rd, rs` is `addi rd, rs, 0`, which leaves the rs2
// field free. c.mv expands to `add rd, x0, rs`, with the source in the rs2
// field and x0 in the rs1 field, so it reads the right registers only where
// both windows are 0. It is the one compressed form whose expansion puts a
// register of an instruction without window registers in a field its 32-bit
// form leaves free (a commuted c.add or c.mul comes from an instruction that
// pins all three fields); RISCVRVC::compress already keeps an instruction
// with a window register in its 32-bit form unless its expansion is itself.
static bool emitsCompressedMove(const MachineInstr &MI,
                                const RISCVSubtarget &ST) {
  if (!ST.hasStdExtCOrZca() || MI.getOpcode() != RISCV::ADDI)
    return false;
  MCInst In, Out;
  In.setOpcode(MI.getOpcode());
  for (const MachineOperand &MO : MI.operands()) {
    if (MO.isReg() && MO.isImplicit())
      continue;
    if (MO.isReg() && !RISCVRVC::isWindowedReg(MO.getReg()))
      In.addOperand(MCOperand::createReg(MO.getReg()));
    else if (MO.isImm())
      In.addOperand(MCOperand::createImm(MO.getImm()));
    else
      return false;
  }
  return RISCVRVC::compress(Out, In, ST) && Out.getOpcode() == RISCV::C_MV;
}

// Replays the windows of every reachable block from the state its predecessors
// leave (window zero at the entry and at a landing pad, unknown where they
// disagree) and fails on an instruction whose operands are not in the windows
// it runs under.
// Placement marks each move that c.mv would read wrongly to keep its 32-bit
// form; the CheckOnly instance fails on one that is not marked.
void RISCVVortexRegWindow::checkPlacement(MachineFunction &MF) {
  const auto &ST = MF.getSubtarget<RISCVSubtarget>();
  auto *RVFI = MF.getInfo<RISCVMachineFunctionInfo>();
  auto apply = [&](const MachineInstr &MI, unsigned S) {
    if (MI.getOpcode() != RISCV::VX_RWIN)
      return S;
    unsigned W[NumFields];
    for (unsigned F = 0; F < NumFields; ++F)
      W[F] = MI.getOperand(F).getImm();
    return Model->stateOf(W);
  };

  constexpr unsigned Undef = ~0u;
  const unsigned NS = Model->numStates();
  ReversePostOrderTraversal<MachineFunction *> RPOT(&MF);
  DenseMap<const MachineBasicBlock *, unsigned> Entry, Exit;
  for (bool Changed = true; Changed;) {
    Changed = false;
    for (MachineBasicBlock *MBB : RPOT) {
      unsigned E = (MBB == &MF.front() || MBB->isEHPad()) ? 0u : Undef;
      for (MachineBasicBlock *Pred : MBB->predecessors()) {
        auto It = Exit.find(Pred);
        if (MBB->isEHPad() || It == Exit.end() || It->second == Undef)
          continue;
        E = (E == Undef || E == It->second) ? It->second : NS;
      }
      unsigned X = E;
      if (X != Undef)
        for (const MachineInstr &MI : *MBB)
          X = apply(MI, X);
      auto [EIt, ENew] = Entry.try_emplace(MBB, E);
      auto [XIt, XNew] = Exit.try_emplace(MBB, X);
      if (ENew || XNew || EIt->second != E || XIt->second != X) {
        EIt->second = E;
        XIt->second = X;
        Changed = true;
      }
    }
  }

  for (MachineBasicBlock *MBB : RPOT) {
    unsigned S = Entry.lookup(MBB);
    if (S == Undef)
      S = NS;
    const MachineInstr *Pfx = nullptr;
    for (MachineInstr &MI : *MBB) {
      // Meta instructions emit nothing: a prefix applies past them.
      if (MI.isMetaInstruction())
        continue;
      bool IsRwin = MI.getOpcode() == RISCV::VX_RWIN;
      // The hardware spends a prefix on the next instruction, whatever it
      // is, so a window write right after one loses the prefix.
      if (Pfx && (IsRwin || MI.getOpcode() == RISCV::VX_RPFX))
        report_fatal_error("vortex register windows: a window write follows "
                           "a prefix in " + MF.getName());
      if (IsRwin) {
        S = apply(MI, S);
        continue;
      }
      if (MI.getOpcode() == RISCV::VX_RPFX) {
        Pfx = &MI;
        continue;
      }
      Req R = Model->requirement(MI);
      // A move under a nonzero rs1 or rs2 window keeps its 32-bit form.
      if (emitsCompressedMove(MI, ST)) {
        bool Zero = Pfx ? Pfx->getOperand(1).getImm() == 0 &&
                              Pfx->getOperand(2).getImm() == 0
                        : S != NS && Model->field(S, 1) == 0 &&
                              Model->field(S, 2) == 0;
        if (!Zero && !RVFI->isKeptUncompressed(MI)) {
          if (CheckOnly)
            report_fatal_error("vortex register windows: a move in " +
                               MF.getName() +
                               " is compressed under a nonzero rs2 window");
          RVFI->keepUncompressed(MI);
          ++NumMoveKept;
        }
      }
      if (Pfx) {
        for (unsigned F = 0; F < NumFields; ++F)
          if (R.W[F] != AnyWin && R.W[F] != Pfx->getOperand(F).getImm())
            report_fatal_error("vortex register windows: prefix check failed "
                               "at " + TII->getName(MI.getOpcode()) +
                               " in " + MF.getName());
        if (R.Fixed)
          report_fatal_error("vortex register windows: " +
                             TII->getName(MI.getOpcode()) +
                             " needs the warp's windows, not a prefix, in " +
                             MF.getName());
        Pfx = nullptr;
        continue;
      }
      if (!Model->satisfies(S, R))
        report_fatal_error("vortex register windows: " +
                           TII->getName(MI.getOpcode()) +
                           " runs in the wrong windows in " + MF.getName());
    }
    if (Pfx)
      report_fatal_error("vortex register windows: a prefix ends a block in " +
                         MF.getName());
  }
}
