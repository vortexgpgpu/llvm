//===-- RISCVRegisterInfo.cpp - RISC-V Register Information -----*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// This file contains the RISC-V implementation of the TargetRegisterInfo class.
//
//===----------------------------------------------------------------------===//

#include "RISCVRegisterInfo.h"
#include "RISCV.h"
#include "RISCVMachineFunctionInfo.h"
#include "RISCVSubtarget.h"
#include "llvm/ADT/SmallPtrSet.h"
#include "llvm/ADT/SmallSet.h"
#include "llvm/BinaryFormat/Dwarf.h"
#include "llvm/CodeGen/LiveRegMatrix.h"
#include "llvm/CodeGen/MachineFrameInfo.h"
#include "llvm/CodeGen/MachineFunction.h"
#include "llvm/CodeGen/MachineInstrBuilder.h"
#include "llvm/CodeGen/RegisterScavenging.h"
#include "llvm/CodeGen/TargetFrameLowering.h"
#include "llvm/CodeGen/TargetInstrInfo.h"
#include "llvm/IR/Constants.h"
#include "llvm/IR/DebugInfoMetadata.h"
#include "llvm/IR/Module.h"
#include "llvm/Support/ErrorHandling.h"

#define GET_REGINFO_TARGET_DESC
#include "RISCVGenRegisterInfo.inc"

using namespace llvm;

static cl::opt<bool> DisableCostPerUse("riscv-disable-cost-per-use",
                                       cl::init(false), cl::Hidden);
static cl::opt<bool>
    DisableRegAllocHints("riscv-disable-regalloc-hints", cl::Hidden,
                         cl::init(false),
                         cl::desc("Disable two address hints for register "
                                  "allocation"));

// The Vortex register file is banked by the low bits of the register number
// (VX_CFG_NUM_GPR_BANKS, 4 by default), and each bank serves one operand per
// cycle, so two source operands of an instruction in one bank cost the
// operand collector an extra pass.
static cl::opt<unsigned> VortexGPRBanks(
    "riscv-vortex-gpr-banks", cl::Hidden, cl::init(4),
    cl::desc("Register file banks of the Vortex target (register number "
             "modulo the count); allocation keeps the source operands of an "
             "instruction in different banks. 0 or 1 turns this off"));

unsigned RISCVRegisterInfo::getVortexGPRBanks() { return VortexGPRBanks; }

// How much more the Vortex allocation heuristics weigh an operand in a block
// that loops on itself (an innermost loop) than one elsewhere.
static constexpr unsigned VortexSelfLoopWeight = 8;
unsigned RISCVRegisterInfo::vortexBlockWeight(const MachineBasicBlock &MBB) {
  return MBB.isSuccessor(&MBB) ? VortexSelfLoopWeight : 1;
}

static_assert(RISCV::X1 == RISCV::X0 + 1, "Register list not consecutive");
static_assert(RISCV::X31 == RISCV::X0 + 31, "Register list not consecutive");
static_assert(RISCV::F1_H == RISCV::F0_H + 1, "Register list not consecutive");
static_assert(RISCV::F31_H == RISCV::F0_H + 31,
              "Register list not consecutive");
static_assert(RISCV::F1_F == RISCV::F0_F + 1, "Register list not consecutive");
static_assert(RISCV::F31_F == RISCV::F0_F + 31,
              "Register list not consecutive");
static_assert(RISCV::F1_D == RISCV::F0_D + 1, "Register list not consecutive");
static_assert(RISCV::F31_D == RISCV::F0_D + 31,
              "Register list not consecutive");
static_assert(RISCV::V1 == RISCV::V0 + 1, "Register list not consecutive");
static_assert(RISCV::V31 == RISCV::V0 + 31, "Register list not consecutive");

RISCVRegisterInfo::RISCVRegisterInfo(unsigned HwMode)
    : RISCVGenRegisterInfo(RISCV::X1, /*DwarfFlavour*/0, /*EHFlavor*/0,
                           /*PC*/0, HwMode) {}

// Vortex kernel entries (the `__kernel` macro, i.e. `vortex.kernel`-annotated
// functions) are dispatched only by the hardware KMU through the shared
// `__vx_cta_entry` trampoline, which loads the entry into the callee-saved s11,
// calls it once via `jalr`, and then terminates the CTA (`vx_tmc 0`). The
// trampoline never reads any callee-saved register back after the call, so such
// entries need not preserve callee-saved registers — exactly like the GHC
// convention. `ra` is still saved for non-leaf kernels (handled by PEI
// independently of the CSR list), so returns to the trampoline stay correct.
//
// Eliding the s0-s11 / fs0-fs11 prologue/epilogue spills is a substantial win:
// in tile-resident kernels the per-CTA spills would otherwise conflict-evict
// reuse data from the small L1. This convention was lost in the LLVM-20 rebase;
// restoring it here keeps the change localized to the RISC-V backend.
//
// The marker is honored in two forms: the "vortex-kernel" function attribute
// (used by lit tests / any IR producer) and the `vortex.kernel` global
// annotation that Clang emits for the `__kernel` macro. Ordinary functions and
// `vx_spawn` software-loop callbacks are unmarked and keep the standard ABI.
//
// Save list for kernel entries: only the return address (X1/ra). A kernel may
// be non-leaf (call device helpers), so ra must be preserved to return to the
// trampoline; no other callee-saved register is preserved. ra is dropped by
// PEI for leaf kernels automatically (saved only when actually clobbered).
static const MCPhysReg CSR_VortexKernel_SaveList[] = {RISCV::X1, 0};

bool RISCV::isVortexKernelEntry(const Function &F) {
  if (F.hasFnAttribute("vortex-kernel"))
    return true;
  const Module *M = F.getParent();
  if (!M)
    return false;
  const GlobalVariable *GA = M->getGlobalVariable("llvm.global.annotations");
  if (!GA || !GA->hasInitializer())
    return false;
  const auto *CA = dyn_cast<ConstantArray>(GA->getInitializer());
  if (!CA)
    return false;
  for (const Value *Op : CA->operands()) {
    const auto *CS = dyn_cast<ConstantStruct>(Op);
    if (!CS || CS->getNumOperands() < 2)
      continue;
    if (CS->getOperand(0)->stripPointerCasts() != &F)
      continue;
    const auto *StrGV =
        dyn_cast<GlobalVariable>(CS->getOperand(1)->stripPointerCasts());
    if (!StrGV || !StrGV->hasInitializer())
      continue;
    const auto *Str = dyn_cast<ConstantDataArray>(StrGV->getInitializer());
    if (Str && Str->isCString() && Str->getAsCString() == "vortex.kernel")
      return true;
  }
  return false;
}

const MCPhysReg *
RISCVRegisterInfo::getIPRACSRegs(const MachineFunction *MF) const {
  return CSR_IPRA_SaveList;
}

// Registers that a call to MF clobbers without an instruction of MF defining
// them, so interprocedural register allocation must not report them preserved:
// the register a direct tail call (PseudoTAIL) expands through while encoding,
// and, where the machine outliner may outline from MF, t0, which links the
// calls it inserts after the clobbers are collected, plus the tail-call
// register for the tail calls it may insert (under IPRA it outlines from no
// other function).
//
// Where a branch relaxation runs again after the clobbers are collected
// (RISCV::relaxesBranchesLate), a function large enough that a jump may then
// fall out of reach (it has a branch relaxation scratch slot, see
// RISCVFrameLowering::processFunctionBeforeFrameFinalized) may get an indirect
// jump through any register of x0..x31 the scavenger finds free: all of them
// but x0, sp, gp, tp and ra (which is live wherever it is not saved) are
// clobbered. A saved callee-saved register among them is reported too, which
// costs its callers only in such a function.
ArrayRef<MCPhysReg>
RISCVRegisterInfo::getIntraCallClobberedRegs(const MachineFunction *MF) const {
  static const MCPhysReg X5X6[] = {RISCV::X5, RISCV::X6};
  static const MCPhysReg X5X7[] = {RISCV::X5, RISCV::X7};
  static const MCPhysReg LateScratch[] = {
      RISCV::X5,  RISCV::X6,  RISCV::X7,  RISCV::X8,  RISCV::X9,  RISCV::X10,
      RISCV::X11, RISCV::X12, RISCV::X13, RISCV::X14, RISCV::X15, RISCV::X16,
      RISCV::X17, RISCV::X18, RISCV::X19, RISCV::X20, RISCV::X21, RISCV::X22,
      RISCV::X23, RISCV::X24, RISCV::X25, RISCV::X26, RISCV::X27, RISCV::X28,
      RISCV::X29, RISCV::X30, RISCV::X31};
  const auto &STI = MF->getSubtarget<RISCVSubtarget>();
  if (RISCV::relaxesBranchesLate(STI) &&
      MF->getInfo<RISCVMachineFunctionInfo>()
              ->getBranchRelaxationScratchFrameIndex() != -1)
    return LateScratch;
  ArrayRef<MCPhysReg> Regs =
      RISCVII::getTailExpandUseRegNo(STI.getFeatureBits()) == RISCV::X7
          ? ArrayRef<MCPhysReg>(X5X7)
          : ArrayRef<MCPhysReg>(X5X6);
  if (RISCVInstrInfo::outlinesFromByDefault(*MF))
    return Regs;
  bool HasTailCall = any_of(*MF, [](const MachineBasicBlock &MBB) {
    return any_of(MBB.terminators(), [](const MachineInstr &MI) {
      return MI.getOpcode() == RISCV::PseudoTAIL;
    });
  });
  return HasTailCall ? Regs.drop_front() : ArrayRef<MCPhysReg>();
}

const MCPhysReg *
RISCVRegisterInfo::getCalleeSavedRegs(const MachineFunction *MF) const {
  auto &Subtarget = MF->getSubtarget<RISCVSubtarget>();
  if (MF->getFunction().getCallingConv() == CallingConv::GHC)
    return CSR_NoRegs_SaveList;
  if (RISCV::isVortexKernelEntry(MF->getFunction()))
    return CSR_VortexKernel_SaveList;
  if (MF->getFunction().hasFnAttribute("interrupt")) {
    if (Subtarget.hasStdExtD())
      return CSR_XLEN_F64_Interrupt_SaveList;
    if (Subtarget.hasStdExtF())
      return Subtarget.hasStdExtE() ? CSR_XLEN_F32_Interrupt_RVE_SaveList
                                    : CSR_XLEN_F32_Interrupt_SaveList;
    return Subtarget.hasStdExtE() ? CSR_Interrupt_RVE_SaveList
                                  : CSR_Interrupt_SaveList;
  }

  bool HasVectorCSR =
      MF->getFunction().getCallingConv() == CallingConv::RISCV_VectorCall &&
      Subtarget.hasVInstructions();

  switch (Subtarget.getTargetABI()) {
  default:
    llvm_unreachable("Unrecognized ABI");
  case RISCVABI::ABI_ILP32E:
  case RISCVABI::ABI_LP64E:
    return CSR_ILP32E_LP64E_SaveList;
  case RISCVABI::ABI_ILP32:
  case RISCVABI::ABI_LP64:
    if (HasVectorCSR)
      return CSR_ILP32_LP64_V_SaveList;
    return CSR_ILP32_LP64_SaveList;
  case RISCVABI::ABI_ILP32F:
  case RISCVABI::ABI_LP64F:
    if (HasVectorCSR)
      return CSR_ILP32F_LP64F_V_SaveList;
    return CSR_ILP32F_LP64F_SaveList;
  case RISCVABI::ABI_ILP32D:
  case RISCVABI::ABI_LP64D:
    if (HasVectorCSR)
      return CSR_ILP32D_LP64D_V_SaveList;
    return CSR_ILP32D_LP64D_SaveList;
  }
}

static cl::opt<unsigned> VortexMaxRegs(
    "riscv-vortex-max-regs", cl::Hidden, cl::init(32),
    cl::desc("Registers per thread reachable through Vortex register "
             "windows (32, 64, 128 or 256)"));

static cl::opt<unsigned> VortexRwinMode(
    "riscv-vortex-rwin-mode", cl::Hidden, cl::init(0),
    cl::desc("How instructions reach registers above x31: 0 = sticky windows "
             "(vx_rwin), 1 = a prefix on each instruction that needs one, "
             "2 = a prefix on every instruction (the last two model 64-bit "
             "encodings for comparison)"));

unsigned RISCV::getVortexRwinMode() { return VortexRwinMode; }

static cl::opt<bool> VortexWindowSched(
    "riscv-vortex-window-sched", cl::Hidden, cl::init(true),
    cl::desc("Window-friendly pre-RA scheduling for register windows"));
// Off by default: on softmax, epilogue and FFT kernels plain low-first
// allocation needed as few or fewer window switches and cycles.
static cl::opt<bool> VortexWindowHints(
    "riscv-vortex-window-hints", cl::Hidden, cl::init(false),
    cl::desc("Block-choosing allocation order and hints for register windows"));

bool RISCV::useVortexWindowHeuristics(const MCSubtargetInfo &STI) {
  return getVortexMaxRegs(STI) > 32 && getVortexRwinMode() == 0;
}
// The level-order scheduler also cuts spills in register-rich code, so it
// serves every encoding, not only sticky windows.
bool RISCV::useVortexWindowSched(const MCSubtargetInfo &STI) {
  return getVortexMaxRegs(STI) > 32 && VortexWindowSched;
}
bool RISCV::useVortexWindowHints(const MCSubtargetInfo &STI) {
  return useVortexWindowHeuristics(STI) && VortexWindowHints;
}

// With register windows, vector values take the GPR register tuples of every
// window: integer vectors, and Zfinx f32 vectors, which are then legal in the
// groups (that is what selects group values and the group forms of the wide
// accesses). Without windows the tuples above x31 are reserved with their
// registers.
bool RISCV::useVortexRegTuples(const MCSubtargetInfo &STI) {
  return getVortexMaxRegs(STI) > 32;
}

unsigned RISCV::getVortexMaxRegs() {
  unsigned N = VortexMaxRegs;
  if (N != 32 && N != 64 && N != 128 && N != 256)
    report_fatal_error("-riscv-vortex-max-regs must be 32, 64, 128 or 256");
  return N;
}

// The windows are a Vortex extension: other RISC-V targets keep x0..x31.
unsigned RISCV::getVortexMaxRegs(const MCSubtargetInfo &STI) {
  return STI.hasFeature(RISCV::FeatureVendorXVortex) ? getVortexMaxRegs() : 32;
}

BitVector RISCVRegisterInfo::getReservedRegs(const MachineFunction &MF) const {
  const RISCVFrameLowering *TFI = getFrameLowering(MF);
  BitVector Reserved(getNumRegs());
  auto &Subtarget = MF.getSubtarget<RISCVSubtarget>();

  for (size_t Reg = 0; Reg < getNumRegs(); Reg++) {
    // Mark any GPRs requested to be reserved as such
    if (Subtarget.isRegisterReservedByUser(Reg))
      markSuperRegs(Reserved, Reg);

    // Mark all the registers defined as constant in TableGen as reserved.
    if (isConstantPhysReg(Reg))
      markSuperRegs(Reserved, Reg);
  }

  // Use markSuperRegs to ensure any register aliases are also reserved
  markSuperRegs(Reserved, RISCV::X2_H); // sp
  markSuperRegs(Reserved, RISCV::X3_H); // gp
  markSuperRegs(Reserved, RISCV::X4_H); // tp
  if (TFI->hasFP(MF))
    markSuperRegs(Reserved, RISCV::X8_H); // fp
  // Reserve the base register if we need to realign the stack and allocate
  // variable-sized objects at runtime.
  if (TFI->hasBP(MF))
    markSuperRegs(Reserved, RISCVABI::getBPReg()); // bp

  // Additionally reserve dummy register used to form the register pair
  // beginning with 'x0' for instructions that take register pairs.
  markSuperRegs(Reserved, RISCV::DUMMY_REG_PAIR_WITH_X0);

  // x32 and up only exist with Vortex register windows.
  unsigned MaxRegs = RISCV::getVortexMaxRegs(Subtarget);
  for (MCPhysReg Reg : RISCV::GPRF16RegClass)
    if (getEncodingValue(Reg) >= MaxRegs)
      markSuperRegs(Reserved, Reg);

  // There are only 16 GPRs for RVE.
  if (Subtarget.hasStdExtE())
    for (MCPhysReg Reg = RISCV::X16_H; Reg <= RISCV::X31_H; Reg++)
      markSuperRegs(Reserved, Reg);

  // V registers for code generation. We handle them manually.
  markSuperRegs(Reserved, RISCV::VL);
  markSuperRegs(Reserved, RISCV::VTYPE);
  markSuperRegs(Reserved, RISCV::VXSAT);
  markSuperRegs(Reserved, RISCV::VXRM);

  // Floating point environment registers.
  markSuperRegs(Reserved, RISCV::FRM);
  markSuperRegs(Reserved, RISCV::FFLAGS);

  // SiFive VCIX state registers.
  markSuperRegs(Reserved, RISCV::SF_VCIX_STATE);

  if (MF.getFunction().getCallingConv() == CallingConv::GRAAL) {
    if (Subtarget.hasStdExtE())
      report_fatal_error("Graal reserved registers do not exist in RVE");
    markSuperRegs(Reserved, RISCV::X23_H);
    markSuperRegs(Reserved, RISCV::X27_H);
  }

  // Shadow stack pointer.
  markSuperRegs(Reserved, RISCV::SSP);

  assert(checkAllSuperRegsMarked(Reserved));
  return Reserved;
}

bool RISCVRegisterInfo::isAsmClobberable(const MachineFunction &MF,
                                         MCRegister PhysReg) const {
  return !MF.getSubtarget().isRegisterReservedByUser(PhysReg);
}

const uint32_t *RISCVRegisterInfo::getNoPreservedMask() const {
  return CSR_NoRegs_RegMask;
}

void RISCVRegisterInfo::adjustReg(MachineBasicBlock &MBB,
                                  MachineBasicBlock::iterator II,
                                  const DebugLoc &DL, Register DestReg,
                                  Register SrcReg, StackOffset Offset,
                                  MachineInstr::MIFlag Flag,
                                  MaybeAlign RequiredAlign) const {

  if (DestReg == SrcReg && !Offset.getFixed() && !Offset.getScalable())
    return;

  MachineFunction &MF = *MBB.getParent();
  MachineRegisterInfo &MRI = MF.getRegInfo();
  const RISCVSubtarget &ST = MF.getSubtarget<RISCVSubtarget>();
  const RISCVInstrInfo *TII = ST.getInstrInfo();

  // Optimize compile time offset case
  if (Offset.getScalable()) {
    if (auto VLEN = ST.getRealVLen()) {
      // 1. Multiply the number of v-slots by the (constant) length of register
      const int64_t VLENB = *VLEN / 8;
      assert(Offset.getScalable() % (RISCV::RVVBitsPerBlock / 8) == 0 &&
             "Reserve the stack by the multiple of one vector size.");
      const int64_t NumOfVReg = Offset.getScalable() / 8;
      const int64_t FixedOffset = NumOfVReg * VLENB;
      if (!isInt<32>(FixedOffset)) {
        report_fatal_error(
            "Frame size outside of the signed 32-bit range not supported");
      }
      Offset = StackOffset::getFixed(FixedOffset + Offset.getFixed());
    }
  }

  bool KillSrcReg = false;

  if (Offset.getScalable()) {
    unsigned ScalableAdjOpc = RISCV::ADD;
    int64_t ScalableValue = Offset.getScalable();
    if (ScalableValue < 0) {
      ScalableValue = -ScalableValue;
      ScalableAdjOpc = RISCV::SUB;
    }
    // Get vlenb and multiply vlen with the number of vector registers.
    Register ScratchReg = DestReg;
    if (DestReg == SrcReg)
      ScratchReg = MRI.createVirtualRegister(&RISCV::GPRRegClass);

    assert(ScalableValue > 0 && "There is no need to get VLEN scaled value.");
    assert(ScalableValue % (RISCV::RVVBitsPerBlock / 8) == 0 &&
           "Reserve the stack by the multiple of one vector size.");
    assert(isInt<32>(ScalableValue / (RISCV::RVVBitsPerBlock / 8)) &&
           "Expect the number of vector registers within 32-bits.");
    uint32_t NumOfVReg = ScalableValue / (RISCV::RVVBitsPerBlock / 8);
    BuildMI(MBB, II, DL, TII->get(RISCV::PseudoReadVLENB), ScratchReg)
        .setMIFlag(Flag);

    if (ScalableAdjOpc == RISCV::ADD && ST.hasStdExtZba() &&
        (NumOfVReg == 2 || NumOfVReg == 4 || NumOfVReg == 8)) {
      unsigned Opc = NumOfVReg == 2 ? RISCV::SH1ADD :
        (NumOfVReg == 4 ? RISCV::SH2ADD : RISCV::SH3ADD);
      BuildMI(MBB, II, DL, TII->get(Opc), DestReg)
          .addReg(ScratchReg, RegState::Kill).addReg(SrcReg)
          .setMIFlag(Flag);
    } else {
      TII->mulImm(MF, MBB, II, DL, ScratchReg, NumOfVReg, Flag);
      BuildMI(MBB, II, DL, TII->get(ScalableAdjOpc), DestReg)
          .addReg(SrcReg).addReg(ScratchReg, RegState::Kill)
          .setMIFlag(Flag);
    }
    SrcReg = DestReg;
    KillSrcReg = true;
  }

  int64_t Val = Offset.getFixed();
  if (DestReg == SrcReg && Val == 0)
    return;

  const uint64_t Align = RequiredAlign.valueOrOne().value();

  if (isInt<12>(Val)) {
    BuildMI(MBB, II, DL, TII->get(RISCV::ADDI), DestReg)
        .addReg(SrcReg, getKillRegState(KillSrcReg))
        .addImm(Val)
        .setMIFlag(Flag);
    return;
  }

  // Try to split the offset across two ADDIs. We need to keep the intermediate
  // result aligned after each ADDI.  We need to determine the maximum value we
  // can put in each ADDI. In the negative direction, we can use -2048 which is
  // always sufficiently aligned. In the positive direction, we need to find the
  // largest 12-bit immediate that is aligned.  Exclude -4096 since it can be
  // created with LUI.
  assert(Align < 2048 && "Required alignment too large");
  int64_t MaxPosAdjStep = 2048 - Align;
  if (Val > -4096 && Val <= (2 * MaxPosAdjStep)) {
    int64_t FirstAdj = Val < 0 ? -2048 : MaxPosAdjStep;
    Val -= FirstAdj;
    BuildMI(MBB, II, DL, TII->get(RISCV::ADDI), DestReg)
        .addReg(SrcReg, getKillRegState(KillSrcReg))
        .addImm(FirstAdj)
        .setMIFlag(Flag);
    BuildMI(MBB, II, DL, TII->get(RISCV::ADDI), DestReg)
        .addReg(DestReg, RegState::Kill)
        .addImm(Val)
        .setMIFlag(Flag);
    return;
  }

  // Use shNadd if doing so lets us materialize a 12 bit immediate with a single
  // instruction.  This saves 1 instruction over the full lui/addi+add fallback
  // path.  We avoid anything which can be done with a single lui as it might
  // be compressible.  Note that the sh1add case is fully covered by the 2x addi
  // case just above and is thus ommitted.
  if (ST.hasStdExtZba() && (Val & 0xFFF) != 0) {
    unsigned Opc = 0;
    if (isShiftedInt<12, 3>(Val)) {
      Opc = RISCV::SH3ADD;
      Val = Val >> 3;
    } else if (isShiftedInt<12, 2>(Val)) {
      Opc = RISCV::SH2ADD;
      Val = Val >> 2;
    }
    if (Opc) {
      Register ScratchReg = MRI.createVirtualRegister(&RISCV::GPRRegClass);
      TII->movImm(MBB, II, DL, ScratchReg, Val, Flag);
      BuildMI(MBB, II, DL, TII->get(Opc), DestReg)
          .addReg(ScratchReg, RegState::Kill)
          .addReg(SrcReg, getKillRegState(KillSrcReg))
          .setMIFlag(Flag);
      return;
    }
  }

  unsigned Opc = RISCV::ADD;
  if (Val < 0) {
    Val = -Val;
    Opc = RISCV::SUB;
  }

  Register ScratchReg = MRI.createVirtualRegister(&RISCV::GPRRegClass);
  TII->movImm(MBB, II, DL, ScratchReg, Val, Flag);
  BuildMI(MBB, II, DL, TII->get(Opc), DestReg)
      .addReg(SrcReg, getKillRegState(KillSrcReg))
      .addReg(ScratchReg, RegState::Kill)
      .setMIFlag(Flag);
}

// Split a VSPILLx_Mx pseudo into multiple whole register stores separated by
// LMUL*VLENB bytes.
void RISCVRegisterInfo::lowerVSPILL(MachineBasicBlock::iterator II) const {
  DebugLoc DL = II->getDebugLoc();
  MachineBasicBlock &MBB = *II->getParent();
  MachineFunction &MF = *MBB.getParent();
  MachineRegisterInfo &MRI = MF.getRegInfo();
  const RISCVSubtarget &STI = MF.getSubtarget<RISCVSubtarget>();
  const TargetInstrInfo *TII = STI.getInstrInfo();
  const TargetRegisterInfo *TRI = STI.getRegisterInfo();

  auto ZvlssegInfo = RISCV::isRVVSpillForZvlsseg(II->getOpcode());
  unsigned NF = ZvlssegInfo->first;
  unsigned LMUL = ZvlssegInfo->second;
  assert(NF * LMUL <= 8 && "Invalid NF/LMUL combinations.");
  unsigned Opcode, SubRegIdx;
  switch (LMUL) {
  default:
    llvm_unreachable("LMUL must be 1, 2, or 4.");
  case 1:
    Opcode = RISCV::VS1R_V;
    SubRegIdx = RISCV::sub_vrm1_0;
    break;
  case 2:
    Opcode = RISCV::VS2R_V;
    SubRegIdx = RISCV::sub_vrm2_0;
    break;
  case 4:
    Opcode = RISCV::VS4R_V;
    SubRegIdx = RISCV::sub_vrm4_0;
    break;
  }
  static_assert(RISCV::sub_vrm1_7 == RISCV::sub_vrm1_0 + 7,
                "Unexpected subreg numbering");
  static_assert(RISCV::sub_vrm2_3 == RISCV::sub_vrm2_0 + 3,
                "Unexpected subreg numbering");
  static_assert(RISCV::sub_vrm4_1 == RISCV::sub_vrm4_0 + 1,
                "Unexpected subreg numbering");

  Register VL = MRI.createVirtualRegister(&RISCV::GPRRegClass);
  // Optimize for constant VLEN.
  if (auto VLEN = STI.getRealVLen()) {
    const int64_t VLENB = *VLEN / 8;
    int64_t Offset = VLENB * LMUL;
    STI.getInstrInfo()->movImm(MBB, II, DL, VL, Offset);
  } else {
    BuildMI(MBB, II, DL, TII->get(RISCV::PseudoReadVLENB), VL);
    uint32_t ShiftAmount = Log2_32(LMUL);
    if (ShiftAmount != 0)
      BuildMI(MBB, II, DL, TII->get(RISCV::SLLI), VL)
          .addReg(VL)
          .addImm(ShiftAmount);
  }

  Register SrcReg = II->getOperand(0).getReg();
  Register Base = II->getOperand(1).getReg();
  bool IsBaseKill = II->getOperand(1).isKill();
  Register NewBase = MRI.createVirtualRegister(&RISCV::GPRRegClass);
  for (unsigned I = 0; I < NF; ++I) {
    // Adding implicit-use of super register to describe we are using part of
    // super register, that prevents machine verifier complaining when part of
    // subreg is undef, see comment in MachineVerifier::checkLiveness for more
    // detail.
    BuildMI(MBB, II, DL, TII->get(Opcode))
        .addReg(TRI->getSubReg(SrcReg, SubRegIdx + I))
        .addReg(Base, getKillRegState(I == NF - 1))
        .addMemOperand(*(II->memoperands_begin()))
        .addReg(SrcReg, RegState::Implicit);
    if (I != NF - 1)
      BuildMI(MBB, II, DL, TII->get(RISCV::ADD), NewBase)
          .addReg(Base, getKillRegState(I != 0 || IsBaseKill))
          .addReg(VL, getKillRegState(I == NF - 2));
    Base = NewBase;
  }
  II->eraseFromParent();
}

// Split a VSPILLx_Mx pseudo into multiple whole register loads separated by
// LMUL*VLENB bytes.
void RISCVRegisterInfo::lowerVRELOAD(MachineBasicBlock::iterator II) const {
  DebugLoc DL = II->getDebugLoc();
  MachineBasicBlock &MBB = *II->getParent();
  MachineFunction &MF = *MBB.getParent();
  MachineRegisterInfo &MRI = MF.getRegInfo();
  const RISCVSubtarget &STI = MF.getSubtarget<RISCVSubtarget>();
  const TargetInstrInfo *TII = STI.getInstrInfo();
  const TargetRegisterInfo *TRI = STI.getRegisterInfo();

  auto ZvlssegInfo = RISCV::isRVVSpillForZvlsseg(II->getOpcode());
  unsigned NF = ZvlssegInfo->first;
  unsigned LMUL = ZvlssegInfo->second;
  assert(NF * LMUL <= 8 && "Invalid NF/LMUL combinations.");
  unsigned Opcode, SubRegIdx;
  switch (LMUL) {
  default:
    llvm_unreachable("LMUL must be 1, 2, or 4.");
  case 1:
    Opcode = RISCV::VL1RE8_V;
    SubRegIdx = RISCV::sub_vrm1_0;
    break;
  case 2:
    Opcode = RISCV::VL2RE8_V;
    SubRegIdx = RISCV::sub_vrm2_0;
    break;
  case 4:
    Opcode = RISCV::VL4RE8_V;
    SubRegIdx = RISCV::sub_vrm4_0;
    break;
  }
  static_assert(RISCV::sub_vrm1_7 == RISCV::sub_vrm1_0 + 7,
                "Unexpected subreg numbering");
  static_assert(RISCV::sub_vrm2_3 == RISCV::sub_vrm2_0 + 3,
                "Unexpected subreg numbering");
  static_assert(RISCV::sub_vrm4_1 == RISCV::sub_vrm4_0 + 1,
                "Unexpected subreg numbering");

  Register VL = MRI.createVirtualRegister(&RISCV::GPRRegClass);
  // Optimize for constant VLEN.
  if (auto VLEN = STI.getRealVLen()) {
    const int64_t VLENB = *VLEN / 8;
    int64_t Offset = VLENB * LMUL;
    STI.getInstrInfo()->movImm(MBB, II, DL, VL, Offset);
  } else {
    BuildMI(MBB, II, DL, TII->get(RISCV::PseudoReadVLENB), VL);
    uint32_t ShiftAmount = Log2_32(LMUL);
    if (ShiftAmount != 0)
      BuildMI(MBB, II, DL, TII->get(RISCV::SLLI), VL)
          .addReg(VL)
          .addImm(ShiftAmount);
  }

  Register DestReg = II->getOperand(0).getReg();
  Register Base = II->getOperand(1).getReg();
  bool IsBaseKill = II->getOperand(1).isKill();
  Register NewBase = MRI.createVirtualRegister(&RISCV::GPRRegClass);
  for (unsigned I = 0; I < NF; ++I) {
    BuildMI(MBB, II, DL, TII->get(Opcode),
            TRI->getSubReg(DestReg, SubRegIdx + I))
        .addReg(Base, getKillRegState(I == NF - 1))
        .addMemOperand(*(II->memoperands_begin()));
    if (I != NF - 1)
      BuildMI(MBB, II, DL, TII->get(RISCV::ADD), NewBase)
          .addReg(Base, getKillRegState(I != 0 || IsBaseKill))
          .addReg(VL, getKillRegState(I == NF - 2));
    Base = NewBase;
  }
  II->eraseFromParent();
}

bool RISCVRegisterInfo::eliminateFrameIndex(MachineBasicBlock::iterator II,
                                            int SPAdj, unsigned FIOperandNum,
                                            RegScavenger *RS) const {
  assert(SPAdj == 0 && "Unexpected non-zero SPAdj value");

  MachineInstr &MI = *II;
  MachineFunction &MF = *MI.getParent()->getParent();
  MachineRegisterInfo &MRI = MF.getRegInfo();
  DebugLoc DL = MI.getDebugLoc();

  int FrameIndex = MI.getOperand(FIOperandNum).getIndex();
  Register FrameReg;
  StackOffset Offset =
      getFrameLowering(MF)->getFrameIndexReference(MF, FrameIndex, FrameReg);
  bool IsRVVSpill = RISCV::isRVVSpill(MI);
  if (!IsRVVSpill)
    Offset += StackOffset::getFixed(MI.getOperand(FIOperandNum + 1).getImm());

  if (!isInt<32>(Offset.getFixed())) {
    report_fatal_error(
        "Frame offsets outside of the signed 32-bit range not supported");
  }

  if (!IsRVVSpill) {
    int64_t Val = Offset.getFixed();
    int64_t Lo12 = SignExtend64<12>(Val);
    unsigned Opc = MI.getOpcode();
    if (Opc == RISCV::ADDI && !isInt<12>(Val)) {
      // We chose to emit the canonical immediate sequence rather than folding
      // the offset into the using add under the theory that doing so doesn't
      // save dynamic instruction count and some target may fuse the canonical
      // 32 bit immediate sequence.  We still need to clear the portion of the
      // offset encoded in the immediate.
      MI.getOperand(FIOperandNum + 1).ChangeToImmediate(0);
    } else if ((Opc == RISCV::PREFETCH_I || Opc == RISCV::PREFETCH_R ||
                Opc == RISCV::PREFETCH_W) &&
               (Lo12 & 0b11111) != 0) {
      // Prefetch instructions require the offset to be 32 byte aligned.
      MI.getOperand(FIOperandNum + 1).ChangeToImmediate(0);
    } else if (unsigned OffsetAlign = RISCV::getVXWideOffsetAlign(Opc);
               OffsetAlign && Lo12 % OffsetAlign) {
      // XVortex wide accesses take only a multiple of their size.
      MI.getOperand(FIOperandNum + 1).ChangeToImmediate(0);
    } else if ((Opc == RISCV::PseudoRV32ZdinxLD ||
                Opc == RISCV::PseudoRV32ZdinxSD) &&
               Lo12 >= 2044) {
      // This instruction will be split into 2 instructions. The second
      // instruction will add 4 to the immediate. If that would overflow 12
      // bits, we can't fold the offset.
      MI.getOperand(FIOperandNum + 1).ChangeToImmediate(0);
    } else if (auto Group = RISCV::getVXGroupSpillInfo(
                   Opc, MF.getSubtarget<RISCVSubtarget>().is64Bit());
               Group && !isInt<12>(Lo12 + (Group->SubRegs.size() - 1) *
                                              Group->ElemBytes)) {
      // An XVortex group spill becomes one access per register, the last at
      // the immediate plus the group size minus one element.
      MI.getOperand(FIOperandNum + 1).ChangeToImmediate(0);
    } else {
      // We can encode an add with 12 bit signed immediate in the immediate
      // operand of our user instruction.  As a result, the remaining
      // offset can by construction, at worst, a LUI and a ADD.
      MI.getOperand(FIOperandNum + 1).ChangeToImmediate(Lo12);
      Offset = StackOffset::get((uint64_t)Val - (uint64_t)Lo12,
                                Offset.getScalable());
    }
  }

  if (Offset.getScalable() || Offset.getFixed()) {
    Register DestReg;
    if (MI.getOpcode() == RISCV::ADDI)
      DestReg = MI.getOperand(0).getReg();
    else
      DestReg = MRI.createVirtualRegister(&RISCV::GPRRegClass);
    adjustReg(*II->getParent(), II, DL, DestReg, FrameReg, Offset,
              MachineInstr::NoFlags, std::nullopt);
    MI.getOperand(FIOperandNum).ChangeToRegister(DestReg, /*IsDef*/false,
                                                 /*IsImp*/false,
                                                 /*IsKill*/true);
  } else {
    MI.getOperand(FIOperandNum).ChangeToRegister(FrameReg, /*IsDef*/false,
                                                 /*IsImp*/false,
                                                 /*IsKill*/false);
  }

  // If after materializing the adjustment, we have a pointless ADDI, remove it
  if (MI.getOpcode() == RISCV::ADDI &&
      MI.getOperand(0).getReg() == MI.getOperand(1).getReg() &&
      MI.getOperand(2).getImm() == 0) {
    MI.eraseFromParent();
    return true;
  }

  // Handle spill/fill of synthetic register classes for segment operations to
  // ensure correctness in the edge case one gets spilled. There are many
  // possible optimizations here, but given the extreme rarity of such spills,
  // we prefer simplicity of implementation for now.
  switch (MI.getOpcode()) {
  case RISCV::PseudoVSPILL2_M1:
  case RISCV::PseudoVSPILL2_M2:
  case RISCV::PseudoVSPILL2_M4:
  case RISCV::PseudoVSPILL3_M1:
  case RISCV::PseudoVSPILL3_M2:
  case RISCV::PseudoVSPILL4_M1:
  case RISCV::PseudoVSPILL4_M2:
  case RISCV::PseudoVSPILL5_M1:
  case RISCV::PseudoVSPILL6_M1:
  case RISCV::PseudoVSPILL7_M1:
  case RISCV::PseudoVSPILL8_M1:
    lowerVSPILL(II);
    return true;
  case RISCV::PseudoVRELOAD2_M1:
  case RISCV::PseudoVRELOAD2_M2:
  case RISCV::PseudoVRELOAD2_M4:
  case RISCV::PseudoVRELOAD3_M1:
  case RISCV::PseudoVRELOAD3_M2:
  case RISCV::PseudoVRELOAD4_M1:
  case RISCV::PseudoVRELOAD4_M2:
  case RISCV::PseudoVRELOAD5_M1:
  case RISCV::PseudoVRELOAD6_M1:
  case RISCV::PseudoVRELOAD7_M1:
  case RISCV::PseudoVRELOAD8_M1:
    lowerVRELOAD(II);
    return true;
  }

  return false;
}

bool RISCVRegisterInfo::requiresVirtualBaseRegisters(
    const MachineFunction &MF) const {
  return true;
}

// Returns true if the instruction's frame index reference would be better
// served by a base register other than FP or SP.
// Used by LocalStackSlotAllocation pass to determine which frame index
// references it should create new base registers for.
bool RISCVRegisterInfo::needsFrameBaseReg(MachineInstr *MI,
                                          int64_t Offset) const {
  unsigned FIOperandNum = 0;
  for (; !MI->getOperand(FIOperandNum).isFI(); FIOperandNum++)
    assert(FIOperandNum < MI->getNumOperands() &&
           "Instr doesn't have FrameIndex operand");

  // For RISC-V, The machine instructions that include a FrameIndex operand
  // are load/store, ADDI instructions.
  unsigned MIFrm = RISCVII::getFormat(MI->getDesc().TSFlags);
  if (MIFrm != RISCVII::InstFormatI && MIFrm != RISCVII::InstFormatS)
    return false;
  // We only generate virtual base registers for loads and stores, so
  // return false for everything else.
  if (!MI->mayLoad() && !MI->mayStore())
    return false;

  // Only the range is tested against these estimated SP/FP offsets. The
  // XVortex wide multiple rule is left to isFrameOffsetLegal on the exact
  // offsets from a shared base: eliminateFrameIndex already moves an SP/FP
  // offset that breaks it into an ADDI.
  int64_t InstrOffset = getFrameIndexInstrOffset(MI, FIOperandNum);

  const MachineFunction &MF = *MI->getMF();
  const MachineFrameInfo &MFI = MF.getFrameInfo();
  const RISCVFrameLowering *TFI = getFrameLowering(MF);
  const MachineRegisterInfo &MRI = MF.getRegInfo();

  if (TFI->hasFP(MF) && !shouldRealignStack(MF)) {
    auto &Subtarget = MF.getSubtarget<RISCVSubtarget>();
    // Estimate the stack size used to store callee saved registers(
    // excludes reserved registers).
    unsigned CalleeSavedSize = 0;
    for (const MCPhysReg *R = MRI.getCalleeSavedRegs(); MCPhysReg Reg = *R;
         ++R) {
      if (Subtarget.isRegisterReservedByUser(Reg))
        continue;

      if (RISCV::GPRRegClass.contains(Reg))
        CalleeSavedSize += getSpillSize(RISCV::GPRRegClass);
      else if (RISCV::FPR64RegClass.contains(Reg))
        CalleeSavedSize += getSpillSize(RISCV::FPR64RegClass);
      else if (RISCV::FPR32RegClass.contains(Reg))
        CalleeSavedSize += getSpillSize(RISCV::FPR32RegClass);
      // Ignore vector registers.
    }

    int64_t MaxFPOffset = Offset - CalleeSavedSize;
    return !isInt<12>(MaxFPOffset + InstrOffset);
  }

  // Assume 128 bytes spill slots size to estimate the maximum possible
  // offset relative to the stack pointer.
  // FIXME: The 128 is copied from ARM. We should run some statistics and pick a
  // real one for RISC-V.
  int64_t MaxSPOffset = Offset + 128;
  MaxSPOffset += MFI.getLocalFrameSize();
  return !isInt<12>(MaxSPOffset + InstrOffset);
}

// Determine whether a given base register plus offset immediate is
// encodable to resolve a frame index.
bool RISCVRegisterInfo::isFrameOffsetLegal(const MachineInstr *MI,
                                           Register BaseReg,
                                           int64_t Offset) const {
  unsigned FIOperandNum = 0;
  while (!MI->getOperand(FIOperandNum).isFI()) {
    FIOperandNum++;
    assert(FIOperandNum < MI->getNumOperands() &&
           "Instr does not have a FrameIndex operand!");
  }

  Offset += getFrameIndexInstrOffset(MI, FIOperandNum);
  // XVortex wide accesses take only a multiple of their size.
  if (unsigned OffsetAlign = RISCV::getVXWideOffsetAlign(MI->getOpcode());
      OffsetAlign && Offset % OffsetAlign)
    return false;
  return isInt<12>(Offset);
}

// Insert defining instruction(s) for a pointer to FrameIdx before
// insertion point I.
// Return materialized frame pointer.
Register RISCVRegisterInfo::materializeFrameBaseRegister(MachineBasicBlock *MBB,
                                                         int FrameIdx,
                                                         int64_t Offset) const {
  MachineBasicBlock::iterator MBBI = MBB->begin();
  DebugLoc DL;
  if (MBBI != MBB->end())
    DL = MBBI->getDebugLoc();
  MachineFunction *MF = MBB->getParent();
  MachineRegisterInfo &MFI = MF->getRegInfo();
  const TargetInstrInfo *TII = MF->getSubtarget().getInstrInfo();

  Register BaseReg = MFI.createVirtualRegister(&RISCV::GPRRegClass);
  BuildMI(*MBB, MBBI, DL, TII->get(RISCV::ADDI), BaseReg)
      .addFrameIndex(FrameIdx)
      .addImm(Offset);
  return BaseReg;
}

// Resolve a frame index operand of an instruction to reference the
// indicated base register plus offset instead.
void RISCVRegisterInfo::resolveFrameIndex(MachineInstr &MI, Register BaseReg,
                                          int64_t Offset) const {
  unsigned FIOperandNum = 0;
  while (!MI.getOperand(FIOperandNum).isFI()) {
    FIOperandNum++;
    assert(FIOperandNum < MI.getNumOperands() &&
           "Instr does not have a FrameIndex operand!");
  }

  assert(isFrameOffsetLegal(&MI, BaseReg, Offset) &&
         "Frame base offset not encodable");
  Offset += getFrameIndexInstrOffset(&MI, FIOperandNum);
  // FrameIndex Operands are always represented as a
  // register followed by an immediate.
  MI.getOperand(FIOperandNum).ChangeToRegister(BaseReg, false);
  MI.getOperand(FIOperandNum + 1).ChangeToImmediate(Offset);
}

// Get the offset from the referenced frame index in the instruction,
// if there is one.
int64_t RISCVRegisterInfo::getFrameIndexInstrOffset(const MachineInstr *MI,
                                                    int Idx) const {
  assert((RISCVII::getFormat(MI->getDesc().TSFlags) == RISCVII::InstFormatI ||
          RISCVII::getFormat(MI->getDesc().TSFlags) == RISCVII::InstFormatS) &&
         "The MI must be I or S format.");
  assert(MI->getOperand(Idx).isFI() && "The Idx'th operand of MI is not a "
                                       "FrameIndex operand");
  return MI->getOperand(Idx + 1).getImm();
}

Register RISCVRegisterInfo::getFrameRegister(const MachineFunction &MF) const {
  const TargetFrameLowering *TFI = getFrameLowering(MF);
  return TFI->hasFP(MF) ? RISCV::X8 : RISCV::X2;
}

StringRef RISCVRegisterInfo::getRegAsmName(MCRegister Reg) const {
  if (Reg == RISCV::SF_VCIX_STATE)
    return "sf.vcix_state";
  return TargetRegisterInfo::getRegAsmName(Reg);
}

const uint32_t *
RISCVRegisterInfo::getCallPreservedMask(const MachineFunction & MF,
                                        CallingConv::ID CC) const {
  auto &Subtarget = MF.getSubtarget<RISCVSubtarget>();

  if (CC == CallingConv::GHC)
    return CSR_NoRegs_RegMask;
  switch (Subtarget.getTargetABI()) {
  default:
    llvm_unreachable("Unrecognized ABI");
  case RISCVABI::ABI_ILP32E:
  case RISCVABI::ABI_LP64E:
    return CSR_ILP32E_LP64E_RegMask;
  case RISCVABI::ABI_ILP32:
  case RISCVABI::ABI_LP64:
    if (CC == CallingConv::RISCV_VectorCall)
      return CSR_ILP32_LP64_V_RegMask;
    return CSR_ILP32_LP64_RegMask;
  case RISCVABI::ABI_ILP32F:
  case RISCVABI::ABI_LP64F:
    if (CC == CallingConv::RISCV_VectorCall)
      return CSR_ILP32F_LP64F_V_RegMask;
    return CSR_ILP32F_LP64F_RegMask;
  case RISCVABI::ABI_ILP32D:
  case RISCVABI::ABI_LP64D:
    if (CC == CallingConv::RISCV_VectorCall)
      return CSR_ILP32D_LP64D_V_RegMask;
    return CSR_ILP32D_LP64D_RegMask;
  }
}

const TargetRegisterClass *
RISCVRegisterInfo::getLargestLegalSuperClass(const TargetRegisterClass *RC,
                                             const MachineFunction &) const {
  if (RC == &RISCV::VMV0RegClass)
    return &RISCV::VRRegClass;
  if (RC == &RISCV::VRNoV0RegClass)
    return &RISCV::VRRegClass;
  if (RC == &RISCV::VRM2NoV0RegClass)
    return &RISCV::VRM2RegClass;
  if (RC == &RISCV::VRM4NoV0RegClass)
    return &RISCV::VRM4RegClass;
  if (RC == &RISCV::VRM8NoV0RegClass)
    return &RISCV::VRM8RegClass;
  // The tensor-core group the hardware names itself (the WGMMA register A
  // fragment at x56) may live in any aligned group away from the
  // instruction, so a split or reloaded value need not wait for that one
  // group.
  if (RC == &RISCV::GPRG4X56RegClass)
    return &RISCV::GPRG4RegClass;
  return RC;
}

void RISCVRegisterInfo::getOffsetOpcodes(const StackOffset &Offset,
                                         SmallVectorImpl<uint64_t> &Ops) const {
  // VLENB is the length of a vector register in bytes. We use <vscale x 8 x i8>
  // to represent one vector register. The dwarf offset is
  // VLENB * scalable_offset / 8.
  assert(Offset.getScalable() % 8 == 0 && "Invalid frame offset");

  // Add fixed-sized offset using existing DIExpression interface.
  DIExpression::appendOffset(Ops, Offset.getFixed());

  unsigned VLENB = getDwarfRegNum(RISCV::VLENB, true);
  int64_t VLENBSized = Offset.getScalable() / 8;
  if (VLENBSized > 0) {
    Ops.push_back(dwarf::DW_OP_constu);
    Ops.push_back(VLENBSized);
    Ops.append({dwarf::DW_OP_bregx, VLENB, 0ULL});
    Ops.push_back(dwarf::DW_OP_mul);
    Ops.push_back(dwarf::DW_OP_plus);
  } else if (VLENBSized < 0) {
    Ops.push_back(dwarf::DW_OP_constu);
    Ops.push_back(-VLENBSized);
    Ops.append({dwarf::DW_OP_bregx, VLENB, 0ULL});
    Ops.push_back(dwarf::DW_OP_mul);
    Ops.push_back(dwarf::DW_OP_minus);
  }
}

unsigned
RISCVRegisterInfo::getRegisterCostTableIndex(const MachineFunction &MF) const {
  return MF.getSubtarget<RISCVSubtarget>().hasStdExtCOrZca() &&
                 !DisableCostPerUse
             ? 1
             : 0;
}

// Add two address hints to improve chances of being able to use a compressed
// instruction.
// Most integer and FP virtual registers live at once in MBB. A value is live
// from its first to its last appearance in the block, extended to the block
// edges when it also appears in other blocks.
std::pair<unsigned, unsigned>
RISCVRegisterInfo::blockPressure(const MachineBasicBlock &MBB,
                                 const MachineRegisterInfo &MRI) const {
  struct Range {
    unsigned First, Last;
    bool FP;
  };
  DenseMap<Register, Range> Ranges;
  unsigned Idx = 0;
  for (const MachineInstr &MI : MBB) {
    for (const MachineOperand &MO : MI.operands()) {
      if (!MO.isReg() || !MO.getReg().isVirtual())
        continue;
      Register R = MO.getReg();
      auto [It, New] = Ranges.try_emplace(R, Range{Idx, Idx, false});
      if (New) {
        It->second.FP =
            RISCV::GPRF32RegClass.hasSubClassEq(MRI.getRegClass(R));
        if (MO.isUse())
          It->second.First = 0;
      }
      It->second.Last = Idx;
    }
    ++Idx;
  }
  for (auto &[R, Rg] : Ranges) {
    for (const MachineInstr &MI : MRI.reg_nodbg_instructions(R)) {
      if (MI.getParent() != &MBB) {
        Rg.Last = Idx;
        break;
      }
    }
  }
  std::vector<int> IntDelta(Idx + 2, 0), FPDelta(Idx + 2, 0);
  for (auto &[R, Rg] : Ranges) {
    auto &D = Rg.FP ? FPDelta : IntDelta;
    ++D[Rg.First];
    --D[Rg.Last + 1];
  }
  unsigned IntMax = 0, FPMax = 0;
  int IntCur = 0, FPCur = 0;
  for (unsigned I = 0; I <= Idx; ++I) {
    IntCur += IntDelta[I];
    FPCur += FPDelta[I];
    IntMax = std::max<unsigned>(IntMax, IntCur);
    FPMax = std::max<unsigned>(FPMax, FPCur);
  }
  return {IntMax, FPMax};
}

bool RISCVRegisterInfo::getRegAllocationHints(
    Register VirtReg, ArrayRef<MCPhysReg> Order,
    SmallVectorImpl<MCPhysReg> &Hints, const MachineFunction &MF,
    const VirtRegMap *VRM, const LiveRegMatrix *Matrix) const {
  const MachineRegisterInfo *MRI = &MF.getRegInfo();
  auto &Subtarget = MF.getSubtarget<RISCVSubtarget>();

  bool BaseImplRetVal = TargetRegisterInfo::getRegAllocationHints(
      VirtReg, Order, Hints, MF, VRM, Matrix);

  if (!VRM || DisableRegAllocHints)
    return BaseImplRetVal;

  // Register window groups: an element of an array held in registers, or a
  // value computed only from one chunk of it, prefers its chunk's window
  // (RISCVVortexRegGroups). A callee-saved register nothing uses yet is left
  // out, so the hint adds no save and restore.
  if (RISCV::useVortexWindowHeuristics(Subtarget)) {
    const auto *FI = MF.getInfo<RISCVMachineFunctionInfo>();
    if (std::optional<unsigned> Win =
            FI->getVortexGroupWindow(VRM->getOriginal(VirtReg))) {
      SmallVector<MCPhysReg, 32> InWindow;
      for (MCPhysReg Reg : Order)
        if (getEncodingValue(Reg) / 32 == *Win && !is_contained(Hints, Reg) &&
            !isUnusedCalleeSaved(Reg, MF, Matrix))
          InWindow.push_back(Reg);
      // Fewest register-file bank conflicts first, as addVortexBankHints
      // ranks the rest of the order.
      if (Subtarget.hasVendorXVortex()) {
        SmallVector<unsigned, 8> BankCost =
            getVortexBankCosts(VirtReg, MF, VRM);
        if (!BankCost.empty())
          llvm::stable_sort(InWindow, [&](MCPhysReg A, MCPhysReg B) {
            return BankCost[getEncodingValue(A) % BankCost.size()] <
                   BankCost[getEncodingValue(B) % BankCost.size()];
          });
      }
      Hints.append(InWindow.begin(), InWindow.end());
    }
  }

  // Add any two address hints after any copy hints.
  SmallSet<Register, 4> TwoAddrHints;

  auto tryAddHint = [&](const MachineOperand &VRRegMO, const MachineOperand &MO,
                        bool NeedGPRC) -> void {
    Register Reg = MO.getReg();
    Register PhysReg = Reg.isPhysical() ? Reg : Register(VRM->getPhys(Reg));
    // TODO: Support GPRPair subregisters? Need to be careful with even/odd
    // registers. If the virtual register is an odd register of a pair and the
    // physical register is even (or vice versa), we should not add the hint.
    if (PhysReg && (!NeedGPRC || RISCV::GPRCRegClass.contains(PhysReg)) &&
        !MO.getSubReg() && !VRRegMO.getSubReg()) {
      if (!MRI->isReserved(PhysReg) && !is_contained(Hints, PhysReg))
        TwoAddrHints.insert(PhysReg);
    }
  };

  // This is all of the compressible binary instructions. If an instruction
  // needs GPRC register class operands \p NeedGPRC will be set to true.
  auto isCompressible = [&Subtarget](const MachineInstr &MI, bool &NeedGPRC) {
    NeedGPRC = false;
    switch (MI.getOpcode()) {
    default:
      return false;
    case RISCV::AND:
    case RISCV::OR:
    case RISCV::XOR:
    case RISCV::SUB:
    case RISCV::ADDW:
    case RISCV::SUBW:
      NeedGPRC = true;
      return true;
    case RISCV::ANDI: {
      NeedGPRC = true;
      if (!MI.getOperand(2).isImm())
        return false;
      int64_t Imm = MI.getOperand(2).getImm();
      if (isInt<6>(Imm))
        return true;
      // c.zext.b
      return Subtarget.hasStdExtZcb() && Imm == 255;
    }
    case RISCV::SRAI:
    case RISCV::SRLI:
      NeedGPRC = true;
      return true;
    case RISCV::ADD:
    case RISCV::SLLI:
      return true;
    case RISCV::ADDI:
    case RISCV::ADDIW:
      return MI.getOperand(2).isImm() && isInt<6>(MI.getOperand(2).getImm());
    case RISCV::MUL:
    case RISCV::SEXT_B:
    case RISCV::SEXT_H:
    case RISCV::ZEXT_H_RV32:
    case RISCV::ZEXT_H_RV64:
      // c.mul, c.sext.b, c.sext.h, c.zext.h
      NeedGPRC = true;
      return Subtarget.hasStdExtZcb();
    case RISCV::ADD_UW:
      // c.zext.w
      NeedGPRC = true;
      return Subtarget.hasStdExtZcb() && MI.getOperand(2).isReg() &&
             MI.getOperand(2).getReg() == RISCV::X0;
    case RISCV::XORI:
      // c.not
      NeedGPRC = true;
      return Subtarget.hasStdExtZcb() && MI.getOperand(2).isImm() &&
             MI.getOperand(2).getImm() == -1;
    }
  };

  // Returns true if this operand is compressible. For non-registers it always
  // returns true. Immediate range was already checked in isCompressible.
  // For registers, it checks if the register is a GPRC register. reg-reg
  // instructions that require GPRC need all register operands to be GPRC.
  auto isCompressibleOpnd = [&](const MachineOperand &MO) {
    if (!MO.isReg())
      return true;
    Register Reg = MO.getReg();
    Register PhysReg = Reg.isPhysical() ? Reg : Register(VRM->getPhys(Reg));
    return PhysReg && RISCV::GPRCRegClass.contains(PhysReg);
  };

  // Register windows: which 32-register block a value should live in. Code
  // whose live values fit in x1..x31 stays there. Where they do not (an
  // unrolled phase), FP values with few uses (array elements) go to x32 up so
  // a phase over them keeps each field in one window, while values with many
  // uses (a max, a scale, an address) stay in x1..x31. Integer elements move
  // up as a group only when they need more than one block of their own; a
  // smaller overflow takes the next free registers in order. A value is judged by
  // the block where it is used most, single-block loops weighted 8x.
  if (RISCV::useVortexWindowHints(MF.getSubtarget())) {
    const TargetRegisterClass *RC = MRI->getRegClass(VirtReg);
    bool IsFP = RISCV::GPRF32RegClass.hasSubClassEq(RC);
    if (IsFP || RISCV::GPRRegClass.hasSubClassEq(RC)) {
      DenseMap<const MachineBasicBlock *, unsigned> Weight;
      unsigned Uses = 0;
      for (auto &MO : MRI->reg_nodbg_operands(VirtReg)) {
        const MachineBasicBlock *MBB = MO.getParent()->getParent();
        Weight[MBB] += vortexBlockWeight(*MBB);
        Uses += MO.isUse();
      }
      const MachineBasicBlock *Home = nullptr;
      for (auto &[MBB, W] : Weight)
        if (!Home || W > Weight[Home] ||
            (W == Weight[Home] && MBB->getNumber() < Home->getNumber()))
          Home = MBB;
      if (Home) {
        auto [IntP, FPP] = blockPressure(*Home, *MRI);
        bool FewUses = Uses <= 12;
        bool High = false;
        if (IntP + FPP > 26)
          High = IsFP ? FewUses : (FewUses && IntP > 40);
        for (MCPhysReg Reg : Order)
          if ((getEncodingValue(Reg) >= 32) == High &&
              !is_contained(Hints, Reg))
            Hints.push_back(Reg);
      }
    }
  }

  // Register windows: updating a value in place keeps an instruction's result
  // in its source's 32-register block, so a phase over an array stays in one
  // window per field. A hint whose register is still live is skipped.
  if (RISCV::useVortexWindowHints(MF.getSubtarget())) {
    for (auto &MO : MRI->reg_nodbg_operands(VirtReg)) {
      const MachineInstr &MI = *MO.getParent();
      if (MI.isCopy())
        continue;
      if (MO.isDef()) {
        for (const MachineOperand &Src : MI.explicit_uses())
          if (Src.isReg() && Src.getReg())
            tryAddHint(MO, Src, false);
      } else {
        for (const MachineOperand &Def : MI.defs())
          if (Def.isReg() && Def.getReg() && !Def.isImplicit())
            tryAddHint(MO, Def, false);
      }
    }
  }

  for (auto &MO : MRI->reg_nodbg_operands(VirtReg)) {
    const MachineInstr &MI = *MO.getParent();
    unsigned OpIdx = MO.getOperandNo();
    bool NeedGPRC;
    if (isCompressible(MI, NeedGPRC)) {
      if (OpIdx == 0 && MI.getOperand(1).isReg()) {
        if (!NeedGPRC || MI.getNumExplicitOperands() < 3 ||
            MI.getOpcode() == RISCV::ADD_UW ||
            isCompressibleOpnd(MI.getOperand(2)))
          tryAddHint(MO, MI.getOperand(1), NeedGPRC);
        if (MI.isCommutable() && MI.getOperand(2).isReg() &&
            (!NeedGPRC || isCompressibleOpnd(MI.getOperand(1))))
          tryAddHint(MO, MI.getOperand(2), NeedGPRC);
      } else if (OpIdx == 1 && (!NeedGPRC || MI.getNumExplicitOperands() < 3 ||
                                isCompressibleOpnd(MI.getOperand(2)))) {
        tryAddHint(MO, MI.getOperand(0), NeedGPRC);
      } else if (MI.isCommutable() && OpIdx == 2 &&
                 (!NeedGPRC || isCompressibleOpnd(MI.getOperand(1)))) {
        tryAddHint(MO, MI.getOperand(0), NeedGPRC);
      }
    }

    // Add a hint if it would allow auipc/lui+addi(w) fusion.
    if ((MI.getOpcode() == RISCV::ADDIW || MI.getOpcode() == RISCV::ADDI) &&
        MI.getOperand(1).isReg()) {
      const MachineBasicBlock &MBB = *MI.getParent();
      MachineBasicBlock::const_iterator I = MI.getIterator();
      // Is the previous instruction a LUI or AUIPC that can be fused?
      if (I != MBB.begin()) {
        I = skipDebugInstructionsBackward(std::prev(I), MBB.begin());
        if (((I->getOpcode() == RISCV::LUI && Subtarget.hasLUIADDIFusion()) ||
             (I->getOpcode() == RISCV::AUIPC &&
              Subtarget.hasAUIPCADDIFusion())) &&
            I->getOperand(0).getReg() == MI.getOperand(1).getReg()) {
          if (OpIdx == 0)
            tryAddHint(MO, MI.getOperand(1), /*NeedGPRC=*/false);
          else
            tryAddHint(MO, MI.getOperand(0), /*NeedGPRC=*/false);
        }
      }
    }
  }

  for (MCPhysReg OrderReg : Order)
    if (TwoAddrHints.count(OrderReg))
      Hints.push_back(OrderReg);

  if (Subtarget.hasVendorXVortex())
    addVortexBankHints(VirtReg, Order, Hints, MF, VRM, Matrix);

  return BaseImplRetVal;
}

bool RISCVRegisterInfo::isUnusedCalleeSaved(MCPhysReg Reg,
                                            const MachineFunction &MF,
                                            const LiveRegMatrix *Matrix) const {
  const MCPhysReg *CSRs = MF.getRegInfo().getCalleeSavedRegs();
  if (!Matrix || !CSRs)
    return false;
  for (unsigned I = 0; CSRs[I]; ++I)
    if (regsOverlap(CSRs[I], Reg))
      return !Matrix->isPhysRegUsed(Reg);
  return false;
}

SmallVector<unsigned, 8> RISCVRegisterInfo::getVortexBankCosts(
    Register VirtReg, const MachineFunction &MF, const VirtRegMap *VRM) const {
  unsigned NumBanks = VortexGPRBanks;
  if (NumBanks < 2)
    return {};
  const MachineRegisterInfo &MRI = MF.getRegInfo();

  SmallVector<unsigned, 8> BankCost(NumBanks, 0);
  SmallPtrSet<const MachineInstr *, 16> Seen;
  for (const MachineInstr &MI : MRI.reg_nodbg_instructions(VirtReg)) {
    if (MI.isCopy() || !Seen.insert(&MI).second ||
        !MI.readsVirtualRegister(VirtReg))
      continue;
    const MachineBasicBlock *MBB = MI.getParent();
    unsigned Weight = vortexBlockWeight(*MBB);
    for (const MachineOperand &MO : MI.operands()) {
      if (!MO.isReg() || !MO.isUse() || MO.isImplicit() || MO.isUndef())
        continue;
      Register Reg = MO.getReg();
      if (!Reg || Reg == VirtReg)
        continue;
      MCRegister PhysReg = Reg.isPhysical() ? Reg.asMCReg()
                           : VRM            ? VRM->getPhys(Reg)
                                            : MCRegister();
      if (!PhysReg || MRI.isConstantPhysReg(PhysReg))
        continue;
      BankCost[getEncodingValue(PhysReg) % NumBanks] += Weight;
    }
  }
  if (*llvm::min_element(BankCost) == *llvm::max_element(BankCost))
    return {};
  return BankCost;
}

// Vortex register-file banks: rank the allocation order by how many source
// operands, already assigned, VirtReg would share a bank with in the
// instructions that read it (a block that loops on itself weighs 8x), and hint
// the order sorted by that cost after the copy and two-address hints. The sort
// is stable and keeps each 32-register block in its place, so among equal
// costs the order is unchanged and a value never moves to another register
// window to avoid a conflict. A callee-saved register nothing uses yet is left
// out, so the ranking adds no save and restore.
void RISCVRegisterInfo::addVortexBankHints(
    Register VirtReg, ArrayRef<MCPhysReg> Order,
    SmallVectorImpl<MCPhysReg> &Hints, const MachineFunction &MF,
    const VirtRegMap *VRM, const LiveRegMatrix *Matrix) const {
  if (Order.empty())
    return;
  SmallVector<unsigned, 8> BankCost = getVortexBankCosts(VirtReg, MF, VRM);
  if (BankCost.empty())
    return;
  unsigned NumBanks = BankCost.size();
  const MachineRegisterInfo &MRI = MF.getRegInfo();

  // Each 32-register block keeps its place in the order.
  SmallDenseMap<unsigned, unsigned, 8> BlockRank;
  for (MCPhysReg Reg : Order)
    BlockRank.try_emplace(getEncodingValue(Reg) / 32, BlockRank.size());
  auto Key = [&](MCPhysReg Reg) {
    unsigned Enc = getEncodingValue(Reg);
    return std::make_pair(BlockRank.lookup(Enc / 32), BankCost[Enc % NumBanks]);
  };
  SmallVector<MCPhysReg, 32> Ranked;
  for (MCPhysReg Reg : Order)
    if (!is_contained(Hints, Reg) && !MRI.isReserved(Reg) &&
        !isUnusedCalleeSaved(Reg, MF, Matrix))
      Ranked.push_back(Reg);
  llvm::stable_sort(Ranked, [&](MCPhysReg A, MCPhysReg B) {
    return Key(A) < Key(B);
  });
  Hints.append(Ranked.begin(), Ranked.end());
}
