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
// The window state is zero at function entry, calls, returns, traps and around
// divergence (vx_split/vx_join/vx_pred/vx_tmc), and at inline asm. A
// conditional branch also needs the rd window zero: branch relaxation, which
// runs after this pass, may turn it into a branch over a `jal x0`.
//
// A second instance (CheckOnly) runs after that relaxation and replays the
// windows, so an instruction inserted after placement without its windows is
// a build error rather than code that names the wrong registers.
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

#include "RISCV.h"
#include "RISCVInstrInfo.h"
#include "RISCVSubtarget.h"
#include "RISCVVortexWindowModel.h"
#include "llvm/ADT/DenseMap.h"
#include "llvm/ADT/PostOrderIterator.h"
#include "llvm/ADT/Statistic.h"
#include "llvm/CodeGen/MachineFunctionPass.h"
#include "llvm/CodeGen/MachineInstrBuilder.h"
#include "llvm/CodeGen/ScheduleDAGInstrs.h"
#include "llvm/Support/CommandLine.h"
#include "llvm/Support/ErrorHandling.h"
#include <limits>
#include <tuple>

using namespace llvm;
using namespace llvm::RISCVVortexWindows;

#define DEBUG_TYPE "riscv-vortex-reg-window"
#define PASS_NAME "RISC-V Vortex register window placement"

STATISTIC(NumRwin, "Number of vx_rwin instructions inserted");

// Off by default: a vx_rwin or vx_rpfx fuses with the next instruction in the
// fetched line, so fewer switches save little, while reordering can pull apart
// the independent instructions that hide a dependency chain's latency.
static cl::opt<bool> EnableReorder(
    "riscv-vortex-rwin-reorder", cl::Hidden, cl::init(false),
    cl::desc("Reorder independent instructions so consecutive ones share "
             "register windows"));
static cl::opt<bool> FetchParity(
    "riscv-vortex-rwin-parity", cl::Hidden, cl::init(true),
    cl::desc("Align functions to 8 bytes and place window writes where they "
             "fuse with the next instruction (the first word of a fetch pair)"));
static cl::opt<bool> ReorderLatency(
    "riscv-vortex-rwin-reorder-latency", cl::Hidden, cl::init(false),
    cl::desc("Reorder independent instructions so consecutive ones share "
             "register windows, choosing only among those the scheduling "
             "model lets issue with the shortest stall (implies "
             "-riscv-vortex-rwin-reorder)"));
static cl::opt<unsigned> ReorderReach(
    "riscv-vortex-rwin-reorder-reach", cl::Hidden, cl::init(8),
    cl::desc("How far ahead of the earliest unscheduled instruction the "
             "reorder may pick one (0 = anywhere in the region)"));

namespace {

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
        unsigned Stall =
            ReorderLatency ? std::max(ReadyCycle(Ready[K]), Cycle) - Cycle : 0;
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
      for (const SDep &D : SU.Succs) {
        unsigned S = D.getSUnit()->NodeNum;
        if (S < NU && --Preds[S] == 0)
          Ready.push_back(S);
      }
    }
    assert(Order.size() == N && "region not fully scheduled");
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

bool RISCVVortexRegWindow::runOnMachineFunction(MachineFunction &MF) {
  const auto &ST = MF.getSubtarget<RISCVSubtarget>();
  unsigned MaxRegs = RISCV::getVortexMaxRegs(ST);
  if (MaxRegs <= 32 || skipFunction(MF.getFunction()))
    return false;

  TII = ST.getInstrInfo();
  Model = std::make_unique<WindowModel>(MF, MaxRegs / 32);

  if (CheckOnly) {
    // The study modes leave the sticky windows zero and are not replayed.
    if (RISCV::getVortexRwinMode() == 0)
      checkPlacement(MF);
    Model.reset();
    return false;
  }

  // Study modes modelling 64-bit encodings: a one-instruction prefix carries
  // the windows of the instruction after it (mode 1: only where needed; mode
  // 2: on every instruction), and the sticky windows stay zero.
  if (unsigned Mode = RISCV::getVortexRwinMode()) {
    bool Modified = false;
    for (auto &MBB : MF) {
      for (auto &MI : make_early_inc_range(MBB)) {
        if (MI.isMetaInstruction() || MI.getOpcode() == RISCV::VX_RPFX)
          continue;
        // nothing may split a block's terminators (a later jump has no
        // register operand to window)
        if (MI.isTerminator() && MI.getIterator() != MBB.getFirstTerminator())
          continue;
        Req R = Model->requirement(MI);
        bool Needed = false;
        for (auto W : R.W)
          Needed |= W > 0;
        if (!Needed && Mode == 1)
          continue;
        auto B = BuildMI(MBB, MI, MI.getDebugLoc(), TII->get(RISCV::VX_RPFX));
        for (auto W : R.W)
          B.addImm(W > 0 ? W : 0);
        ++NumRwin;
        Modified = true;
      }
    }
    Model.reset();
    return Modified;
  }

  if (EnableReorder || ReorderLatency) {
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
  if (FetchParity && Model->parityKnown(MF)) {
    MF.ensureAlignment(Align(8));
    Model->planParity(MF, Reqs, FP);
  }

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

// Replays the windows of every reachable block from the state its predecessors
// leave (window zero at the entry, unknown where they disagree) and fails on
// an instruction whose operands are not in the windows it runs under.
void RISCVVortexRegWindow::checkPlacement(MachineFunction &MF) {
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
      unsigned E = (MBB == &MF.front()) ? 0u : Undef;
      for (MachineBasicBlock *Pred : MBB->predecessors()) {
        auto It = Exit.find(Pred);
        if (It == Exit.end() || It->second == Undef)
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
      if (MI.getOpcode() == RISCV::VX_RWIN) {
        S = apply(MI, S);
        continue;
      }
      if (MI.getOpcode() == RISCV::VX_RPFX) {
        Pfx = &MI;
        continue;
      }
      Req R = Model->requirement(MI);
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
