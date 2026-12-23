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
#include "llvm/ADT/DenseMap.h"
#include "llvm/ADT/PostOrderIterator.h"
#include "llvm/ADT/Statistic.h"
#include "llvm/CodeGen/MachineFunctionPass.h"
#include "llvm/CodeGen/MachineInstrBuilder.h"
#include "llvm/CodeGen/ScheduleDAGInstrs.h"
#include "llvm/Support/CommandLine.h"
#include "llvm/MC/MCCodeEmitter.h"
#include "llvm/MC/MCContext.h"
#include "llvm/MC/MCFixup.h"
#include "llvm/MC/MCInst.h"
#include "llvm/MC/TargetRegistry.h"
#include "llvm/Support/ErrorHandling.h"
#include "llvm/Target/TargetMachine.h"

using namespace llvm;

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
static cl::opt<bool> UsePrefix(
    "riscv-vortex-rwin-prefix", cl::Hidden, cl::init(true),
    cl::desc("Give an instruction its windows with a one-shot vx_rpfx where "
             "that is cheaper than switching the warp's windows"));
static cl::opt<bool> FetchParity(
    "riscv-vortex-rwin-parity", cl::Hidden, cl::init(true),
    cl::desc("Align functions to 8 bytes and place window writes where they "
             "fuse with the next instruction (the first word of a fetch pair)"));
static cl::opt<unsigned> AloneCost(
    "riscv-vortex-rwin-alone-cost", cl::Hidden, cl::init(4),
    cl::desc("Cost of a window write that does not fuse with the next "
             "instruction, against 1 for one that does"));
static cl::opt<bool> Commute(
    "riscv-vortex-rwin-commute", cl::Hidden, cl::init(true),
    cl::desc("Commute an instruction's operands where that lets it run in the "
             "current register windows"));
static cl::opt<unsigned> ReorderReach(
    "riscv-vortex-rwin-reorder-reach", cl::Hidden, cl::init(8),
    cl::desc("How far ahead of the earliest unscheduled instruction the "
             "reorder may pick one (0 = anywhere in the region)"));

namespace {

constexpr unsigned NumFields = 4; // rd, rs1, rs2, rs3
constexpr int8_t AnyWin = -1;
constexpr uint32_t Inf = UINT32_MAX / 2;

struct Req {
  int8_t W[NumFields] = {AnyWin, AnyWin, AnyWin, AnyWin};
  // the warp's windows themselves must be W (calls, divergence, ...), so a
  // one-shot prefix does not serve it
  bool Fixed = false;
  // a commutable instruction also fits with the windows of fields SwapA and
  // SwapB exchanged, once its operands OpA and OpB are commuted
  int8_t SwapA = -1, SwapB = -1;
  uint8_t OpA = 0, OpB = 0;
  bool any() const {
    for (auto W : this->W)
      if (W != AnyWin)
        return false;
    return true;
  }
  Req swapped() const {
    Req R = *this;
    std::swap(R.W[SwapA], R.W[SwapB]);
    return R;
  }
};

// Dependence graph of a region, built post-RA; the pass orders it itself.
class WindowDAG : public ScheduleDAGInstrs {
public:
  WindowDAG(MachineFunction &MF)
      : ScheduleDAGInstrs(MF, nullptr, /*RemoveKillFlags=*/true) {}
  void schedule() override {}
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
  // Per-block placement for a given entry state and preferred exit state.
  struct Plan {
    uint32_t Cost = 0;
    unsigned Exit = 0;
    unsigned Want = 0; // state at the first constrained instruction, or NS
    SmallVector<std::pair<MachineInstr *, unsigned>, 4> Inserts;
    SmallVector<std::pair<MachineInstr *, Req>, 4> Prefixes;
    SmallVector<std::pair<MachineInstr *, Req>, 4> Commutes;
  };

  bool CheckOnly;
  const RISCVInstrInfo *TII = nullptr;
  const TargetRegisterInfo *TRI = nullptr;
  const MCSubtargetInfo *STI = nullptr;
  std::unique_ptr<MCCodeEmitter> CE;
  DenseMap<unsigned, SmallVector<int8_t, 8>> FieldCache;
  unsigned NB = 1; // windows per field
  unsigned NS = 1; // window states; NS also stands for "unknown"

  unsigned field(unsigned S, unsigned F) const {
    for (unsigned I = 0; I < F; ++I)
      S /= NB;
    return S % NB;
  }
  bool satisfies(unsigned S, const Req &R) const {
    if (S == NS)
      return R.any();
    for (unsigned F = 0; F < NumFields; ++F)
      if (R.W[F] != AnyWin && field(S, F) != unsigned(R.W[F]))
        return false;
    return true;
  }
  // S satisfies R as it is or with its commutable fields swapped
  bool fits(unsigned S, const Req &R) const {
    return satisfies(S, R) || (R.SwapA >= 0 && S != NS &&
                               satisfies(S, R.swapped()));
  }

  const SmallVector<int8_t, 8> &operandFields(const MachineInstr &MI);
  Req requirement(MachineInstr &MI);
  void addCommutation(MachineInstr &MI, Req &R);
  Plan planBlock(const SmallVectorImpl<std::pair<MachineInstr *, Req>> &Reqs,
                 unsigned Entry, unsigned Target, int Parity = -1,
                 bool ForceExit = false) const;
  bool fetchParityKnown(const MachineFunction &MF) const;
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

// Field (0..3 for rd, rs1, rs2, rs3, or -1) of each operand of MI's opcode,
// found by encoding the instruction twice with distinct probe registers.
const SmallVector<int8_t, 8> &
RISCVVortexRegWindow::operandFields(const MachineInstr &MI) {
  auto It = FieldCache.find(MI.getOpcode());
  if (It != FieldCache.end())
    return It->second;

  SmallVector<int8_t, 8> Fields(MI.getNumOperands(), -1);
  uint32_t Enc[2] = {0, 0};
  SmallVector<unsigned, 8> Probe(MI.getNumOperands(), 0);
  bool OK = true;
  for (unsigned Pass = 0; Pass < 2 && OK; ++Pass) {
    MCInst Inst;
    Inst.setOpcode(MI.getOpcode());
    unsigned K = 0;
    for (unsigned I = 0, E = MI.getNumOperands(); I < E; ++I) {
      const MachineOperand &MO = MI.getOperand(I);
      if (MO.isReg() && MO.isImplicit())
        continue;
      if (MO.isReg()) {
        unsigned V = (Pass == 0) ? (K + 1) : (K + 17);
        if (V > 31) {
          OK = false;
          break;
        }
        Probe[I] = K + 1;
        Inst.addOperand(MCOperand::createReg(RISCV::X0 + V));
        ++K;
      } else {
        Inst.addOperand(MCOperand::createImm(0));
      }
    }
    if (!OK)
      break;
    SmallVector<char, 8> CB;
    SmallVector<MCFixup, 4> Fixups;
    CE->encodeInstruction(Inst, CB, Fixups, *STI);
    if (CB.size() != 4) {
      OK = false;
      break;
    }
    Enc[Pass] = uint32_t(uint8_t(CB[0])) | (uint32_t(uint8_t(CB[1])) << 8) |
                (uint32_t(uint8_t(CB[2])) << 16) |
                (uint32_t(uint8_t(CB[3])) << 24);
  }

  if (OK) {
    static const unsigned Shift[NumFields] = {7, 15, 20, 27};
    for (unsigned I = 0, E = MI.getNumOperands(); I < E; ++I) {
      if (!Probe[I])
        continue;
      for (unsigned F = 0; F < NumFields; ++F) {
        if (((Enc[0] >> Shift[F]) & 31) == Probe[I] &&
            ((Enc[1] >> Shift[F]) & 31) == Probe[I] + 16) {
          Fields[I] = F;
          break;
        }
      }
    }
    // Tied operands (amocas's rd in and out) are one register, encoded once:
    // the one the encoder skipped takes the field of its tie.
    const MCInstrDesc &Desc = MI.getDesc();
    for (unsigned I = 0, E = std::min<unsigned>(MI.getNumOperands(),
                                                Desc.getNumOperands());
         I < E; ++I) {
      int Tie = Desc.getOperandConstraint(I, MCOI::TIED_TO);
      if (Tie < 0)
        continue;
      if (Fields[I] < 0 && Fields[Tie] >= 0)
        Fields[I] = Fields[Tie];
      else if (Fields[Tie] < 0 && Fields[I] >= 0)
        Fields[Tie] = Fields[I];
    }
  } else {
    // Not a plain 32-bit encoding: its operands must stay in window 0.
    Fields.assign(MI.getNumOperands(), -2);
  }
  return FieldCache.try_emplace(MI.getOpcode(), std::move(Fields))
      .first->second;
}

Req RISCVVortexRegWindow::requirement(MachineInstr &MI) {
  Req R;
  if (MI.isMetaInstruction())
    return R;
  Req Zero;
  for (auto &W : Zero.W)
    W = 0;
  Zero.Fixed = true;

  switch (MI.getOpcode()) {
  case RISCV::ECALL:
  case RISCV::EBREAK:
  case RISCV::VX_SPLIT:
  case RISCV::VX_SPLIT_N:
  case RISCV::VX_JOIN:
  case RISCV::VX_PRED:
  case RISCV::VX_PRED_N:
  case RISCV::VX_TMC:
    for (const MachineOperand &MO : MI.explicit_operands())
      if (MO.isReg() && MO.getReg() &&
          TRI->getEncodingValue(MO.getReg()) >= 32)
        report_fatal_error("vortex register windows: " +
                           TII->getName(MI.getOpcode()) +
                           " names a register above x31");
    return Zero;
  default:
    break;
  }
  if (MI.isInlineAsm())
    return Zero;
  // An outlined function returns through a plain `jalr x0, t0`; any jump out
  // of the function returns to code that expects window zero.
  bool LeavesFunction =
      MI.isReturn() ||
      (MI.getParent()->succ_empty() &&
       (MI.isIndirectBranch() || (MI.getOpcode() == RISCV::JALR &&
                                  MI.getOperand(0).getReg() == RISCV::X0)));
  if (MI.isCall() || LeavesFunction) {
    // the call target (jalr) is encoded in window zero
    for (const MachineOperand &MO : MI.explicit_operands())
      if (MO.isReg() && MO.getReg() &&
          TRI->getEncodingValue(MO.getReg()) >= 32)
        report_fatal_error("vortex register windows: " +
                           TII->getName(MI.getOpcode()) +
                           " names a register above x31");
    return Zero;
  }

  if (MI.getOpcode() == RISCV::PseudoBR) {
    R.W[0] = 0; // emitted as jal x0
    return R;
  }

  bool HasReg = false;
  for (const MachineOperand &MO : MI.explicit_operands())
    if (MO.isReg() && MO.getReg())
      HasReg = true;
  if (!HasReg)
    return R;

  if (MI.getDesc().isPseudo()) {
    for (const MachineOperand &MO : MI.explicit_operands())
      if (MO.isReg() && MO.getReg() &&
          TRI->getEncodingValue(MO.getReg()) >= 32)
        report_fatal_error("vortex register windows: pseudo " +
                           TII->getName(MI.getOpcode()) +
                           " names a register above x31");
    return Zero;
  }

  const auto &Fields = operandFields(MI);
  for (unsigned I = 0, E = MI.getNumOperands(); I < E; ++I) {
    const MachineOperand &MO = MI.getOperand(I);
    if (!MO.isReg() || MO.isImplicit() || !MO.getReg())
      continue;
    int F = Fields[I];
    unsigned Win = TRI->getEncodingValue(MO.getReg()) >> 5;
    if (F == -2 || F == -1) {
      if (Win != 0)
        report_fatal_error("vortex register windows: " +
                           TII->getName(MI.getOpcode()) +
                           " cannot name a register above x31");
      if (F == -2)
        return Zero;
      continue;
    }
    if (R.W[F] != AnyWin && R.W[F] != int8_t(Win))
      report_fatal_error("vortex register windows: " +
                         TII->getName(MI.getOpcode()) +
                         " needs two windows in one field");
    R.W[F] = Win;
  }
  // Branch relaxation may put a `jal x0` (rd field 0) next to the branch.
  if (MI.isConditionalBranch() && R.W[0] == AnyWin)
    R.W[0] = 0;
  return R;
}

// Lets a commutable instruction whose commutable operands sit in different
// windows also run with those two fields' windows swapped.
void RISCVVortexRegWindow::addCommutation(MachineInstr &MI, Req &R) {
  if (!Commute || R.Fixed || R.any() || MI.isTerminator() ||
      MI.getDesc().isPseudo() || !MI.isCommutable())
    return;
  for (const MachineOperand &MO : MI.operands())
    if (MO.isReg() && MO.isTied())
      return;
  unsigned A = TargetInstrInfo::CommuteAnyOperandIndex;
  unsigned B = TargetInstrInfo::CommuteAnyOperandIndex;
  if (!TII->findCommutedOpIndices(MI, A, B))
    return;
  const auto &Fields = operandFields(MI);
  if (A >= Fields.size() || B >= Fields.size())
    return;
  int FA = Fields[A], FB = Fields[B];
  if (FA < 0 || FB < 0 || FA == FB || R.W[FA] == R.W[FB])
    return;
  R.SwapA = FA;
  R.SwapB = FB;
  R.OpA = A;
  R.OpB = B;
}

// Exact per-block placement: Cost[s] is the cheapest set of vx_rwin and
// vx_rpfx that reaches the current instruction in state s with every earlier
// requirement met. Without a Parity every write costs 1. With one (the parity
// of the block's first 4-byte slot), the state also holds the parity of the
// next slot, a write costs 1 in an even slot (it fuses) and AloneCost in an odd
// one, and a switch may also go before an instruction that does not need it.
// With ForceExit the block must end in state Target.
RISCVVortexRegWindow::Plan RISCVVortexRegWindow::planBlock(
    const SmallVectorImpl<std::pair<MachineInstr *, Req>> &Reqs,
    unsigned Entry, unsigned Target, int Parity, bool ForceExit) const {
  const unsigned N = Reqs.size();
  const bool Par = Parity >= 0;
  const unsigned NP = Par ? 2 : 1;  // slot parities tracked
  const unsigned Flip = Par ? 1 : 0; // a write moves the next slot by one
  const unsigned W = NS + 1;
  auto At = [&](unsigned S, unsigned P) { return P * W + S; };
  // a write costs OpUnit (AloneCost of them in an odd slot); a commuted
  // instruction costs 1, so that ties go to the instruction as it is
  constexpr uint32_t OpUnit = 64;
  auto OpCost = [&](unsigned P) -> uint32_t {
    return ((Par && P) ? uint32_t(AloneCost) : 1u) * OpUnit;
  };
  std::vector<uint32_t> Cost(NP * W, Inf), Next(NP * W);
  Cost[At(Entry, Par ? unsigned(Parity) : 0)] = 0;
  // How[i][p][s]: how instruction i was reached in state s with the slot after
  // it at parity p: kept, after a vx_rwin into s, or under a one-shot vx_rpfx.
  enum : uint8_t { Kept, Switched, Prefixed };
  std::vector<uint8_t> How(size_t(N) * NP * W, Kept);
  // BestBefore[i][p]: the cheapest state before instruction i, slot parity p
  std::vector<unsigned> BestBefore(size_t(N) * NP);
  // Sz[i]: parity of instruction i's size in 4-byte words
  std::vector<uint8_t> Sz(N, 0);

  for (unsigned I = 0; I < N; ++I) {
    const MachineInstr &MI = *Reqs[I].first;
    const Req &R = Reqs[I].second;
    if (Par)
      Sz[I] = (TII->getInstSizeInBytes(MI) / 4) & 1;
    unsigned Best[2] = {0, 0};
    for (unsigned P = 0; P < NP; ++P) {
      for (unsigned S = 1; S <= NS; ++S)
        if (Cost[At(S, P)] < Cost[At(Best[P], P)])
          Best[P] = S;
      BestBefore[size_t(I) * NP + P] = Best[P];
    }
    // a prefix gives the instruction its windows and leaves the warp's as
    // they are; it cannot sit between a block's terminators
    bool CanPrefix = UsePrefix && !R.any() && !R.Fixed && !MI.isTerminator();
    // a switch pays before an instruction that needs it, and with the slot
    // parity also one or more instructions earlier; nothing goes between
    // terminators or before a label or other meta instruction
    bool CanSwitch =
        !R.any() || (Par && !MI.isTerminator() && !MI.isMetaInstruction());
    uint8_t *H = &How[size_t(I) * NP * W];
    for (unsigned Q = 0; Q < NP; ++Q) {
      // parity of the slot before the instruction, and before a write there
      unsigned P = Q ^ Sz[I], P2 = P ^ Flip;
      for (unsigned S = 0; S <= NS; ++S) {
        uint32_t &C = Next[At(S, Q)];
        C = Inf;
        if (!fits(S, R)) {
          if (CanPrefix && Cost[At(S, P2)] < Inf) {
            C = Cost[At(S, P2)] + OpCost(P2);
            H[At(S, Q)] = Prefixed;
          }
          continue;
        }
        uint32_t Keep = Cost[At(S, P)];
        uint32_t Switch = (S == NS || !CanSwitch ||
                           Cost[At(Best[P2], P2)] >= Inf)
                              ? Inf
                              : Cost[At(Best[P2], P2)] + OpCost(P2);
        if (Keep <= Switch) {
          C = Keep;
          H[At(S, Q)] = Kept;
        } else {
          C = Switch;
          H[At(S, Q)] = Switched;
        }
        if (C < Inf && !satisfies(S, R))
          ++C;
      }
    }
    Cost.swap(Next);
  }

  Plan P;
  unsigned Exit = 0, ExitPar = 0;
  uint32_t ExitCost = Inf;
  for (unsigned Q = 0; Q < NP; ++Q) {
    for (unsigned S = 0; S <= NS; ++S) {
      if (Cost[At(S, Q)] >= Inf || (ForceExit && S != Target))
        continue;
      uint32_t C =
          Cost[At(S, Q)] + ((Target != NS && S != Target) ? OpCost(Q) : 0);
      if (C < ExitCost || (C == ExitCost && S == Target && Exit != Target)) {
        ExitCost = C;
        Exit = S;
        ExitPar = Q;
      }
    }
  }
  assert(ExitCost < Inf && "no feasible window placement");
  P.Exit = Exit;
  P.Cost = Cost[At(Exit, ExitPar)];
  P.Want = NS;

  unsigned S = Exit, Q = ExitPar;
  for (unsigned I = N; I-- > 0;) {
    if (!Reqs[I].second.any())
      P.Want = S;
    uint8_t H = How[(size_t(I) * NP) * W + At(S, Q)];
    Q ^= Sz[I];
    if (H == Prefixed) {
      P.Prefixes.push_back(Reqs[I]);
      Q ^= Flip;
      continue;
    }
    // kept or switched into: commuted if only the swapped windows fit
    if (!satisfies(S, Reqs[I].second))
      P.Commutes.push_back(Reqs[I]);
    if (H == Switched) {
      P.Inserts.push_back({Reqs[I].first, S});
      Q ^= Flip;
      S = BestBefore[size_t(I) * NP + Q];
    }
  }
  assert((!Par || Q == unsigned(Parity)) && "slot parity lost in the replay");
  std::reverse(P.Inserts.begin(), P.Inserts.end());
  return P;
}

// The slot of every instruction is known when all of them are 4-byte words.
// With compressed instructions the emitter may shrink one that the size
// estimate counts as 4 bytes (a return, a call), so the slots are unknown.
bool RISCVVortexRegWindow::fetchParityKnown(const MachineFunction &MF) const {
  if (MF.getSubtarget<RISCVSubtarget>().hasStdExtCOrZca())
    return false;
  for (const MachineBasicBlock &MBB : MF)
    for (const MachineInstr &MI : MBB)
      if (TII->getInstSizeInBytes(MI) % 4)
        return false;
  return true;
}

bool RISCVVortexRegWindow::isRegionBoundary(const MachineInstr &MI) const {
  const MachineBasicBlock *MBB = MI.getParent();
  if (MI.isDebugInstr() || MI.isCall() || MI.isInlineAsm() ||
      TII->isSchedulingBoundary(MI, MBB, *MBB->getParent()))
    return true;
  Req R = const_cast<RISCVVortexRegWindow *>(this)->requirement(
      const_cast<MachineInstr &>(MI));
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
// instructions that close to the earliest unscheduled one are candidates, so the
// order keeps the scheduler's spacing of loads and long-latency operations.
void RISCVVortexRegWindow::reorderBlock(MachineBasicBlock &MBB,
                                        WindowDAG &DAG) {
  for (auto I = MBB.begin(), E = MBB.end(); I != E;) {
    if (isRegionBoundary(*I)) {
      ++I;
      continue;
    }
    auto Begin = I;
    unsigned N = 0;
    while (I != E && !isRegionBoundary(*I)) {
      ++I;
      ++N;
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
      R[SU.NodeNum] = requirement(*SU.getInstr());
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
    while (!Ready.empty()) {
      unsigned BestIdx = 0;
      bool BestFits = false;
      // every dependence points forward in the original order, so the earliest
      // unscheduled instruction is always ready
      unsigned First = *std::min_element(Ready.begin(), Ready.end());
      for (unsigned K = 0; K < Ready.size(); ++K) {
        if (ReorderReach && Ready[K] > First + ReorderReach)
          continue;
        const Req &Q = R[Ready[K]];
        bool Fits = true;
        for (unsigned F = 0; F < NumFields; ++F)
          Fits &= Q.W[F] == AnyWin || Cur[F] == AnyWin || Q.W[F] == Cur[F];
        if ((Fits && !BestFits) ||
            (Fits == BestFits && Ready[K] < Ready[BestIdx])) {
          BestIdx = K;
          BestFits = Fits;
        }
      }
      unsigned U = Ready[BestIdx];
      Ready.erase(Ready.begin() + BestIdx);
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
    DAG.exitRegion();
    DAG.finishBlock();
    assert(Order.size() == N && "region not fully scheduled");
    for (MachineInstr *MI : Order)
      MBB.splice(End, &MBB, MI->getIterator());
  }
}

bool RISCVVortexRegWindow::runOnMachineFunction(MachineFunction &MF) {
  const auto &ST = MF.getSubtarget<RISCVSubtarget>();
  unsigned MaxRegs = RISCV::getVortexMaxRegs(ST);
  if (MaxRegs <= 32 || skipFunction(MF.getFunction()))
    return false;

  TII = ST.getInstrInfo();
  TRI = ST.getRegisterInfo();
  STI = &ST;
  CE.reset(MF.getTarget().getTarget().createMCCodeEmitter(
      *MF.getTarget().getMCInstrInfo(), MF.getContext()));
  FieldCache.clear();
  NB = MaxRegs / 32;
  NS = NB * NB * NB * NB;

  if (CheckOnly) {
    // The study modes leave the sticky windows zero and are not replayed.
    if (RISCV::getVortexRwinMode() == 0)
      checkPlacement(MF);
    CE.reset();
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
        Req R = requirement(MI);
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
    CE.reset();
    return Modified;
  }

  if (EnableReorder) {
    WindowDAG DAG(MF);
    for (auto &MBB : MF)
      reorderBlock(MBB, DAG);
  }

  // Requirements of every block, in order.
  DenseMap<const MachineBasicBlock *,
           SmallVector<std::pair<MachineInstr *, Req>, 32>>
      Reqs;
  // A vx_rwin cannot go between a block's terminators, so the first one
  // takes the requirements of those after it.
  for (auto &MBB : MF) {
    auto &V = Reqs[&MBB];
    int First = -1;
    for (auto &MI : MBB) {
      Req R = requirement(MI);
      if (MI.isTerminator()) {
        if (First < 0) {
          First = V.size();
        } else {
          Req &T = V[First].second;
          for (unsigned F = 0; F < NumFields; ++F) {
            if (R.W[F] == AnyWin)
              continue;
            if (T.W[F] != AnyWin && T.W[F] != R.W[F])
              report_fatal_error("vortex register windows: a block's "
                                 "terminators need two windows in one field");
            T.W[F] = R.W[F];
          }
          R = Req();
        }
      }
      addCommutation(MI, R);
      V.push_back({&MI, R});
    }
  }

  ReversePostOrderTraversal<MachineFunction *> RPOT(&MF);
  const MachineBasicBlock *EntryMBB = &MF.front();
  constexpr unsigned Undef = ~0u;
  DenseMap<const MachineBasicBlock *, unsigned> Entry, Exit, Want;
  DenseMap<const MachineBasicBlock *, Plan> Plans;
  for (auto *MBB : RPOT) {
    Exit[MBB] = Undef;
    Want[MBB] = NS;
  }

  auto mergePreds = [&](const MachineBasicBlock *MBB, bool Strict) {
    unsigned M = (MBB == EntryMBB) ? 0u : Undef;
    for (auto *Pred : MBB->predecessors()) {
      unsigned E = Exit.lookup(Pred);
      if (E == Undef) {
        if (Strict)
          return NS;
        continue;
      }
      if (M == Undef)
        M = E;
      else if (M != E)
        return NS;
    }
    return (M == Undef) ? NS : M;
  };
  auto targetOf = [&](const MachineBasicBlock *MBB) {
    if (MBB->succ_size() != 1)
      return NS;
    return Want.lookup(*MBB->succ_begin());
  };

  // Heuristic rounds: entry states, exit preferences and wants settle.
  for (unsigned Round = 0; Round < 8; ++Round) {
    bool Changed = false;
    for (auto *MBB : RPOT) {
      unsigned E = mergePreds(MBB, false);
      Plan P = planBlock(Reqs[MBB], E, targetOf(MBB));
      unsigned W = (P.Want != NS) ? P.Want : targetOf(MBB);
      Changed |= Entry[MBB] != E || Exit[MBB] != P.Exit || Want[MBB] != W;
      Entry[MBB] = E;
      Exit[MBB] = P.Exit;
      Want[MBB] = W;
      Plans[MBB] = std::move(P);
    }
    if (!Changed)
      break;
  }

  // Sound fixed point: a block whose entry state no longer matches all of its
  // predecessors' exits restarts from unknown, which only removes knowledge.
  DenseMap<const MachineBasicBlock *, bool> ForcedUnknown;
  for (bool Changed = true; Changed;) {
    Changed = false;
    for (auto *MBB : RPOT) {
      unsigned E = ForcedUnknown.lookup(MBB) ? NS : mergePreds(MBB, true);
      if (E == Entry[MBB])
        continue;
      E = NS;
      ForcedUnknown[MBB] = true;
      Plan P = planBlock(Reqs[MBB], E, targetOf(MBB));
      Entry[MBB] = E;
      Exit[MBB] = P.Exit;
      Plans[MBB] = std::move(P);
      Changed = true;
    }
  }

  // Fetch parity: with entries and exits fixed, replan every block in layout
  // order from the parity of its first slot. A block keeps the exit state its
  // successors were planned from; an unknown exit may become any state.
  // The branch relaxation after this pass turns a conditional branch that the
  // inserted writes put out of reach into an inverted branch over a jump, 4
  // bytes more, which shifts every slot after it: count those too.
  if (FetchParity && fetchParityKnown(MF)) {
    MF.ensureAlignment(Align(8));
    DenseMap<const MachineBasicBlock *, unsigned> Size, Grow;
    for (const MachineBasicBlock &MBB : MF) {
      unsigned B = 0;
      for (const MachineInstr &MI : MBB)
        B += TII->getInstSizeInBytes(MI);
      Size[&MBB] = B;
    }
    auto Ops = [&](const MachineBasicBlock &MBB) -> unsigned {
      auto It = Plans.find(&MBB);
      return It == Plans.end()
                 ? 0
                 : It->second.Inserts.size() + It->second.Prefixes.size();
    };
    // Grows the blocks whose branches will not reach with the planned writes
    // in; true if any grew. Like the relaxation, a block never shrinks back.
    auto Relax = [&]() {
      bool Grew = false;
      for (unsigned Round = 0; Round < 8; ++Round) {
        DenseMap<const MachineBasicBlock *, uint64_t> Start;
        uint64_t Off = 0;
        for (const MachineBasicBlock &MBB : MF) {
          Off = alignTo(Off, MBB.getAlignment());
          Start[&MBB] = Off;
          Off += Size[&MBB] + 4 * Ops(MBB) + Grow.lookup(&MBB);
        }
        bool Changed = false;
        for (MachineBasicBlock &MBB : MF) {
          uint64_t End = Start[&MBB] + Size[&MBB] + 4 * Ops(MBB);
          unsigned G = 0;
          for (MachineInstr &MI : MBB.terminators()) {
            switch (MI.getOpcode()) {
            case RISCV::BEQ:
            case RISCV::BNE:
            case RISCV::BLT:
            case RISCV::BGE:
            case RISCV::BLTU:
            case RISCV::BGEU:
              break;
            default:
              continue;
            }
            MachineBasicBlock *Dest = TII->getBranchDestBlock(MI);
            int64_t Disp = int64_t(Start[Dest]) - int64_t(End);
            if (!TII->isBranchOffsetInRange(MI.getOpcode(), Disp))
              G += 4;
          }
          if (G > Grow.lookup(&MBB)) {
            Grow[&MBB] = G;
            Changed = Grew = true;
          }
        }
        if (!Changed)
          break;
      }
      return Grew;
    };
    // Replan every block in layout order from the parity of its first slot.
    auto Replan = [&]() {
      unsigned Slot = 0; // parity of the next 4-byte slot from the start
      for (MachineBasicBlock &MBB : MF) {
        if (MBB.getAlignment() >= Align(8))
          Slot = 0;
        auto It = Plans.find(&MBB);
        if (It != Plans.end()) {
          unsigned X = Exit[&MBB];
          It->second = planBlock(Reqs[&MBB], Entry[&MBB], X, Slot,
                                 /*ForceExit=*/X != NS);
          Slot ^= Ops(MBB) & 1;
        }
        Slot ^= ((Size[&MBB] + Grow.lookup(&MBB)) / 4) & 1;
      }
    };
    Relax();
    Replan();
    if (Relax())
      Replan();
  }

  bool Modified = false;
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
          .addImm(field(S, 0))
          .addImm(field(S, 1))
          .addImm(field(S, 2))
          .addImm(field(S, 3));
      ++NumRwin;
      Modified = true;
    }
  }

  checkPlacement(MF);

  CE.reset();
  return Modified;
}

// Replays the windows of every reachable block from the state its predecessors
// leave (window zero at the entry, unknown where they disagree) and fails on
// an instruction whose operands are not in the windows it runs under.
void RISCVVortexRegWindow::checkPlacement(MachineFunction &MF) {
  auto apply = [&](const MachineInstr &MI, unsigned S) {
    if (MI.getOpcode() != RISCV::VX_RWIN)
      return S;
    S = 0;
    for (unsigned F = NumFields; F-- > 0;)
      S = S * NB + MI.getOperand(F).getImm();
    return S;
  };

  constexpr unsigned Undef = ~0u;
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
      Req R = requirement(MI);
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
      if (!satisfies(S, R))
        report_fatal_error("vortex register windows: " +
                           TII->getName(MI.getOpcode()) +
                           " runs in the wrong windows in " + MF.getName());
    }
    if (Pfx)
      report_fatal_error("vortex register windows: a prefix ends a block in " +
                         MF.getName());
  }
}
