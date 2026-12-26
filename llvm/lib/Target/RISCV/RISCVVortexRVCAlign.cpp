//===-- RISCVVortexRVCAlign.cpp - Keep 32-bit instructions aligned -------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// With compressed instructions the Vortex core fetches 4-byte words. A 32-bit
// instruction at an address of 2 mod 4 spans two words and the fetch has to
// join them, so a single 16-bit instruction leaves every 32-bit instruction
// after it misaligned until the next 16-bit one. The compressor in the
// AsmPrinter shrinks whatever it can, one instruction at a time, and does not
// see this.
//
// This pass chooses which compressible instructions keep their 32-bit
// encoding. Addresses follow the layout, so it walks the function in layout
// order with the offset mod 4 as the state (dynamic programming): a 32-bit
// instruction at offset 2 costs MisalignCost, a compressible instruction kept
// at 32 bits costs 1 (code size), both weighted by the block frequency. The
// chosen instructions are recorded in RISCVMachineFunctionInfo; the size
// estimate and the AsmPrinter honour them.
//
// Branches are compressed by the AsmPrinter as well, and the assembler widens
// a compressed branch whose target turns out to be out of its reach; this pass
// lets one be compressed only when its target is well within reach, and keeps
// the others at 32 bits so that their size is known.
//
// It runs before the last branch relaxation, so the relaxation sees the final
// sizes.
//
//===----------------------------------------------------------------------===//

#include "MCTargetDesc/RISCVBaseInfo.h"
#include "RISCV.h"
#include "RISCVInstrInfo.h"
#include "RISCVMachineFunctionInfo.h"
#include "RISCVSubtarget.h"
#include "llvm/ADT/Statistic.h"
#include "llvm/CodeGen/MachineBlockFrequencyInfo.h"
#include "llvm/CodeGen/MachineFunctionPass.h"
#include "llvm/InitializePasses.h"
#include "llvm/MC/MCInst.h"
#include "llvm/Support/CommandLine.h"
#include <limits>

using namespace llvm;

#define DEBUG_TYPE "riscv-vortex-rvc-align"
#define PASS_NAME "RISC-V Vortex compressed instruction alignment"

STATISTIC(NumKept, "Compressible instructions kept at 32 bits");

static cl::opt<cl::boolOrDefault> RVCAlign(
    "riscv-vortex-align-insts", cl::Hidden,
    cl::desc("Keep 32-bit instructions 4-byte aligned in compressed Vortex "
             "code (default: with register windows)"));

static cl::opt<unsigned> MisalignCost(
    "riscv-vortex-rvc-misalign-cost", cl::init(4), cl::Hidden,
    cl::desc("Cost of a misaligned 32-bit instruction, relative to a "
             "compressible instruction kept at 32 bits"));

// Bytes of slack on a compressed branch's reach for the alignment padding and
// the branch relaxation that come after this pass.
static constexpr int64_t ReachMargin = 32;

bool RISCV::mayAlignVortexRVC() {
  return RVCAlign == cl::BOU_TRUE ||
         (RVCAlign == cl::BOU_UNSET && getVortexMaxRegs() > 32);
}

bool RISCV::useVortexRVCAlign(const RISCVSubtarget &ST) {
  if (!ST.hasStdExtCOrZca() || RVCAlign == cl::BOU_FALSE)
    return false;
  return RVCAlign == cl::BOU_TRUE || getVortexMaxRegs(ST) > 32;
}

bool RISCV::relaxesBranchesLate(const RISCVSubtarget &ST) {
  return getVortexMaxRegs(ST) > 32 || useVortexRVCAlign(ST);
}

namespace {

class RISCVVortexRVCAlign : public MachineFunctionPass {
public:
  static char ID;
  RISCVVortexRVCAlign() : MachineFunctionPass(ID) {}

  bool runOnMachineFunction(MachineFunction &MF) override;
  StringRef getPassName() const override { return PASS_NAME; }
  void getAnalysisUsage(AnalysisUsage &AU) const override {
    AU.addRequired<MachineBlockFrequencyInfoWrapperPass>();
    AU.setPreservesAll();
    MachineFunctionPass::getAnalysisUsage(AU);
  }
};

struct Item {
  MachineInstr *MI = nullptr; // null: an aligned block start
  unsigned Size = 0;          // emitted size, or 4 for a choice
  bool Choice = false;        // 16 or 32 bits
  bool MayCompress = false;   // a choice that may take 16 bits
  double Weight = 0;
  const MachineBasicBlock *Target = nullptr; // a branch's target
  int64_t Reach = 0;                         // its compressed reach
};

} // end anonymous namespace

char RISCVVortexRVCAlign::ID = 0;

INITIALIZE_PASS_BEGIN(RISCVVortexRVCAlign, DEBUG_TYPE, PASS_NAME, false, false)
INITIALIZE_PASS_DEPENDENCY(MachineBlockFrequencyInfoWrapperPass)
INITIALIZE_PASS_END(RISCVVortexRVCAlign, DEBUG_TYPE, PASS_NAME, false, false)

FunctionPass *llvm::createRISCVVortexRVCAlignPass() {
  return new RISCVVortexRVCAlign();
}

// The instruction the AsmPrinter emits for a control transfer that the size
// estimate counts as 32 bits, with a branch target as offset 0, and that
// target. False for anything else.
static bool lowerTransfer(const MachineInstr &MI, MCInst &In,
                          const MachineBasicBlock *&Target) {
  auto Reg = [&](MCRegister R) { In.addOperand(MCOperand::createReg(R)); };
  auto Imm = [&](int64_t V) { In.addOperand(MCOperand::createImm(V)); };
  Target = nullptr;
  switch (MI.getOpcode()) {
  default:
    return false;
  case RISCV::PseudoRET:
    In.setOpcode(RISCV::JALR);
    Reg(RISCV::X0), Reg(RISCV::X1), Imm(0);
    return true;
  case RISCV::PseudoBRIND:
  case RISCV::PseudoBRINDNonX7:
  case RISCV::PseudoBRINDX7:
    if (!MI.getOperand(1).isImm())
      return false;
    In.setOpcode(RISCV::JALR);
    Reg(RISCV::X0), Reg(MI.getOperand(0).getReg());
    Imm(MI.getOperand(1).getImm());
    return true;
  case RISCV::PseudoCALLIndirect:
  case RISCV::PseudoCALLIndirectNonX7:
  case RISCV::PseudoCALLIndirectX7:
    In.setOpcode(RISCV::JALR);
    Reg(RISCV::X1), Reg(MI.getOperand(0).getReg()), Imm(0);
    return true;
  case RISCV::PseudoTAILIndirect:
  case RISCV::PseudoTAILIndirectNonX7:
  case RISCV::PseudoTAILIndirectX7:
    In.setOpcode(RISCV::JALR);
    Reg(RISCV::X0), Reg(MI.getOperand(0).getReg()), Imm(0);
    return true;
  case RISCV::PseudoBR:
    if (!MI.getOperand(0).isMBB())
      return false;
    In.setOpcode(RISCV::JAL);
    Reg(RISCV::X0), Imm(0);
    Target = MI.getOperand(0).getMBB();
    return true;
  case RISCV::JAL:
    if (!MI.getOperand(1).isMBB())
      return false;
    In.setOpcode(RISCV::JAL);
    Reg(MI.getOperand(0).getReg()), Imm(0);
    Target = MI.getOperand(1).getMBB();
    return true;
  case RISCV::BEQ:
  case RISCV::BNE:
    if (!MI.getOperand(2).isMBB())
      return false;
    In.setOpcode(MI.getOpcode());
    Reg(MI.getOperand(0).getReg()), Reg(MI.getOperand(1).getReg()), Imm(0);
    Target = MI.getOperand(2).getMBB();
    return true;
  }
}

// Reach of a compressed branch (bytes either way), 0 for no target.
static int64_t compressedReach(unsigned Opcode) {
  switch (Opcode) {
  case RISCV::C_BEQZ:
  case RISCV::C_BNEZ:
    return 256;
  case RISCV::C_J:
  case RISCV::C_JAL:
    return 2048;
  default:
    return 0;
  }
}

bool RISCVVortexRVCAlign::runOnMachineFunction(MachineFunction &MF) {
  const auto &ST = MF.getSubtarget<RISCVSubtarget>();
  if (!RISCV::useVortexRVCAlign(ST) || skipFunction(MF.getFunction()))
    return false;
  const RISCVInstrInfo *TII = ST.getInstrInfo();
  auto *RVFI = MF.getInfo<RISCVMachineFunctionInfo>();
  const MachineBlockFrequencyInfo &MBFI =
      getAnalysis<MachineBlockFrequencyInfoWrapperPass>().getMBFI();

  // The first instruction is at offset 0 mod 4.
  MF.ensureAlignment(Align(4));

  // Items in layout order, and their offsets with every choice at 32 bits.
  // Compressing only shortens a distance; the margin covers the alignment
  // padding.
  SmallVector<Item, 0> Items;
  SmallVector<uint64_t, 0> Offset;
  DenseMap<const MachineBasicBlock *, uint64_t> BlockOffset;
  uint64_t Off = 0;
  for (MachineBasicBlock &MBB : MF) {
    if (&MBB != &MF.front() && MBB.getAlignment() >= Align(4)) {
      Items.emplace_back();
      Offset.push_back(Off);
      Off = alignTo(Off, MBB.getAlignment());
    }
    BlockOffset[&MBB] = Off;
    double W = MBFI.getBlockFreqRelativeToEntryBlock(&MBB);
    for (MachineInstr &MI : MBB) {
      unsigned Size = TII->getInstSizeInBytes(MI);
      if (!Size)
        continue;
      Item It;
      It.MI = &MI;
      It.Size = Size;
      It.Weight = W;
      MCInst In, Out;
      const MachineBasicBlock *Target;
      if (Size == 2) {
        // the size estimate is exact for anything that is not a transfer
        It.Choice = It.MayCompress = true;
        It.Size = 4;
      } else if (Size == 4 && lowerTransfer(MI, In, Target) &&
                 RISCVRVC::compress(Out, In, ST)) {
        It.Choice = true;
        It.Target = Target;
        It.Reach = Target ? compressedReach(Out.getOpcode()) : 0;
        It.MayCompress = !Target || It.Reach;
      }
      Items.push_back(It);
      Offset.push_back(Off);
      Off += It.Size;
    }
  }
  if (Items.empty())
    return true;
  for (unsigned I = 0, E = Items.size(); I != E; ++I) {
    Item &It = Items[I];
    if (!It.Target || !It.MayCompress)
      continue;
    int64_t D = int64_t(BlockOffset.lookup(It.Target)) - int64_t(Offset[I]);
    It.MayCompress = D >= -It.Reach + ReachMargin &&
                     D <= It.Reach - 2 - ReachMargin;
  }

  // Viterbi over the offset mod 4 (0 or 2). Step I takes state S to
  // From[I][S'] = {S, compressed}.
  constexpr double Inf = std::numeric_limits<double>::infinity();
  const double Mis = MisalignCost;
  struct Step {
    uint8_t Prev[2];
    bool Compressed[2];
  };
  SmallVector<Step, 0> From(Items.size());
  double Cost[2] = {0, Inf};
  for (unsigned I = 0, E = Items.size(); I != E; ++I) {
    const Item &It = Items[I];
    Step &F = From[I];
    double Next[2] = {Inf, Inf};
    auto Relax = [&](unsigned S, unsigned To, double C, bool Compressed) {
      if (Cost[S] + C < Next[To]) {
        Next[To] = Cost[S] + C;
        F.Prev[To] = S;
        F.Compressed[To] = Compressed;
      }
    };
    for (unsigned S = 0; S < 2; ++S) {
      if (Cost[S] == Inf)
        continue;
      if (!It.MI) { // aligned block start
        Relax(S, 0, 0, false);
        continue;
      }
      // a 32-bit instruction at offset 2 mod 4 (several for a sequence)
      double Straddle = S ? Mis * It.Weight * std::max(1u, It.Size / 4) : 0;
      if (It.Choice) {
        // compressing first: a tie keeps the smaller code
        if (It.MayCompress)
          Relax(S, S ^ 1, 0, true);
        Relax(S, S, It.Weight + Straddle, false);
        continue;
      }
      Relax(S, (S * 2 + It.Size) % 4 / 2, Straddle, false);
    }
    Cost[0] = Next[0];
    Cost[1] = Next[1];
  }

  unsigned S = Cost[1] < Cost[0];
  for (unsigned I = Items.size(); I-- > 0;) {
    const Item &It = Items[I];
    bool Compressed = From[I].Compressed[S];
    if (It.Choice && !Compressed) {
      RVFI->keepUncompressed(*It.MI);
      ++NumKept;
    }
    S = From[I].Prev[S];
  }
  return true;
}
