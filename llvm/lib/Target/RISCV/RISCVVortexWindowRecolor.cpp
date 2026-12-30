//===-- RISCVVortexWindowRecolor.cpp - Window-aware register recoloring ---===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// The register allocator gives x32..x255 the same cost as x5..x31, so with
// Vortex register windows it leaves loop invariants in window zero and hot
// temporaries above it, splits arrays across a window boundary and lets a
// value's successive versions wander from window to window. Each of those
// costs window writes (vx_rwin, vx_rpfx) where the placement pass has to
// switch the fields' windows.
//
// After allocation and before the rewrite, this pass changes the assignment
// to lower the placement's own cost: the window writes the placement pass's
// per-block dynamic program inserts (RISCVVortexWindowModel), plus the copies
// that stop or start being identities. It tries three kinds of moves:
//
//  - exchanging two registers whole: every value on one takes the other, so
//    interference between values is unchanged and only register masks, fixed
//    registers and allocation orders have to be checked;
//  - moving one value to another window, into a register that is free over
//    its live range or held by a single value that can take its place;
//  - moving together the values one field names outside the window most of a
//    stretch uses, which no single move improves when each value alone only
//    shifts the switch to its neighbour.
//
// A move keeps a value's register-file bank (its register number modulo the
// banks), so the bank conflicts the allocation hints and the bank
// reassignment see do not change; the bank reassignment runs after this pass
// and moves values only within their window.
//
// A register group (a tuple of consecutive registers that one field names by
// its first) is one value on several registers. It moves whole: into an
// aligned tuple of its class in another window, so it never crosses a window
// boundary, and an exchange of registers becomes an exchange of two aligned
// blocks that hold the groups whole.
//
// Candidates are ranked by how many times the fields' windows change from one
// instruction to the next, which is cheap, and the best are priced with the
// dynamic program on the stretches of code they touch, in each block from the
// entry state the cross-block placement gives it. A long block is priced in
// stretches of bounded length. Rounds repeat until no move lowers the cost or
// the work budget is spent; a round that does not lower the cost of the whole
// function's placement is undone. The budget counts every dynamic program
// run: the pricing of moves and the whole-function replanning that judges
// each round (which still runs once the budget is spent, to keep or undo the
// round). Ranking the candidates is cheaper and bounded by the rounds.
//
//===----------------------------------------------------------------------===//

#include "RISCV.h"
#include "RISCVRegisterInfo.h"
#include "RISCVSubtarget.h"
#include "RISCVVortexAssignment.h"
#include "RISCVVortexWindowModel.h"
#include "llvm/ADT/DenseSet.h"
#include "llvm/ADT/SmallSet.h"
#include "llvm/ADT/Statistic.h"
#include "llvm/CodeGen/LiveIntervals.h"
#include "llvm/CodeGen/LiveRegMatrix.h"
#include "llvm/CodeGen/MachineFunctionPass.h"
#include "llvm/CodeGen/RegisterClassInfo.h"
#include "llvm/CodeGen/VirtRegMap.h"
#include "llvm/InitializePasses.h"
#include "llvm/Support/Debug.h"
#include <limits>

using namespace llvm;
using namespace llvm::RISCVVortexWindows;

#define DEBUG_TYPE "riscv-vortex-window-recolor"
#define PASS_NAME "RISC-V Vortex window-aware register recoloring"

STATISTIC(NumMoved, "Number of virtual registers moved to another window");

static cl::opt<bool> EnableRecolor(
    "riscv-vortex-rwin-recolor", cl::Hidden, cl::init(true),
    cl::desc("Change the register assignment before the rewrite to need "
             "fewer Vortex register-window writes"));
static cl::opt<bool> RecolorPhase(
    "riscv-vortex-rwin-recolor-phase", cl::Hidden, cl::init(true),
    cl::desc("After the recoloring's rounds, move each value to the register "
             "window that the instructions near its operands use in the "
             "operands' fields (-riscv-vortex-rwin-phase-reach), run the "
             "rounds again, and keep the result if the function then needs "
             "fewer window writes"));
static cl::opt<bool> RecolorTie(
    "riscv-vortex-rwin-recolor-tie", cl::Hidden, cl::init(true),
    cl::desc("With -riscv-vortex-rwin-recolor-phase, also count the windows "
             "of the values a value is computed from or computes"));
static cl::opt<unsigned> PhaseReach(
    "riscv-vortex-rwin-phase-reach", cl::Hidden, cl::init(4),
    cl::desc("Instructions before and after a use of a value whose fields "
             "the phase assignment of -riscv-vortex-rwin-recolor-phase "
             "counts"));
static cl::opt<unsigned> RecolorBudget(
    "riscv-vortex-rwin-recolor-budget", cl::Hidden, cl::init(100),
    cl::desc("Work the recoloring may spend per function, in millions of "
             "dynamic-programming steps (instructions times window states)"));
static cl::opt<unsigned> RecolorStretch(
    "riscv-vortex-rwin-recolor-stretch", cl::Hidden, cl::init(256),
    cl::desc("Most instructions of a block the recoloring prices as one "
             "stretch"));
static cl::opt<unsigned> RecolorCandidates(
    "riscv-vortex-rwin-recolor-candidates", cl::Hidden, cl::init(64),
    cl::desc("Moves the recoloring prices exactly in each round, the most "
             "promising first"));
static cl::opt<unsigned> RecolorGroup(
    "riscv-vortex-rwin-recolor-group", cl::Hidden, cl::init(8),
    cl::desc("Most values the recoloring moves together into the window "
             "that a stretch's instructions mostly use in one field (0 = "
             "no group moves)"));
static cl::opt<unsigned> RecolorRounds(
    "riscv-vortex-rwin-recolor-rounds", cl::Hidden, cl::init(8),
    cl::desc("Most rounds of moves the recoloring makes per function"));

namespace {

/// Least change in cost the recoloring counts as a gain.
constexpr double MinGain = 1e-6;

/// Most passes of the phase assignment over a function's values: a value's
/// votes depend on the windows of its neighbours, which a pass changes.
constexpr unsigned MaxPhaseSweeps = 4;

/// A change of the assignment: values with their new registers.
using MoveList = SmallVector<std::pair<Register, MCRegister>, 8>;

/// A candidate move, before it is checked against the current assignment.
struct Candidate {
  enum KindTy {
    Exchange, // the values on the Size registers from A and from B swap
    Value,    // Values[0] moves to window A
    Group,    // the values of Values move to window A
  } Kind = Exchange;
  SmallVector<Register, 8> Values;
  unsigned A = 0, B = 0; // first registers (Exchange) or window (A)
  unsigned Size = 1;     // registers of each exchanged block (Exchange)
  double Rank = 0;       // change in window transitions and copies
};

class RISCVVortexWindowRecolor : public MachineFunctionPass {
public:
  static char ID;
  RISCVVortexWindowRecolor() : MachineFunctionPass(ID) {}

  bool runOnMachineFunction(MachineFunction &MF) override;
  StringRef getPassName() const override { return PASS_NAME; }
  void getAnalysisUsage(AnalysisUsage &AU) const override {
    AU.addRequired<LiveIntervalsWrapperPass>();
    AU.addRequired<VirtRegMapWrapperLegacy>();
    AU.addRequired<LiveRegMatrixWrapperLegacy>();
    AU.setPreservesAll();
    MachineFunctionPass::getAnalysisUsage(AU);
  }

private:
  /// A stretch of a block, priced as one unit.
  struct Stretch {
    MachineBasicBlock *MBB = nullptr;
    unsigned Begin = 0, End = 0; // indices into Insts
    unsigned Entry = 0, Target = 0; // unknown (NS) inside a block
    double Cost = 0;                // window writes and copies
  };

  MachineFunction *MF = nullptr;
  const RISCVRegisterInfo *TRI = nullptr;
  MachineRegisterInfo *MRI = nullptr;
  LiveIntervals *LIS = nullptr;
  VirtRegMap *VRM = nullptr;
  RegisterClassInfo RCI;
  VortexAssignment Asg;
  std::unique_ptr<WindowModel> Model;
  unsigned NumBanks = 1;
  uint64_t Work = 0, Budget = 0;

  // The instructions that need windows, in block order (meta instructions
  // and a block's later terminators left out), their requirements under the
  // current assignment, and the stretch of each.
  std::vector<MachineInstr *> Insts;
  std::vector<Req> Reqs;
  std::vector<unsigned> StretchOf;
  std::vector<Stretch> Stretches;
  // The instructions (indices into Insts) that name each virtual register.
  DenseMap<Register, SmallVector<unsigned, 8>> RegInsts;
  // The register of each class with a given encoding, in allocation order.
  DenseMap<const TargetRegisterClass *, SmallVector<MCPhysReg, 0>> ClassRegs;
  // The GPR with each encoding.
  SmallVector<MCPhysReg, 0> EncReg;
  // The original register of every value moved so far.
  DenseMap<Register, MCRegister> Original;

  bool overBudget() const { return Work > Budget; }
  MCRegister regOf(const MachineOperand &MO, VortexAssignment::Moves M) const;
  unsigned encodingOf(MCRegister Reg) const {
    return TRI->getEncodingValue(Reg);
  }
  Req requirementOf(unsigned I, VortexAssignment::Moves M);
  unsigned copyCost(unsigned I, VortexAssignment::Moves M) const;
  unsigned usedWindows() const;
  void collect();
  MCRegister regFor(Register VirtReg, unsigned Enc);
  unsigned numRegs(MCRegister PhysReg) const;
  bool isMovable(Register VirtReg) const;
  bool canMoveTo(Register VirtReg, MCRegister PhysReg) const;
  MCRegister shifted(Register VirtReg, int Delta);

  unsigned mismatches(unsigned I, unsigned J,
                      const DenseMap<unsigned, Req> &New) const;
  double cost(const Stretch &S, const DenseMap<unsigned, Req> &New,
              VortexAssignment::Moves M);
  double refresh();

  bool exchange(unsigned A, unsigned B, unsigned Size, MoveList &Out);
  void addBlockCandidates(std::vector<Candidate> &Out);
  bool moveToWindow(Register VirtReg, unsigned Win, MoveList &Out);
  bool moveGroup(ArrayRef<Register> Group, unsigned Win, MoveList &Out);
  void addGroupCandidates(std::vector<Candidate> &Out);
  bool materialize(const Candidate &C, MoveList &Out);
  bool touched(const MoveList &M, DenseMap<unsigned, Req> &New,
               SmallVectorImpl<unsigned> &Touched);
  bool rank(Candidate &C);
  /// A move with the new requirements of the instructions it touches, the
  /// dynamic program's new cost of their stretches, and the change in the
  /// function's cost.
  struct PricedMove {
    MoveList M;
    DenseMap<unsigned, Req> New;
    SmallVector<std::pair<double, unsigned>, 8> NewCost; // cost, stretch
    double Delta = 0;
  };
  void apply(const MoveList &M, const DenseMap<unsigned, Req> &New,
             MoveList &Undo);
  bool price(PricedMove &P);
  void commit(const PricedMove &P, MoveList &Undo);
  bool tryMove(const Candidate &C, MoveList &Undo);
  int fieldOf(const MachineInstr &MI, unsigned OpIdx);
  SmallVector<unsigned, 8> phaseVotes(Register VirtReg);
  bool sweepPhases(MoveList &Undo);
  double assignPhases(double Best, MoveList &Undo);
  double runRounds(double Best, MoveList *Log);
  void addCandidates(std::vector<Candidate> &Out);
  void undo(const MoveList &Undo);
};

} // end anonymous namespace

char RISCVVortexWindowRecolor::ID = 0;

INITIALIZE_PASS_BEGIN(RISCVVortexWindowRecolor, DEBUG_TYPE, PASS_NAME, false,
                      false)
INITIALIZE_PASS_DEPENDENCY(LiveIntervalsWrapperPass)
INITIALIZE_PASS_DEPENDENCY(VirtRegMapWrapperLegacy)
INITIALIZE_PASS_DEPENDENCY(LiveRegMatrixWrapperLegacy)
INITIALIZE_PASS_END(RISCVVortexWindowRecolor, DEBUG_TYPE, PASS_NAME, false,
                    false)

FunctionPass *llvm::createRISCVVortexWindowRecolorPass() {
  return new RISCVVortexWindowRecolor();
}

// A virtual register takes the register of the move that names it, else its
// assignment; a subregister index then selects the part.
MCRegister RISCVVortexWindowRecolor::regOf(const MachineOperand &MO,
                                           VortexAssignment::Moves M) const {
  Register Reg = MO.getReg();
  MCRegister Phys = Reg.isVirtual() ? Asg.physOf(Reg, M) : Reg.asMCReg();
  if (Phys && MO.getSubReg())
    Phys = TRI->getSubReg(Phys, MO.getSubReg());
  return Phys;
}

// A block's first terminator also carries the requirements of the later
// ones, as in the placement.
Req RISCVVortexWindowRecolor::requirementOf(unsigned I,
                                            VortexAssignment::Moves M) {
  const MachineInstr &MI = *Insts[I];
  auto RegOf = [&](const MachineOperand &MO) { return regOf(MO, M); };
  Req R = Model->requirement(MI, RegOf, ReqMode::Estimate);
  if (MI.isTerminator())
    for (const MachineInstr &Later :
         make_range(std::next(MachineBasicBlock::const_iterator(MI)),
                    MI.getParent()->end()))
      Model->foldTerminator(R,
                            Model->requirement(Later, RegOf, ReqMode::Estimate),
                            ReqMode::Estimate);
  Model->addCommutation(MI, R);
  return R;
}

// A copy between two registers is an instruction (one per register of a
// group, see WindowModel::copyMoves); between one register and itself the
// rewrite deletes it.
unsigned RISCVVortexWindowRecolor::copyCost(unsigned I,
                                            VortexAssignment::Moves M) const {
  const MachineInstr &MI = *Insts[I];
  if (!MI.isCopy())
    return 0;
  return Model->copyMoves(MI,
                          [&](const MachineOperand &MO) { return regOf(MO, M); });
}

// The highest window any operand's register is in, plus one: a move never
// takes a value above it, so the dynamic program needs no other window. A
// block's later terminators count too: Insts leaves them out, but their
// requirements fold into the first one's. Meta instructions (debug values
// among them) do not, so that debug information never changes the code.
unsigned RISCVVortexWindowRecolor::usedWindows() const {
  unsigned Max = 0;
  for (const MachineBasicBlock &MBB : *MF)
    for (const MachineInstr &MI : MBB) {
      if (MI.isMetaInstruction())
        continue;
      for (const MachineOperand &MO : MI.operands())
        if (MO.isReg() && MO.getReg())
          if (MCRegister Reg = regOf(MO, {}))
            Max = std::max(Max, encodingOf(Reg) / 32);
    }
  return Max + 1;
}

// Gathers the instructions, the stretches and the users of each virtual
// register.
void RISCVVortexWindowRecolor::collect() {
  const unsigned Len = std::max(1u, unsigned(RecolorStretch));
  for (MachineBasicBlock &MBB : *MF) {
    unsigned Begin = Insts.size();
    int FirstTerm = -1;
    for (MachineInstr &MI : MBB) {
      if (MI.isMetaInstruction())
        continue;
      unsigned Idx = Insts.size();
      if (MI.isTerminator()) {
        if (FirstTerm >= 0)
          Idx = FirstTerm; // its operands count for the first terminator
        else
          FirstTerm = Idx;
      }
      if (Idx == Insts.size())
        Insts.push_back(&MI);
      for (const MachineOperand &MO : MI.operands())
        if (MO.isReg() && MO.getReg().isVirtual()) {
          auto &V = RegInsts[MO.getReg()];
          if (V.empty() || V.back() != Idx)
            V.push_back(Idx);
        }
    }
    for (unsigned B = Begin, E = Insts.size(); B < E; B += Len) {
      Stretch S;
      S.MBB = &MBB;
      S.Begin = B;
      S.End = std::min<unsigned>(E, B + Len);
      Stretches.push_back(S);
    }
  }
  StretchOf.resize(Insts.size());
  for (unsigned K = 0; K < Stretches.size(); ++K)
    for (unsigned I = Stretches[K].Begin; I < Stretches[K].End; ++I)
      StretchOf[I] = K;
}

// The register of VirtReg's class with encoding Enc, if its allocation order
// has one.
MCRegister RISCVVortexWindowRecolor::regFor(Register VirtReg, unsigned Enc) {
  const TargetRegisterClass *RC = MRI->getRegClass(VirtReg);
  auto [It, New] = ClassRegs.try_emplace(RC);
  if (New) {
    It->second.assign(EncReg.size(), 0);
    for (MCPhysReg Reg : RCI.getOrder(RC))
      if (encodingOf(Reg) < EncReg.size() && !It->second[encodingOf(Reg)])
        It->second[encodingOf(Reg)] = Reg;
  }
  return Enc < It->second.size() ? MCRegister(It->second[Enc]) : MCRegister();
}

// The registers PhysReg covers: one for a register, the size of a group.
unsigned RISCVVortexWindowRecolor::numRegs(MCRegister PhysReg) const {
  auto Units = TRI->regunits(PhysReg);
  return std::distance(Units.begin(), Units.end());
}

// A value on one register unit can move alone, and so can a register group
// within one window, as a whole.
bool RISCVVortexWindowRecolor::isMovable(Register VirtReg) const {
  MCRegister Phys = Asg.physOf(VirtReg);
  if (!Phys || !LIS->hasInterval(VirtReg))
    return false;
  return numRegs(Phys) == 1 ||
         (Model && Model->windowOf(Phys).has_value());
}

// The register of VirtReg's class Delta encodings away from its own, keeping
// its alignment (a class holds only aligned groups); none if VirtReg cannot
// move or the class has no such register.
MCRegister RISCVVortexWindowRecolor::shifted(Register VirtReg, int Delta) {
  if (!isMovable(VirtReg))
    return MCRegister();
  int Enc = int(encodingOf(Asg.physOf(VirtReg))) + Delta;
  return Enc < 0 ? MCRegister() : regFor(VirtReg, unsigned(Enc));
}

// Register masks, fixed registers and the callee-saved registers nothing uses
// yet (any of a group's) keep a value out of a register; other values are
// checked by the caller.
bool RISCVVortexWindowRecolor::canMoveTo(Register VirtReg,
                                         MCRegister PhysReg) const {
  if (!PhysReg || Asg.isUnusedCSR(PhysReg))
    return false;
  for (MCPhysReg Sub : TRI->subregs(PhysReg))
    if (Asg.isUnusedCSR(Sub))
      return false;
  return !Asg.fixedInterference(LIS->getInterval(VirtReg), PhysReg);
}

// Fields that instructions I and J both need, in different windows.
unsigned
RISCVVortexWindowRecolor::mismatches(unsigned I, unsigned J,
                                     const DenseMap<unsigned, Req> &New) const {
  auto ReqOf = [&](unsigned K) -> const Req & {
    auto It = New.find(K);
    return It == New.end() ? Reqs[K] : It->second;
  };
  const Req &A = ReqOf(I), &B = ReqOf(J);
  unsigned N = 0;
  for (unsigned F = 0; F < NumFields; ++F)
    N += A.W[F] != AnyWin && B.W[F] != AnyWin && A.W[F] != B.W[F];
  return N;
}

// The window writes the placement's dynamic program puts in the stretch, one
// more if it cannot end in the state its successor wants, and its copies;
// infinite if the assignment is not usable.
double RISCVVortexWindowRecolor::cost(const Stretch &S,
                                      const DenseMap<unsigned, Req> &New,
                                      VortexAssignment::Moves M) {
  BlockReqs V;
  V.reserve(S.End - S.Begin);
  unsigned Copies = 0;
  for (unsigned I = S.Begin; I < S.End; ++I) {
    auto It = New.find(I);
    const Req &R = It == New.end() ? Reqs[I] : It->second;
    if (R.Illegal)
      return std::numeric_limits<double>::infinity();
    V.push_back({Insts[I], R});
    Copies += copyCost(I, M);
  }
  Work += Model->planSteps(V.size());
  Plan P = Model->planBlock(V, S.Entry, S.Target);
  bool Mismatch = S.Target != Model->numStates() && P.Exit != S.Target;
  return P.numOps() + Mismatch + Copies;
}

// Plans the whole function under the current assignment, takes each block's
// entry and preferred exit for its stretches, reprices every stretch, and
// returns the function's cost: its window writes and copies.
double RISCVVortexWindowRecolor::refresh() {
  DenseMap<const MachineBasicBlock *, BlockReqs> BlockReq;
  auto RegOf = [&](const MachineOperand &MO) { return regOf(MO, {}); };
  for (MachineBasicBlock &MBB : *MF)
    BlockReq[&MBB] = Model->blockRequirements(MBB, RegOf, ReqMode::Estimate);
  FunctionPlan FP = Model->planFunction(*MF, BlockReq);
  Work += FP.Steps;
  const unsigned NS = Model->numStates();
  double Total = 0;
  for (MachineBasicBlock &MBB : *MF) {
    auto It = FP.Plans.find(&MBB);
    if (It != FP.Plans.end())
      Total += It->second.numOps();
  }
  for (unsigned I = 0; I < Insts.size(); ++I)
    Total += copyCost(I, {});

  DenseMap<unsigned, Req> None;
  for (unsigned K = 0; K < Stretches.size(); ++K) {
    Stretch &S = Stretches[K];
    bool First = K == 0 || Stretches[K - 1].MBB != S.MBB;
    bool Last = K + 1 == Stretches.size() || Stretches[K + 1].MBB != S.MBB;
    S.Entry = First ? FP.Entry.lookup(S.MBB) : NS;
    S.Target = Last ? Model->target(FP, *S.MBB) : NS;
    S.Cost = cost(S, None, {});
  }
  return Total;
}

// The values on the Size registers from A and those from B swap blocks, each
// keeping its place in the block: every value must lie whole in its block,
// so that no other value's interference changes (with Size 1: every value on
// A takes B and every value on B takes A).
bool RISCVVortexWindowRecolor::exchange(unsigned A, unsigned B, unsigned Size,
                                        MoveList &Out) {
  for (auto [From, To] : {std::pair(A, B), std::pair(B, A)})
    for (unsigned K = 0; K < Size; ++K)
      for (Register VirtReg : Asg.valuesOn(EncReg[From + K])) {
        if (any_of(Out, [&](const auto &M) { return M.first == VirtReg; }))
          continue;
        MCRegister Cur = Asg.physOf(VirtReg);
        unsigned Enc = encodingOf(Cur);
        if (Enc < From || Enc + numRegs(Cur) > From + Size)
          return false;
        MCRegister Phys = shifted(VirtReg, int(To) - int(From));
        if (!canMoveTo(VirtReg, Phys))
          return false;
        Out.push_back({VirtReg, Phys});
      }
  return !Out.empty();
}

// VirtReg goes to a register of window Win in its own bank (a group: a group
// of its class whose first register is): one that is free over its live
// range, or else one whose single value there can take VirtReg's place in
// exchange.
bool RISCVVortexWindowRecolor::moveToWindow(Register VirtReg, unsigned Win,
                                            MoveList &Out) {
  if (!isMovable(VirtReg))
    return false;
  MCRegister Cur = Asg.physOf(VirtReg);
  unsigned CurEnc = encodingOf(Cur);
  const LiveInterval &LI = LIS->getInterval(VirtReg);
  for (unsigned Enc = Win * 32; Enc < (Win + 1) * 32; ++Enc) {
    if (Enc % NumBanks != CurEnc % NumBanks)
      continue;
    MCRegister Phys = regFor(VirtReg, Enc);
    if (!canMoveTo(VirtReg, Phys))
      continue;
    // A free register is taken at once; the first exchange found is kept
    // while a free one is looked for.
    // the displaced value moves by the same distance the other way, so a
    // group keeps its alignment and a register takes VirtReg's
    std::optional<VortexAssignment::Exchange> X =
        Asg.exchangeFor(LI, Phys, [&](Register Other) -> MCRegister {
          if (!Out.empty())
            return MCRegister();
          MCRegister Back = shifted(Other, int(CurEnc) - int(Enc));
          return canMoveTo(Other, Back) ? Back : MCRegister();
        });
    if (!X)
      continue;
    if (!X->Other) {
      Out.assign({{VirtReg, Phys}});
      return true;
    }
    Out.assign({{VirtReg, Phys}, {X->Other, X->Back}});
  }
  return !Out.empty();
}

// Each value of Group goes to window Win as moveToWindow would take it there
// after the moves before it; the values that cannot move stay. Out holds each
// moved value once, with its final register.
bool RISCVVortexWindowRecolor::moveGroup(ArrayRef<Register> Group, unsigned Win,
                                         MoveList &Out) {
  MoveList Undo;
  for (Register VirtReg : Group) {
    MoveList One;
    if (!moveToWindow(VirtReg, Win, One))
      continue;
    for (auto &[Reg, Phys] : One) {
      Undo.push_back({Reg, Asg.physOf(Reg)});
      Asg.reassign(Reg, Phys);
    }
  }
  for (auto &[Reg, Phys] : Undo)
    if (!any_of(Out, [&](const auto &M) { return M.first == Reg; }))
      Out.push_back({Reg, Asg.physOf(Reg)});
  for (auto &[Reg, Phys] : reverse(Undo))
    Asg.reassign(Reg, Phys);
  return !Out.empty();
}

// The moves of a candidate under the current assignment, if still legal.
bool RISCVVortexWindowRecolor::materialize(const Candidate &C, MoveList &Out) {
  Out.clear();
  switch (C.Kind) {
  case Candidate::Exchange:
    return exchange(C.A, C.B, C.Size, Out);
  case Candidate::Value:
    return moveToWindow(C.Values[0], C.A, Out);
  case Candidate::Group:
    return moveGroup(C.Values, C.A, Out);
  }
  llvm_unreachable("unknown candidate kind");
}

// The new requirements of the instructions the moves touch, and the stretches
// they are in; false if an instruction cannot take its new registers.
bool RISCVVortexWindowRecolor::touched(const MoveList &M,
                                       DenseMap<unsigned, Req> &New,
                                       SmallVectorImpl<unsigned> &Touched) {
  for (const auto &Move : M)
    for (unsigned I : RegInsts.lookup(Move.first)) {
      if (New.count(I))
        continue;
      Req R = requirementOf(I, M);
      if (R.Illegal)
        return false;
      New[I] = R;
      if (!is_contained(Touched, StretchOf[I]))
        Touched.push_back(StretchOf[I]);
    }
  return true;
}

// Ranks a candidate by the change in copies and in the fields whose
// windows differ between neighbouring instructions of a stretch: a cheap
// stand-in for the dynamic program.
bool RISCVVortexWindowRecolor::rank(Candidate &C) {
  MoveList M;
  DenseMap<unsigned, Req> New;
  SmallVector<unsigned, 8> Touched;
  if (!materialize(C, M) || !touched(M, New, Touched))
    return false;
  const DenseMap<unsigned, Req> None;
  SmallDenseSet<unsigned, 16> Pairs; // I stands for the pair (I - 1, I)
  C.Rank = 0;
  for (auto &[I, R] : New) {
    C.Rank += double(copyCost(I, M)) - copyCost(I, {});
    for (unsigned J : {I, I + 1})
      if (J > 0 && J < Insts.size() && StretchOf[J - 1] == StretchOf[J] &&
          Pairs.insert(J).second)
        C.Rank +=
            double(mismatches(J - 1, J, New)) - mismatches(J - 1, J, None);
  }
  return true;
}

// Gives the values of M their new registers and the touched instructions
// their new requirements; Undo learns the old registers.
void RISCVVortexWindowRecolor::apply(const MoveList &M,
                                     const DenseMap<unsigned, Req> &New,
                                     MoveList &Undo) {
  for (auto &[VirtReg, Phys] : M) {
    Undo.push_back({VirtReg, Asg.physOf(VirtReg)});
    Original.try_emplace(VirtReg, Asg.physOf(VirtReg));
    Asg.reassign(VirtReg, Phys);
  }
  for (auto &[I, R] : New)
    Reqs[I] = R;
}

// The new requirements of the instructions P.M touches and the dynamic
// program's cost of their stretches, and the change in the function's cost.
// False if an instruction cannot take its new registers.
bool RISCVVortexWindowRecolor::price(PricedMove &P) {
  SmallVector<unsigned, 8> Touched;
  if (!touched(P.M, P.New, Touched))
    return false;
  P.Delta = 0;
  for (unsigned K : Touched) {
    const Stretch &S = Stretches[K];
    double Cost = cost(S, P.New, P.M);
    P.Delta += Cost - S.Cost;
    P.NewCost.push_back({Cost, K});
  }
  return true;
}

// Makes a priced move: the new assignment, requirements and stretch costs;
// the moves made are added to Undo.
void RISCVVortexWindowRecolor::commit(const PricedMove &P, MoveList &Undo) {
  LLVM_DEBUG({
    dbgs() << "Recolor gain " << -P.Delta << ":";
    for (auto &[VirtReg, Phys] : P.M)
      dbgs() << ' ' << printReg(VirtReg, TRI) << ' '
             << printReg(Asg.physOf(VirtReg), TRI) << "->"
             << printReg(Phys, TRI);
    dbgs() << '\n';
  });
  apply(P.M, P.New, Undo);
  for (auto &[Cost, K] : P.NewCost)
    Stretches[K].Cost = Cost;
}

// Prices a candidate with the dynamic program and makes its moves if they
// lower the cost; the moves made are added to Undo.
bool RISCVVortexWindowRecolor::tryMove(const Candidate &C, MoveList &Undo) {
  PricedMove P;
  if (!materialize(C, P.M) || !price(P) || !(P.Delta < -MinGain))
    return false;
  LLVM_DEBUG({
    static const char *const Kinds[] = {"exchange", "value", "group"};
    dbgs() << "Recolor " << Kinds[C.Kind];
    if (C.Kind == Candidate::Exchange)
      dbgs() << " of " << C.Size << " from " << C.A << " and " << C.B;
    else
      dbgs() << " to window " << C.A;
    dbgs() << '\n';
  });
  commit(P, Undo);
  return true;
}

// Every exchange of two registers in one bank and different windows, and
// every move of a value to another window, that lowers the window changes.
void RISCVVortexWindowRecolor::addCandidates(std::vector<Candidate> &Out) {
  const unsigned NumRegs = Model->numWindows() * 32;
  for (unsigned A = 0; A < NumRegs; ++A) {
    if (!EncReg[A])
      continue;
    bool AUsed = Asg.isUsed(EncReg[A]);
    for (unsigned B = (A / 32 + 1) * 32; B < NumRegs; ++B) {
      if (B % NumBanks != A % NumBanks || !EncReg[B] ||
          (!AUsed && !Asg.isUsed(EncReg[B])))
        continue;
      Candidate C;
      C.A = A;
      C.B = B;
      if (rank(C) && C.Rank < 0)
        Out.push_back(C);
    }
  }
  addBlockCandidates(Out);
  for (auto &[VirtReg, Users] : RegInsts) {
    if (!isMovable(VirtReg))
      continue;
    unsigned CurWin = encodingOf(Asg.physOf(VirtReg)) / 32;
    for (unsigned Win = 0; Win < Model->numWindows(); ++Win) {
      if (Win == CurWin)
        continue;
      Candidate C;
      C.Kind = Candidate::Value;
      C.Values.push_back(VirtReg);
      C.A = Win;
      if (rank(C) && C.Rank < 0)
        Out.push_back(C);
    }
  }
}

// Every exchange of the block a movable group fills with a block of its size in another window, starting in the group's
// bank, that lowers the window changes: the exchange of two registers cannot
// move a group. A block that holds values not whole in it, or whose group the
// class does not have at the other place, does not materialize.
void RISCVVortexWindowRecolor::addBlockCandidates(std::vector<Candidate> &Out) {
  SmallSet<std::tuple<unsigned, unsigned, unsigned>, 32> Seen;
  for (auto &[VirtReg, Users] : RegInsts) {
    MCRegister Phys = Asg.physOf(VirtReg);
    if (!Phys || !isMovable(VirtReg) || numRegs(Phys) < 2)
      continue;
    const unsigned Size = numRegs(Phys), First = encodingOf(Phys);
    for (unsigned Win = 0; Win < Model->numWindows(); ++Win) {
      if (Win == First / 32)
        continue;
      for (unsigned B = Win * 32 + First % NumBanks; B + Size <= (Win + 1) * 32;
           B += NumBanks) {
        Candidate C;
        C.A = std::min(First, B);
        C.B = std::max(First, B);
        C.Size = Size;
        if (Seen.insert({C.A, C.B, Size}).second && rank(C) && C.Rank < 0)
          Out.push_back(C);
      }
    }
  }
}

// For each stretch and field, the values the field names outside the window
// it names most often there, to move together into that window: a phase over
// an array that straddles two windows needs every element moved before the
// placement saves a write, which no single move shows.
void RISCVVortexWindowRecolor::addGroupCandidates(std::vector<Candidate> &Out) {
  if (!RecolorGroup)
    return;
  for (const Stretch &S : Stretches) {
    for (unsigned F = 0; F < NumFields; ++F) {
      SmallVector<unsigned, 8> Count(Model->numWindows(), 0);
      for (unsigned I = S.Begin; I < S.End; ++I)
        if (Reqs[I].W[F] != AnyWin && !Reqs[I].Fixed)
          ++Count[Reqs[I].W[F]];
      unsigned Win =
          std::max_element(Count.begin(), Count.end()) - Count.begin();
      if (Count[Win] == 0)
        continue;
      Candidate C;
      C.Kind = Candidate::Group;
      C.A = Win;
      for (unsigned I = S.Begin; I < S.End && C.Values.size() < RecolorGroup;
           ++I) {
        // a pseudo's operands have no encoded fields yet
        if (Reqs[I].W[F] == AnyWin || Reqs[I].Fixed ||
            unsigned(Reqs[I].W[F]) == Win || Insts[I]->getDesc().isPseudo())
          continue;
        ArrayRef<int8_t> Fields = Model->operandFields(*Insts[I]);
        for (unsigned K = 0, E = Insts[I]->getNumOperands(); K < E; ++K) {
          const MachineOperand &MO = Insts[I]->getOperand(K);
          if (K < Fields.size() && Fields[K] == int8_t(F) && MO.isReg() &&
              MO.getReg().isVirtual() && !is_contained(C.Values, MO.getReg()))
            C.Values.push_back(MO.getReg());
        }
      }
      if (C.Values.size() > 1 && rank(C) && C.Rank < 0)
        Out.push_back(std::move(C));
    }
  }
}

// The field (0..3 for rd, rs1, rs2, rs3) of operand OpIdx of MI in the window
// model (WindowModel::operandFields), or -1 where it has none: an implicit or
// non-register operand, an operand of a pseudo (the model only estimates
// those), or one of an encoding that keeps its operands in window zero.
int RISCVVortexWindowRecolor::fieldOf(const MachineInstr &MI, unsigned OpIdx) {
  const MachineOperand &MO = MI.getOperand(OpIdx);
  if (!MO.isReg() || MO.isImplicit() || MI.getDesc().isPseudo())
    return -1;
  return std::max<int>(Model->operandFields(MI)[OpIdx], -1);
}

// The phase votes of VirtReg under the current assignment: for each window,
// how many times the instructions within -riscv-vortex-rwin-phase-reach of
// each of its operands use that window in the operand's field (a block that
// loops on itself counts RISCVRegisterInfo::vortexBlockWeight times); with
// -riscv-vortex-rwin-recolor-tie also the windows of the values its
// instructions compute it from (where it is defined) or compute from it
// (where it is used). Calls and inline asm run in window zero whatever their
// operands, so they do not vote.
SmallVector<unsigned, 8>
RISCVVortexWindowRecolor::phaseVotes(Register VirtReg) {
  SmallVector<unsigned, 8> Votes(Model->numWindows(), 0);
  auto Add = [&](const MachineOperand &MO, unsigned W) {
    if (!MO.isReg() || MO.isImplicit() || !MO.getReg() ||
        MO.getReg() == VirtReg)
      return;
    Register Reg = MO.getReg();
    if (Reg.isVirtual())
      Reg =
          (VRM && VRM->hasPhys(Reg)) ? Register(VRM->getPhys(Reg)) : Register();
    if (!Reg || MRI->isConstantPhysReg(Reg))
      return;
    unsigned Win = encodingOf(Reg) / 32;
    if (Win < Votes.size())
      Votes[Win] += W;
  };
  for (const MachineOperand &MO : MRI->reg_nodbg_operands(VirtReg)) {
    const MachineInstr &MI = *MO.getParent();
    if (MO.isImplicit() || MI.isCall() || MI.isInlineAsm())
      continue;
    const MachineBasicBlock &MBB = *MI.getParent();
    unsigned W = RISCVRegisterInfo::vortexBlockWeight(MBB);
    if (RecolorTie)
      for (const MachineOperand &Other : MI.operands())
        if (Other.isReg() && Other.isDef() != MO.isDef())
          Add(Other, W);
    int F = fieldOf(MI, MO.getOperandNo());
    if (F < 0)
      continue;
    // the instructions within reach on either side, debug ones left out
    auto Visit = [&](const MachineInstr &Near) {
      if (Near.isCall() || Near.isInlineAsm())
        return;
      for (unsigned I = 0, E = Near.getNumOperands(); I < E; ++I)
        if (fieldOf(Near, I) == F)
          Add(Near.getOperand(I), W);
    };
    unsigned N = 0;
    for (auto It = MachineBasicBlock::const_iterator(MI);
         It != MBB.begin() && N < PhaseReach;) {
      --It;
      if (!It->isDebugInstr()) {
        Visit(*It);
        ++N;
      }
    }
    N = 0;
    for (auto It = std::next(MachineBasicBlock::const_iterator(MI));
         It != MBB.end() && N < PhaseReach; ++It)
      if (!It->isDebugInstr()) {
        Visit(*It);
        ++N;
      }
  }
  return Votes;
}

// One pass over the values in the order of their first instruction: each
// goes to the window the instructions near its operands use most in the
// operands' fields (phaseVotes under the current assignment; with
// -riscv-vortex-rwin-recolor-tie also the windows of the values it is
// computed from or computes), if a register there can take it.
// The allocator is blind to windows and scatters a phase's values over
// several of them; no single move out of such a mix saves a write until most
// of the phase has moved, so the pass does not price its moves: the caller
// judges them together. Returns whether a value moved.
bool RISCVVortexWindowRecolor::sweepPhases(MoveList &Undo) {
  SmallVector<std::pair<unsigned, Register>, 0> Order;
  for (auto &[VirtReg, Users] : RegInsts)
    if (isMovable(VirtReg))
      Order.push_back({Users.front(), VirtReg});
  llvm::sort(Order);
  bool Moved = false;
  for (auto &[First, VirtReg] : Order) {
    SmallVector<unsigned, 8> W = phaseVotes(VirtReg);
    unsigned Cur = encodingOf(Asg.physOf(VirtReg)) / 32;
    if (Cur >= W.size())
      continue;
    unsigned Best = Cur;
    for (unsigned Win = 0; Win < W.size(); ++Win)
      if (W[Win] > W[Best])
        Best = Win;
    if (Best == Cur)
      continue;
    Candidate C;
    C.Kind = Candidate::Value;
    C.Values.push_back(VirtReg);
    C.A = Best;
    MoveList M;
    DenseMap<unsigned, Req> New;
    SmallVector<unsigned, 8> Touched;
    if (!materialize(C, M) || !touched(M, New, Touched))
      continue;
    apply(M, New, Undo);
    Moved = true;
  }
  return Moved;
}

// Sweeps the phases until no value moves, then prices the result once.
// Returns the function's cost after it.
double RISCVVortexWindowRecolor::assignPhases(double Best, MoveList &Undo) {
  for (unsigned Sweep = 0; Sweep < MaxPhaseSweeps; ++Sweep)
    if (!sweepPhases(Undo))
      break;
  double Cost = Undo.empty() ? Best : refresh();
  LLVM_DEBUG(dbgs() << "Recolor phases of " << MF->getName() << ": " << Best
                    << " -> " << Cost << '\n');
  return Cost;
}

// The recoloring's rounds of priced moves, from a function cost of Best. A
// round that does not lower the cost is undone and ends them. Log, if given,
// learns the old registers of every move kept. Returns the cost after them.
double RISCVVortexWindowRecolor::runRounds(double Best, MoveList *Log) {
  for (unsigned Round = 0; Round < RecolorRounds && !overBudget(); ++Round) {
    std::vector<Candidate> Cands;
    addCandidates(Cands);
    addGroupCandidates(Cands);
    llvm::stable_sort(Cands, [](const Candidate &X, const Candidate &Y) {
      return X.Rank < Y.Rank;
    });
    if (Cands.size() > RecolorCandidates)
      Cands.resize(RecolorCandidates);
    MoveList Undo;
    for (const Candidate &C : Cands) {
      if (overBudget())
        break;
      tryMove(C, Undo);
    }
    if (Undo.empty())
      break;
    double Cost = refresh();
    LLVM_DEBUG(dbgs() << "Recolor round " << Round << " of " << MF->getName()
                      << ": " << Best << " -> " << Cost << '\n');
    if (!(Cost < Best)) {
      undo(Undo);
      refresh();
      break;
    }
    Best = Cost;
    if (Log)
      Log->append(Undo.begin(), Undo.end());
  }
  return Best;
}

void RISCVVortexWindowRecolor::undo(const MoveList &Undo) {
  for (auto &[VirtReg, Phys] : reverse(Undo))
    Asg.reassign(VirtReg, Phys);
  for (unsigned I = 0; I < Insts.size(); ++I)
    Reqs[I] = requirementOf(I, {});
}

bool RISCVVortexWindowRecolor::runOnMachineFunction(MachineFunction &Fn) {
  const auto &ST = Fn.getSubtarget<RISCVSubtarget>();
  if (!EnableRecolor || skipFunction(Fn.getFunction()) ||
      RISCV::getVortexMaxRegs(ST) <= 32)
    return false;

  MF = &Fn;
  TRI = ST.getRegisterInfo();
  MRI = &Fn.getRegInfo();
  LIS = &getAnalysis<LiveIntervalsWrapperPass>().getLIS();
  VRM = &getAnalysis<VirtRegMapWrapperLegacy>().getVRM();
  LiveRegMatrix &LRM = getAnalysis<LiveRegMatrixWrapperLegacy>().getLRM();
  RCI.runOnMachineFunction(Fn);
  Asg.init(Fn, *VRM, *LIS, LRM, RCI);
  NumBanks = std::max(1u, RISCVRegisterInfo::getVortexGPRBanks());
  Work = 0;
  Budget = uint64_t(RecolorBudget) * 1000000;
  Insts.clear();
  Stretches.clear();
  RegInsts.clear();
  ClassRegs.clear();
  Original.clear();
  // Whole windows; the registers of a partly used last window from the count
  // up stay 0 (none).
  unsigned MaxRegs = RISCV::getVortexMaxRegs(ST);
  EncReg.assign(alignTo(MaxRegs, 32), 0);
  for (MCPhysReg Reg : RISCV::GPRRegClass)
    if (encodingOf(Reg) < MaxRegs)
      EncReg[encodingOf(Reg)] = Reg;

  collect();
  unsigned NB = usedWindows();
  if (NB < 2)
    return false;
  Model = std::make_unique<WindowModel>(Fn, NB);
  Reqs.resize(Insts.size());
  for (unsigned I = 0; I < Insts.size(); ++I)
    Reqs[I] = requirementOf(I, {});
  // The allocator's assignment is usable, so its estimate must be too.
  assert(none_of(Reqs, [](const Req &R) { return R.Illegal; }) &&
         "the window model rejects the allocator's assignment");

  const double Start = refresh();
  double Best = runRounds(Start, /*Log=*/nullptr);
  if (RecolorPhase) {
    // The phases move many values at once, past costs that no single move of
    // a round gets over; the rounds after them repair what the votes got
    // wrong. The whole is kept only if it beats the rounds alone.
    MoveList Undo;
    double Cost = runRounds(assignPhases(Best, Undo), &Undo);
    if (Cost < Best - MinGain) {
      Best = Cost;
    } else {
      undo(Undo);
      refresh();
    }
  }

  unsigned Moved = 0;
  for (auto &[VirtReg, Phys] : Original)
    Moved += Asg.physOf(VirtReg) != Phys;
  NumMoved += Moved;
  LLVM_DEBUG(dbgs() << "Recolor " << Fn.getName() << ": cost " << Start
                    << " -> " << Best << ", " << Moved << " values moved, "
                    << Work / 1000000 << "M steps\n");
  Model.reset();
  return Moved != 0;
}
