//===-- RISCVVortexWindowModel.cpp - Vortex register-window cost model ----===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#include "RISCVVortexWindowModel.h"
#include "MCTargetDesc/RISCVBaseInfo.h"
#include "RISCVInstrInfo.h"
#include "RISCVSubtarget.h"
#include "llvm/ADT/PostOrderIterator.h"
#include "llvm/CodeGen/MachineFunction.h"
#include "llvm/MC/MCCodeEmitter.h"
#include "llvm/MC/MCContext.h"
#include "llvm/MC/MCFixup.h"
#include "llvm/MC/MCInst.h"
#include "llvm/MC/TargetRegistry.h"
#include "llvm/Support/CommandLine.h"
#include "llvm/Support/ErrorHandling.h"
#include "llvm/Target/TargetMachine.h"
#include <array>

using namespace llvm;
using namespace llvm::RISCVVortexWindows;

static cl::opt<bool> UsePrefix(
    "riscv-vortex-rwin-prefix", cl::Hidden, cl::init(true),
    cl::desc("Give an instruction its windows with a one-shot vx_rpfx where "
             "that is cheaper than switching the warp's windows"));
static cl::opt<unsigned> AloneCost(
    "riscv-vortex-rwin-alone-cost", cl::Hidden, cl::init(4),
    cl::desc("Cost of a window write that does not fuse with the next "
             "instruction, against 1 for one that does"));
static cl::opt<bool> Commute(
    "riscv-vortex-rwin-commute", cl::Hidden, cl::init(true),
    cl::desc("Commute an instruction's operands where that lets it run in the "
             "current register windows"));

namespace {
constexpr uint32_t Inf = Unreachable;
/// How the per-block dynamic program reached a state at an instruction.
enum : uint8_t { Kept, Switched, Prefixed };
/// Most rounds of the branch-relaxation estimate: a round can only move
/// blocks by the few bytes of a relaxed branch.
constexpr unsigned MaxRelaxRounds = 8;
/// Rounds of the heuristic dataflow over block entry and exit states.
constexpr unsigned DataflowRounds = 8;
} // end anonymous namespace

WindowModel::WindowModel(const MachineFunction &MF, unsigned NumWindows)
    : NB(NumWindows), NS(NumWindows * NumWindows * NumWindows * NumWindows) {
  const auto &ST = MF.getSubtarget<RISCVSubtarget>();
  TII = ST.getInstrInfo();
  TRI = ST.getRegisterInfo();
  STI = &ST;
  CE.reset(MF.getTarget().getTarget().createMCCodeEmitter(
      *MF.getTarget().getMCInstrInfo(), MF.getContext()));
}

WindowModel::~WindowModel() = default;

// Found by encoding the instruction twice with distinct probe registers. A
// frame index (code before frame lowering) stands in a register field, the
// base of a stack access, so it is probed as a register too: the fields are
// cached per opcode and must not depend on the kind of one instance's
// operands.
ArrayRef<int8_t> WindowModel::operandFields(const MachineInstr &MI) {
  auto It = FieldIndex.find(MI.getOpcode());
  if (It != FieldIndex.end())
    return FieldStore[It->second];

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
      if (MO.isReg() || MO.isFI()) {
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
  // A register the hardware names itself (a tensor-core operand at its fixed
  // register) is in no field, whatever its window.
  const MCInstrDesc &Desc = MI.getDesc();
  for (unsigned I = 0, E = std::min<unsigned>(MI.getNumOperands(),
                                              Desc.getNumOperands());
       I < E; ++I)
    if (Desc.operands()[I].OperandType == RISCVOp::OPERAND_VX_HWREG)
      Fields[I] = HWNamed;
  FieldIndex[MI.getOpcode()] = FieldStore.size();
  FieldStore.push_back(std::move(Fields));
  return FieldStore.back();
}

std::optional<unsigned> WindowModel::windowOf(MCRegister Reg) const {
  unsigned Win = TRI->getEncodingValue(Reg) >> 5;
  for (MCPhysReg Sub : TRI->subregs(Reg))
    if (unsigned(TRI->getEncodingValue(Sub) >> 5) != Win)
      return std::nullopt;
  return Win;
}

unsigned WindowModel::copyMoves(const MachineInstr &MI, RegOfFn RegOf) const {
  assert(MI.isCopy() && "not a copy");
  MCRegister Dst = RegOf(MI.getOperand(0)), Src = RegOf(MI.getOperand(1));
  if (!Dst || !Src || TRI->getEncodingValue(Dst) == TRI->getEncodingValue(Src))
    return 0;
  // RegOf resolves sub-register indices, so both sides name registers of the
  // same size; count the smaller side so a malformed copy is never priced as
  // a whole group.
  auto NumUnits = [&](MCRegister Reg) -> unsigned {
    auto Units = TRI->regunits(Reg);
    return std::distance(Units.begin(), Units.end());
  };
  unsigned DstUnits = NumUnits(Dst), SrcUnits = NumUnits(Src);
  assert(DstUnits == SrcUnits && "copy between registers of different sizes");
  return std::max(1u, std::min(DstUnits, SrcUnits));
}

// The spill or reload pseudo's operands are those of its scalar accesses: the
// group (the data, rs2 of a store or rd of a load), the base (rs1: a frame
// index, which frame lowering makes sp or the frame pointer), the offset.
std::optional<Req> WindowModel::groupSpillEstimate(const MachineInstr &MI,
                                                   RegOfFn RegOf) const {
  std::optional<RISCV::VXGroupSpillInfo> Info = RISCV::getVXGroupSpillInfo(
      MI.getOpcode(), MI.getMF()->getSubtarget<RISCVSubtarget>().is64Bit());
  if (!Info)
    return std::nullopt;
  Req R;
  const MachineOperand &Data = MI.getOperand(0), &Base = MI.getOperand(1);
  if (MCRegister Reg = Data.isReg() ? RegOf(Data) : MCRegister()) {
    std::optional<unsigned> Win = windowOf(Reg);
    if (!Win) {
      R.Illegal = true;
      return R;
    }
    R.W[Info->IsLoad ? 0 : 2] = *Win;
  }
  if (Base.isFI())
    R.W[1] = 0;
  else if (MCRegister Reg = Base.isReg() ? RegOf(Base) : MCRegister())
    R.W[1] = TRI->getEncodingValue(Reg) >> 5;
  return R;
}

Req WindowModel::pseudoEstimate(const MachineInstr &MI, RegOfFn RegOf) const {
  Req R;
  auto Win = [&](MCRegister Reg) {
    return int8_t(TRI->getEncodingValue(Reg) >> 5);
  };
  if (MI.isCopy()) {
    if (copyMoves(MI, RegOf)) {
      R.W[0] = Win(RegOf(MI.getOperand(0)));
      R.W[1] = Win(RegOf(MI.getOperand(1)));
    }
    return R;
  }
  if (std::optional<Req> Spill = groupSpillEstimate(MI, RegOf))
    return *Spill;
  unsigned NextUse = 1;
  for (const MachineOperand &MO : MI.explicit_operands()) {
    if (!MO.isReg() || !MO.getReg())
      continue;
    MCRegister Reg = RegOf(MO);
    if (!Reg)
      continue;
    if (MO.isDef()) {
      if (R.W[0] == AnyWin)
        R.W[0] = Win(Reg);
    } else if (NextUse < NumFields) {
      R.W[NextUse++] = Win(Reg);
    }
  }
  return R;
}

unsigned WindowModel::stateOf(ArrayRef<unsigned> W) const {
  assert(W.size() == NumFields && "one window per field");
  unsigned S = 0;
  for (unsigned F = NumFields; F-- > 0;) {
    assert(W[F] < NB && "window out of range");
    S = S * NB + W[F];
  }
  return S;
}

MCRegister RISCVVortexWindows::namedReg(const MachineOperand &MO) {
  return MO.getReg().asMCReg();
}

Req WindowModel::requirement(const MachineInstr &MI) {
  return requirement(MI, namedReg, ReqMode::Exact);
}

Req WindowModel::requirement(const MachineInstr &MI, RegOfFn RegOf,
                             ReqMode Mode) {
  Req R;
  if (MI.isMetaInstruction())
    return R;
  const bool Exact = Mode == ReqMode::Exact;
  Req Zero;
  for (auto &W : Zero.W)
    W = 0;
  Zero.Fixed = true;

  // The register of a register operand, or none.
  auto regOf = [&](const MachineOperand &MO) {
    return (MO.isReg() && MO.getReg()) ? RegOf(MO) : MCRegister();
  };
  auto firstWindow = [&](MCRegister Reg) {
    return TRI->getEncodingValue(Reg) >> 5;
  };
  auto namesHigh = [&]() {
    for (const MachineOperand &MO : MI.explicit_operands())
      if (MCRegister Reg = regOf(MO); Reg && firstWindow(Reg))
        return true;
    return false;
  };
  // An operand the instruction cannot reach in its register: a fatal error in
  // final code, an unusable assignment when estimating.
  auto unusable = [&](const Twine &Msg) {
    if (Exact)
      report_fatal_error("vortex register windows: " + Msg);
    Req Bad;
    Bad.Illegal = true;
    return Bad;
  };

  switch (MI.getOpcode()) {
  case RISCV::ECALL:
  case RISCV::EBREAK:
  case RISCV::VX_SPLIT:
  case RISCV::VX_SPLIT_N:
  case RISCV::VX_JOIN:
  case RISCV::VX_PRED:
  case RISCV::VX_PRED_N:
  case RISCV::PseudoVX_PRED_BR:
  case RISCV::VX_TMC:
    if (namesHigh())
      return unusable(TII->getName(MI.getOpcode()) +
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
    if (namesHigh())
      return unusable(TII->getName(MI.getOpcode()) +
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
    if (!Exact)
      return pseudoEstimate(MI, regOf);
    if (namesHigh())
      return unusable("pseudo " + TII->getName(MI.getOpcode()) +
                      " names a register above x31");
    return Zero;
  }

  ArrayRef<int8_t> Fields = operandFields(MI);
  for (unsigned I = 0, E = MI.getNumOperands(); I < E; ++I) {
    const MachineOperand &MO = MI.getOperand(I);
    unsigned Win;
    if (MO.isFI()) {
      // frame lowering puts sp or the frame pointer there, both in window 0
      Win = 0;
    } else {
      if (!MO.isReg() || MO.isImplicit())
        continue;
      MCRegister Reg = regOf(MO);
      if (!Reg)
        continue;
      std::optional<unsigned> W = windowOf(Reg);
      if (!W)
        return unusable(TII->getName(MI.getOpcode()) +
                        " names a register group that crosses a window");
      Win = *W;
    }
    int F = Fields[I];
    if (F == HWNamed)
      continue;
    if (F == -2 || F == -1) {
      if (Win != 0)
        return unusable(TII->getName(MI.getOpcode()) +
                        " cannot name a register above x31");
      if (F == -2)
        return Zero;
      continue;
    }
    if (R.W[F] != AnyWin && R.W[F] != int8_t(Win))
      return unusable(TII->getName(MI.getOpcode()) +
                      " needs two windows in one field");
    R.W[F] = Win;
  }
  // Branch relaxation may put a `jal x0` (rd field 0) next to the branch.
  if (MI.isConditionalBranch() && R.W[0] == AnyWin)
    R.W[0] = 0;
  return R;
}

void WindowModel::addCommutation(const MachineInstr &MI, Req &R) {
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
  ArrayRef<int8_t> Fields = operandFields(MI);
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

void WindowModel::foldTerminator(Req &First, const Req &Later,
                                 ReqMode Mode) const {
  First.Illegal |= Later.Illegal;
  for (unsigned F = 0; F < NumFields; ++F) {
    if (Later.W[F] == AnyWin)
      continue;
    if (First.W[F] != AnyWin && First.W[F] != Later.W[F]) {
      if (Mode == ReqMode::Exact)
        report_fatal_error("vortex register windows: a block's "
                           "terminators need two windows in one field");
      First.Illegal = true;
    }
    First.W[F] = Later.W[F];
  }
}

BlockReqs WindowModel::blockRequirements(MachineBasicBlock &MBB, RegOfFn RegOf,
                                         ReqMode Mode) {
  BlockReqs V;
  int First = -1;
  for (auto &MI : MBB) {
    Req R = requirement(MI, RegOf, Mode);
    if (MI.isTerminator()) {
      if (First < 0) {
        First = V.size();
      } else {
        foldTerminator(V[First].second, R, Mode);
        R = Req();
      }
    }
    addCommutation(MI, R);
    V.push_back({&MI, R});
  }
  return V;
}

uint32_t WindowModel::aloneCost() const { return AloneCost * OpUnit; }

unsigned WindowModel::sizeOf(const MachineInstr &MI, SizeOfFn SizeOf) const {
  return SizeOf ? SizeOf(MI) : TII->getInstSizeInBytes(MI);
}

// With linker relaxation the linker turns a direct call (auipc + jalr) into a
// jal: a kernel image is far inside a jal's reach. The call then takes one
// fetch slot, and the slots after it are counted from the linked code. The
// count is what the linker does when it relaxes (window objects are linked
// with relaxation, the default): linked with --no-relax, or calling a target
// beyond a jal's reach, the code after a call keeps eight bytes per call and
// its writes may land in the other slot. That costs fetch slots, never
// correctness. A PseudoJump stays two slots: branch relaxation emits it only
// for a target beyond a jal's reach, which the linker cannot shrink either.
unsigned WindowModel::slotSize(const MachineInstr &MI, SizeOfFn SizeOf) const {
  if (STI->hasFeature(RISCV::FeatureRelax)) {
    switch (MI.getOpcode()) {
    case RISCV::PseudoCALL:
    case RISCV::PseudoCALLReg:
    case RISCV::PseudoTAIL:
      return 4;
    }
  }
  return sizeOf(MI, SizeOf);
}

// Cost[s] is the cheapest set of vx_rwin and vx_rpfx that reaches the current
// instruction in state s with every earlier requirement met. Without a slot
// model every write costs 1. With one, the state also holds the parity of the
// next slot (starting from Par->First), a write costs 1 in an even slot (it
// fuses) and Par->Alone / OpUnit in an odd one, and a switch may also go
// before an instruction that does not need it.
BlockDP WindowModel::runBlockDP(ArrayRef<std::pair<MachineInstr *, Req>> Reqs,
                                unsigned Entry, std::optional<SlotParity> SP,
                                SizeOfFn SizeOf) const {
  const unsigned N = Reqs.size();
  const bool Par = SP.has_value();
  BlockDP DP;
  DP.Par = SP;
  const unsigned NP = DP.numParities();
  const unsigned Flip = Par ? 1 : 0; // a write moves the next slot by one
  const unsigned W = NS + 1;
  auto At = [&](unsigned S, unsigned P) { return P * W + S; };
  // a write costs OpUnit (Alone in an odd slot); a commuted instruction
  // costs 1, so that ties go to the instruction as it is
  auto OpCost = [&](unsigned P) -> uint32_t { return P ? SP->Alone : OpUnit; };
  std::vector<uint32_t> &Cost = DP.Cost;
  Cost.assign(NP * W, Inf);
  std::vector<uint32_t> Next(NP * W);
  Cost[At(Entry, Par ? SP->First : 0)] = 0;
  DP.How.assign(size_t(N) * NP * W, Kept);
  DP.BestBefore.resize(size_t(N) * NP);
  DP.Sz.assign(N, 0);

  for (unsigned I = 0; I < N; ++I) {
    const MachineInstr &MI = *Reqs[I].first;
    const Req &R = Reqs[I].second;
    if (Par)
      DP.Sz[I] = (slotSize(MI, SizeOf) / 4) & 1;
    unsigned Best[2] = {0, 0};
    for (unsigned P = 0; P < NP; ++P) {
      for (unsigned S = 1; S <= NS; ++S)
        if (Cost[At(S, P)] < Cost[At(Best[P], P)])
          Best[P] = S;
      DP.BestBefore[size_t(I) * NP + P] = Best[P];
    }
    // a prefix gives the instruction its windows and leaves the warp's as
    // they are; it cannot sit between a block's terminators
    bool CanPrefix = UsePrefix && !R.any() && !R.Fixed && !MI.isTerminator();
    // a switch pays before an instruction that needs it, and with the slot
    // parity also one or more instructions earlier; nothing goes between
    // terminators or before a label or other meta instruction
    bool CanSwitch =
        !R.any() || (Par && !MI.isTerminator() && !MI.isMetaInstruction());
    uint8_t *H = &DP.How[size_t(I) * NP * W];
    for (unsigned Q = 0; Q < NP; ++Q) {
      // parity of the slot before the instruction, and before a write there
      unsigned P = Q ^ DP.Sz[I], P2 = P ^ Flip;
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
  return DP;
}

Plan WindowModel::planFromDP(ArrayRef<std::pair<MachineInstr *, Req>> Reqs,
                             const BlockDP &DP, unsigned Target, bool ForceExit,
                             std::optional<unsigned> ExitParity) const {
  const unsigned N = Reqs.size();
  const bool Par = DP.Par.has_value();
  const unsigned NP = DP.numParities();
  const unsigned Flip = Par ? 1 : 0;
  const unsigned W = NS + 1;
  auto At = [&](unsigned S, unsigned P) { return P * W + S; };
  auto OpCost = [&](unsigned P) -> uint32_t {
    return P ? DP.Par->Alone : OpUnit;
  };

  Plan P;
  unsigned Exit = 0, ExitPar = 0;
  uint32_t ExitCost = Inf;
  for (unsigned Q = 0; Q < NP; ++Q) {
    if (ExitParity && Q != *ExitParity)
      continue;
    for (unsigned S = 0; S <= NS; ++S) {
      if (DP.Cost[At(S, Q)] >= Inf || (ForceExit && S != Target))
        continue;
      uint32_t C =
          DP.Cost[At(S, Q)] + ((Target != NS && S != Target) ? OpCost(Q) : 0);
      if (C < ExitCost || (C == ExitCost && S == Target && Exit != Target)) {
        ExitCost = C;
        Exit = S;
        ExitPar = Q;
      }
    }
  }
  if (ExitParity && ExitCost >= Inf) {
    P.Cost = P.CostToTarget = Inf;
    return P;
  }
  assert(ExitCost < Inf && "no feasible window placement");
  P.Exit = Exit;
  P.Cost = DP.Cost[At(Exit, ExitPar)];
  P.CostToTarget = ExitCost;
  P.Want = NS;

  unsigned S = Exit, Q = ExitPar;
  for (unsigned I = N; I-- > 0;) {
    if (!Reqs[I].second.any())
      P.Want = S;
    uint8_t H = DP.How[(size_t(I) * NP) * W + At(S, Q)];
    Q ^= DP.Sz[I];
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
      S = DP.BestBefore[size_t(I) * NP + Q];
    }
  }
  assert((!Par || Q == DP.Par->First) && "slot parity lost in the replay");
  std::reverse(P.Inserts.begin(), P.Inserts.end());
  return P;
}

Plan WindowModel::planBlock(ArrayRef<std::pair<MachineInstr *, Req>> Reqs,
                            unsigned Entry, unsigned Target,
                            std::optional<SlotParity> Par, bool ForceExit,
                            SizeOfFn SizeOf) const {
  return planFromDP(Reqs, runBlockDP(Reqs, Entry, Par, SizeOf), Target,
                    ForceExit);
}

unsigned WindowModel::target(const FunctionPlan &FP,
                             const MachineBasicBlock &MBB) const {
  if (MBB.succ_size() != 1)
    return NS;
  auto It = FP.Want.find(*MBB.succ_begin());
  return It == FP.Want.end() ? 0 : It->second;
}

// A block's entry is the merge of its predecessors' exits: zero at the
// function entry, unknown where they disagree. A landing pad starts in window
// zero whatever its invoke block's exit: the unwinder enters it from the
// personality routine, after a chain of returns, all in window zero. A block
// with a single successor prefers to end in the state its successor wants, so
// loop bodies close in the state the loop header needs and the switch into
// that state lands in the preheader.
FunctionPlan WindowModel::planFunction(
    MachineFunction &MF,
    const DenseMap<const MachineBasicBlock *, BlockReqs> &Reqs) const {
  auto ReqsOf = [&](const MachineBasicBlock *MBB) -> ArrayRef<
                    std::pair<MachineInstr *, Req>> {
    auto It = Reqs.find(MBB);
    assert(It != Reqs.end() && "a reachable block has no requirements");
    return It->second;
  };
  ReversePostOrderTraversal<MachineFunction *> RPOT(&MF);
  const MachineBasicBlock *EntryMBB = &MF.front();
  constexpr unsigned Undef = ~0u;
  FunctionPlan FP;
  for (auto *MBB : RPOT) {
    FP.Exit[MBB] = Undef;
    FP.Want[MBB] = NS;
  }

  auto mergePreds = [&](const MachineBasicBlock *MBB, bool Strict) {
    if (MBB->isEHPad())
      return 0u;
    unsigned M = (MBB == EntryMBB) ? 0u : Undef;
    for (auto *Pred : MBB->predecessors()) {
      unsigned E = FP.Exit.lookup(Pred);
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

  // Heuristic rounds: entry states, exit preferences and wants settle.
  for (unsigned Round = 0; Round < DataflowRounds; ++Round) {
    bool Changed = false;
    for (auto *MBB : RPOT) {
      unsigned E = mergePreds(MBB, false);
      unsigned T = target(FP, *MBB);
      ArrayRef<std::pair<MachineInstr *, Req>> R = ReqsOf(MBB);
      FP.Steps += planSteps(R.size());
      Plan P = planBlock(R, E, T);
      unsigned W = (P.Want != NS) ? P.Want : T;
      Changed |= FP.Entry[MBB] != E || FP.Exit[MBB] != P.Exit ||
                 FP.Want[MBB] != W;
      FP.Entry[MBB] = E;
      FP.Exit[MBB] = P.Exit;
      FP.Want[MBB] = W;
      FP.Plans[MBB] = std::move(P);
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
      if (E == FP.Entry[MBB])
        continue;
      E = NS;
      ForcedUnknown[MBB] = true;
      ArrayRef<std::pair<MachineInstr *, Req>> R = ReqsOf(MBB);
      FP.Steps += planSteps(R.size());
      Plan P = planBlock(R, E, target(FP, *MBB));
      FP.Entry[MBB] = E;
      FP.Exit[MBB] = P.Exit;
      FP.Plans[MBB] = std::move(P);
      Changed = true;
    }
  }
  return FP;
}

// With compressed instructions the emitter may shrink one that the size
// estimate counts as 4 bytes (a return, a call), so the slots are unknown.
bool WindowModel::parityKnown(const MachineFunction &MF,
                              SizeOfFn SizeOf) const {
  if (MF.getSubtarget<RISCVSubtarget>().hasStdExtCOrZca())
    return false;
  for (const MachineBasicBlock &MBB : MF)
    for (const MachineInstr &MI : MBB)
      if (sizeOf(MI, SizeOf) % 4)
        return false;
  return true;
}

// The conditional branches the relaxation handles; the compressed ones never
// get here (parityKnown).
static bool isRelaxableBranch(const MachineInstr &MI) {
  switch (MI.getOpcode()) {
  case RISCV::BEQ:
  case RISCV::BNE:
  case RISCV::BLT:
  case RISCV::BGE:
  case RISCV::BLTU:
  case RISCV::BGEU:
    return true;
  default:
    return false;
  }
}

// As BranchRelaxation::fixupConditionalBranch: a conditional branch out of
// reach becomes an inverted branch over a jump to its destination, 4 bytes
// more (a block that ends in a conditional branch and a jump keeps its size
// and gets a new block with a jump after it, 4 bytes too), unless the jump's
// destination is within the conditional branch's reach: then the two swap
// destinations, the inverted branch to the jump's and the jump to the
// branch's, and nothing grows. Distances are measured from the branch, as
// the relaxation does: the terminators after it come before the block's end.
unsigned WindowModel::relaxGrowth(
    const MachineBasicBlock &MBB, uint64_t End,
    const DenseMap<const MachineBasicBlock *, uint64_t> &Start,
    SizeOfFn SizeOf) const {
  uint64_t Tail = 0;
  for (const MachineInstr &MI : MBB.terminators())
    Tail += sizeOf(MI, SizeOf);
  unsigned Grow = 0;
  for (auto It = MBB.getFirstTerminator(), E = MBB.end(); It != E; ++It) {
    uint64_t At = End - Tail;
    Tail -= sizeOf(*It, SizeOf);
    if (!isRelaxableBranch(*It))
      continue;
    auto Reaches = [&](const MachineInstr &Br) {
      int64_t Disp =
          int64_t(Start.lookup(TII->getBranchDestBlock(Br))) - int64_t(At);
      return TII->isBranchOffsetInRange(It->getOpcode(), Disp);
    };
    if (Reaches(*It))
      continue;
    auto Next = skipDebugInstructionsForward(std::next(It), E);
    if (Next != E && Next->isUnconditionalBranch() && Reaches(*Next))
      continue;
    Grow += 4;
  }
  return Grow;
}

// A block keeps the exit state its successors were planned from; an unknown
// exit may become any state. The branch relaxation after the placement turns
// a conditional branch that the inserted writes put out of reach into an
// inverted branch over a jump, 4 bytes more, which shifts every slot after
// it: those are counted too, and the blocks replanned if any grew.
void WindowModel::planParity(
    const MachineFunction &MF,
    const DenseMap<const MachineBasicBlock *, BlockReqs> &Reqs,
    FunctionPlan &FP, SizeOfFn SizeOf, unsigned PrologueWords,
    AloneCostFn AloneOf) const {
  auto &Plans = FP.Plans;
  // Bytes of each block: its instructions, the prologue in the entry block.
  // Size is the code the branch relaxation sees; Slots, the instructions'
  // bytes in the linked code, which set the fetch parity (slotSize).
  DenseMap<const MachineBasicBlock *, unsigned> Size, Slots, Grow;
  for (const MachineBasicBlock &MBB : MF) {
    unsigned B = (&MBB == &MF.front()) ? 4 * PrologueWords : 0;
    unsigned L = 0;
    for (const MachineInstr &MI : MBB) {
      B += sizeOf(MI, SizeOf);
      L += slotSize(MI, SizeOf);
    }
    Size[&MBB] = B;
    Slots[&MBB] = L;
  }
  auto Ops = [&](const MachineBasicBlock &MBB) -> unsigned {
    auto It = Plans.find(&MBB);
    return It == Plans.end() ? 0 : It->second.numOps();
  };
  // Grows the blocks whose branches will not reach with the planned writes
  // in; true if any grew. Like the relaxation, a block never shrinks back.
  auto Relax = [&]() {
    bool Grew = false;
    for (unsigned Round = 0; Round < MaxRelaxRounds; ++Round) {
      DenseMap<const MachineBasicBlock *, uint64_t> Start;
      uint64_t Off = 0;
      for (const MachineBasicBlock &MBB : MF) {
        Off = alignTo(Off, MBB.getAlignment());
        Start[&MBB] = Off;
        Off += Size[&MBB] + 4 * Ops(MBB) + Grow.lookup(&MBB);
      }
      bool Changed = false;
      for (const MachineBasicBlock &MBB : MF) {
        uint64_t End = Start[&MBB] + Size[&MBB] + 4 * Ops(MBB);
        unsigned G = relaxGrowth(MBB, End, Start, SizeOf);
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
  // Replans every block in layout order. A block's writes set the parity of
  // the slots after it, up to the next 8-aligned block: each block is planned
  // from either entry parity for either parity of its write count, and the
  // cheapest chain over the layout is kept. So a block entered at an odd slot
  // (a loop header whose first instruction needs a write) can get its write
  // fused by one more write earlier in the chain, where that is cheaper than
  // the write left alone. The chain sums the blocks' own costs, which the
  // plans already weigh by block frequency (a write alone in a hot block
  // costs more, -riscv-vortex-rwin-parity-hot-freq), not the costs times the
  // frequency: with -riscv-vortex-rwin-parity-tiebreak=false a write in a hot
  // block may trade for one in a cold block. Each block is planned twice, once
  // per entry parity, so this pass takes about twice the planning steps of a
  // per-block replan.
  auto Replan = [&]() {
    SmallVector<const MachineBasicBlock *, 32> Order;
    for (const MachineBasicBlock &MBB : MF)
      Order.push_back(&MBB);
    const unsigned N = Order.size();
    constexpr uint64_t NoChain = ~uint64_t(0);
    // Reach[i][e]: the cheapest chain entering block i at parity e, and
    // Back[i][e] the entry parity and write-count parity of block i - 1 on it.
    // Choice[i][e][d]: block i's plan from parity e with d mod 2 writes.
    std::vector<std::array<uint64_t, 2>> Reach(N + 1, {NoChain, NoChain});
    std::vector<std::array<std::pair<int8_t, int8_t>, 2>> Back(
        N + 1, {std::make_pair(-1, -1), std::make_pair(-1, -1)});
    std::vector<std::array<std::array<Plan, 2>, 2>> Choice(N);
    Reach[0][0] = 0;
    for (unsigned I = 0; I < N; ++I) {
      const MachineBasicBlock &MBB = *Order[I];
      // An 8-aligned block (the function's first) starts at slot 0, after the
      // prologue's words in the entry block.
      if (I == 0 || MBB.getAlignment() >= Align(8)) {
        unsigned A = Reach[I][1] < Reach[I][0];
        unsigned F = (I == 0) ? (PrologueWords & 1) : 0;
        uint64_t C = Reach[I][A];
        auto B = Back[I][A];
        Reach[I] = {NoChain, NoChain};
        Back[I] = {std::make_pair(-1, -1), std::make_pair(-1, -1)};
        Reach[I][F] = C;
        Back[I][F] = B;
      }
      const unsigned Size = ((Slots[&MBB] + Grow.lookup(&MBB)) / 4) & 1;
      auto It = Plans.find(&MBB);
      for (unsigned E = 0; E < 2; ++E) {
        if (Reach[I][E] == NoChain)
          continue;
        auto Relax1 = [&](unsigned D, uint64_t C) {
          unsigned Next = E ^ D ^ Size;
          if (C < Reach[I + 1][Next]) {
            Reach[I + 1][Next] = C;
            Back[I + 1][Next] = {int8_t(E), int8_t(D)};
          }
        };
        if (It == Plans.end()) {
          Relax1(0, Reach[I][E]);
          continue;
        }
        unsigned X = FP.Exit[&MBB];
        const BlockReqs &R = Reqs.find(&MBB)->second;
        SlotParity SP{E, AloneOf ? AloneOf(MBB) : aloneCost()};
        BlockDP DP = runBlockDP(R, FP.Entry[&MBB], SP, SizeOf);
        FP.Steps += planSteps(R.size(), /*Parity=*/true);
        unsigned SzPar = 0;
        for (uint8_t Sz : DP.Sz)
          SzPar ^= Sz;
        for (unsigned D = 0; D < 2; ++D) {
          Plan P = planFromDP(R, DP, X, /*ForceExit=*/X != NS,
                              /*ExitParity=*/E ^ SzPar ^ D);
          if (P.Cost >= Inf || (P.numOps() & 1) != D)
            continue;
          uint64_t C = Reach[I][E] + P.Cost;
          Choice[I][E][D] = std::move(P);
          Relax1(D, C);
        }
      }
    }
    unsigned Par = Reach[N][1] < Reach[N][0];
    assert(Reach[N][Par] != NoChain && "no feasible window placement");
    for (unsigned I = N; I-- > 0;) {
      auto [E, D] = Back[I + 1][Par];
      assert(E >= 0 && "slot parity chain broken");
      const MachineBasicBlock *MBB = Order[I];
      FP.Slot[MBB] = E;
      auto It = Plans.find(MBB);
      if (It != Plans.end())
        It->second = std::move(Choice[I][E][D]);
      Par = E;
    }
  };
  // The relaxation is estimated with the writes of the dataflow's plan, the
  // blocks are replanned for it, and the estimate is redone once with the new
  // writes in (blocks only grow, as in the relaxation). Where the real
  // relaxation still differs (the last replan moved a branch across the edge
  // of its reach), only the fetch parity of the slots after it is off; the
  // windows themselves are replayed after the relaxation.
  Relax();
  Replan();
  if (Relax())
    Replan();
}
