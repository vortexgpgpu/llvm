//===-- RISCVBaseInfo.cpp - Top level definitions for RISC-V MC -----------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// This file contains small standalone enum definitions for the RISC-V target
// useful for the compiler back-end and the MC libraries.
//
//===----------------------------------------------------------------------===//

#include "RISCVBaseInfo.h"
#include "llvm/MC/MCInst.h"
#include "llvm/MC/MCRegisterInfo.h"
#include "llvm/MC/MCSubtargetInfo.h"
#include "llvm/Support/CommandLine.h"
#include "llvm/Support/ErrorHandling.h"
#include "llvm/Support/raw_ostream.h"
#include "llvm/TargetParser/TargetParser.h"
#include "llvm/TargetParser/Triple.h"

namespace llvm {

extern const SubtargetFeatureKV RISCVFeatureKV[RISCV::NumSubtargetFeatures];

namespace RISCVSysReg {
#define GET_SysRegsList_IMPL
#include "RISCVGenSearchableTables.inc"
} // namespace RISCVSysReg

namespace RISCVInsnOpcode {
#define GET_RISCVOpcodesList_IMPL
#include "RISCVGenSearchableTables.inc"
} // namespace RISCVInsnOpcode

namespace RISCVABI {
ABI computeTargetABI(const Triple &TT, const FeatureBitset &FeatureBits,
                     StringRef ABIName) {
  auto TargetABI = getTargetABI(ABIName);
  bool IsRV64 = TT.isArch64Bit();
  bool IsRVE = FeatureBits[RISCV::FeatureStdExtE];

  if (!ABIName.empty() && TargetABI == ABI_Unknown) {
    errs()
        << "'" << ABIName
        << "' is not a recognized ABI for this target (ignoring target-abi)\n";
  } else if (ABIName.starts_with("ilp32") && IsRV64) {
    errs() << "32-bit ABIs are not supported for 64-bit targets (ignoring "
              "target-abi)\n";
    TargetABI = ABI_Unknown;
  } else if (ABIName.starts_with("lp64") && !IsRV64) {
    errs() << "64-bit ABIs are not supported for 32-bit targets (ignoring "
              "target-abi)\n";
    TargetABI = ABI_Unknown;
  } else if (!IsRV64 && IsRVE && TargetABI != ABI_ILP32E &&
             TargetABI != ABI_Unknown) {
    // TODO: move this checking to RISCVTargetLowering and RISCVAsmParser
    errs()
        << "Only the ilp32e ABI is supported for RV32E (ignoring target-abi)\n";
    TargetABI = ABI_Unknown;
  } else if (IsRV64 && IsRVE && TargetABI != ABI_LP64E &&
             TargetABI != ABI_Unknown) {
    // TODO: move this checking to RISCVTargetLowering and RISCVAsmParser
    errs()
        << "Only the lp64e ABI is supported for RV64E (ignoring target-abi)\n";
    TargetABI = ABI_Unknown;
  }

  if ((TargetABI == RISCVABI::ABI::ABI_ILP32E ||
       (TargetABI == ABI_Unknown && IsRVE && !IsRV64)) &&
      FeatureBits[RISCV::FeatureStdExtD])
    report_fatal_error("ILP32E cannot be used with the D ISA extension");

  if (TargetABI != ABI_Unknown)
    return TargetABI;

  // If no explicit ABI is given, try to compute the default ABI.
  auto ISAInfo = RISCVFeatures::parseFeatureBits(IsRV64, FeatureBits);
  if (!ISAInfo)
    report_fatal_error(ISAInfo.takeError());
  return getTargetABI((*ISAInfo)->computeDefaultABI());
}

ABI getTargetABI(StringRef ABIName) {
  auto TargetABI = StringSwitch<ABI>(ABIName)
                       .Case("ilp32", ABI_ILP32)
                       .Case("ilp32f", ABI_ILP32F)
                       .Case("ilp32d", ABI_ILP32D)
                       .Case("ilp32e", ABI_ILP32E)
                       .Case("lp64", ABI_LP64)
                       .Case("lp64f", ABI_LP64F)
                       .Case("lp64d", ABI_LP64D)
                       .Case("lp64e", ABI_LP64E)
                       .Default(ABI_Unknown);
  return TargetABI;
}

// To avoid the BP value clobbered by a function call, we need to choose a
// callee saved register to save the value. RV32E only has X8 and X9 as callee
// saved registers and X8 will be used as fp. So we choose X9 as bp.
MCRegister getBPReg() { return RISCV::X9; }

// Returns the register holding shadow call stack pointer.
MCRegister getSCSPReg() { return RISCV::X3; }

} // namespace RISCVABI

static cl::opt<unsigned> VortexMaxRegs(
    "riscv-vortex-max-regs", cl::Hidden, cl::init(32),
    cl::desc("Registers per thread reachable through Vortex register "
             "windows (a multiple of 4 from 32 to 256)"));

bool RISCV::isValidVortexMaxRegs(uint64_t N) {
  return N >= 32 && N <= 256 && N % 4 == 0;
}

// A count that is not a multiple of 32 leaves the last window partly used:
// its registers from the count up are reserved (RISCVRegisterInfo), and the
// window passes count the windows rounded up (RISCVVortexRegWindow,
// RISCVVortexWindowRecolor) or whole only (RISCVVortexRegGroups).
unsigned RISCV::getVortexMaxRegs() {
  unsigned N = VortexMaxRegs;
  if (!isValidVortexMaxRegs(N))
    report_fatal_error("-riscv-vortex-max-regs must be a multiple of 4 from "
                       "32 to 256",
                       /*gen_crash_diag=*/false);
  return N;
}

// The windows are a Vortex extension: other RISC-V targets keep x0..x31.
unsigned RISCV::getVortexMaxRegs(const MCSubtargetInfo &STI) {
  return STI.hasFeature(RISCV::FeatureVendorXVortex) ? getVortexMaxRegs() : 32;
}

std::optional<unsigned> RISCV::getVortexWindowWrite(uint32_t Insn) {
  unsigned Funct7 = Insn >> 25;
  if ((Insn & 0x7f) != 0x5b || (Funct7 != 1 && Funct7 != 2))
    return std::nullopt;
  return std::max({(Insn >> 7) & 7, (Insn >> 15) & 7, (Insn >> 20) & 7,
                   (Insn >> 12) & 7});
}

namespace RISCVFeatures {

void validate(const Triple &TT, const FeatureBitset &FeatureBits) {
  if (TT.isArch64Bit() && !FeatureBits[RISCV::Feature64Bit])
    report_fatal_error("RV64 target requires an RV64 CPU");
  if (!TT.isArch64Bit() && !FeatureBits[RISCV::Feature32Bit])
    report_fatal_error("RV32 target requires an RV32 CPU");
  if (FeatureBits[RISCV::Feature32Bit] &&
      FeatureBits[RISCV::Feature64Bit])
    report_fatal_error("RV32 and RV64 can't be combined");
}

llvm::Expected<std::unique_ptr<RISCVISAInfo>>
parseFeatureBits(bool IsRV64, const FeatureBitset &FeatureBits) {
  unsigned XLen = IsRV64 ? 64 : 32;
  std::vector<std::string> FeatureVector;
  // Convert FeatureBitset to FeatureVector.
  for (auto Feature : RISCVFeatureKV) {
    if (FeatureBits[Feature.Value] &&
        llvm::RISCVISAInfo::isSupportedExtensionFeature(Feature.Key))
      FeatureVector.push_back(std::string("+") + Feature.Key);
  }
  return llvm::RISCVISAInfo::parseFeatures(XLen, FeatureVector);
}

} // namespace RISCVFeatures

// Include the auto-generated portion of the compress emitter.
#define GEN_UNCOMPRESS_INSTR
#define GEN_COMPRESS_INSTR
#include "RISCVGenCompressInstEmitter.inc"

bool RISCVRVC::isWindowedReg(MCRegister Reg) {
  return (Reg >= RISCV::X32 && Reg <= RISCV::X255) ||
         (Reg >= RISCV::X32_W && Reg <= RISCV::X255_W) ||
         (Reg >= RISCV::X32_H && Reg <= RISCV::X255_H);
}

// The register of the same kind (x, f32 or f16 view) that a window register's
// low 5 bits name in window 0.
static MCRegister windowZeroAlias(MCRegister Reg) {
  static_assert(RISCV::X31 == RISCV::X0 + 31 && RISCV::X255 == RISCV::X32 + 223 &&
                    RISCV::X31_W == RISCV::X0_W + 31 &&
                    RISCV::X255_W == RISCV::X32_W + 223 &&
                    RISCV::X31_H == RISCV::X0_H + 31 &&
                    RISCV::X255_H == RISCV::X32_H + 223,
                "x registers are numbered in order");
  if (Reg >= RISCV::X32 && Reg <= RISCV::X255)
    return RISCV::X0 + (Reg - RISCV::X32) % 32;
  if (Reg >= RISCV::X32_W && Reg <= RISCV::X255_W)
    return RISCV::X0_W + (Reg - RISCV::X32_W) % 32;
  if (Reg >= RISCV::X32_H && Reg <= RISCV::X255_H)
    return RISCV::X0_H + (Reg - RISCV::X32_H) % 32;
  return Reg;
}

static bool sameInst(const MCInst &A, const MCInst &B) {
  if (A.getOpcode() != B.getOpcode() || A.getNumOperands() != B.getNumOperands())
    return false;
  for (unsigned I = 0, E = A.getNumOperands(); I < E; ++I) {
    const MCOperand &X = A.getOperand(I), &Y = B.getOperand(I);
    if (X.isReg() != Y.isReg() || X.isImm() != Y.isImm() ||
        (X.isReg() && X.getReg() != Y.getReg()) ||
        (X.isImm() && X.getImm() != Y.getImm()) || (!X.isReg() && !X.isImm()))
      return false;
  }
  return true;
}

static MCInst inWindowZero(const MCInst &MI) {
  MCInst Low = MI;
  for (MCOperand &MO : Low)
    if (MO.isReg())
      MO.setReg(windowZeroAlias(MO.getReg()));
  return Low;
}

// The hardware expands a compressed instruction from its 16 bits, where a
// register field holds the low bits of the register (5, or 3 for x8..x15),
// and only then applies the register windows, which the window placement
// chose field by field for the 32-bit form. An instruction that names a
// window register is compressed only when that gives back the same registers:
//  - its expansion is the instruction itself, operand for operand, so each
//    register stays in the field its window was chosen for (not `mv` as
//    `addi rd, rs, 0`, which c.mv expands to `add rd, x0, rs`, nor an `add`
//    the compressor commuted);
//  - with each register cut to the low 5 bits the encoding holds, it still
//    compresses to the same instruction: field 0 or 2 can select another one
//    (`c.mv rd, x0` is `c.jr rd`, `c.lui x2` is `c.addi16sp`, `c.addi x0` a
//    hint), and the 3-bit forms only take x8..x15.
// Operands other than registers and immediates (symbols, labels) keep the
// 32-bit form; getInstSizeInBytes decides the same way.
static bool compressWindowed(MCInst &OutInst, const MCInst &MI,
                             const MCSubtargetInfo &STI) {
  for (const MCOperand &MO : MI)
    if (!MO.isReg() && !MO.isImm())
      return false;
  MCInst C, U, CLow;
  if (!compressInst(C, MI, STI) || !uncompressInst(U, C, STI))
    return false;
  // The tables expand c.mv to `addi rd, rs, 0`; the hardware, as the
  // specification, to `add rd, x0, rs2`.
  if (C.getOpcode() == RISCV::C_MV) {
    U = MCInst();
    U.setOpcode(RISCV::ADD);
    U.addOperand(C.getOperand(0));
    U.addOperand(MCOperand::createReg(RISCV::X0));
    U.addOperand(C.getOperand(1));
  }
  if (!sameInst(U, MI))
    return false;
  if (!compressInst(CLow, inWindowZero(MI), STI) ||
      !sameInst(CLow, inWindowZero(C)))
    return false;
  OutInst = C;
  return true;
}

bool RISCVRVC::compress(MCInst &OutInst, const MCInst &MI,
                        const MCSubtargetInfo &STI) {
  for (const MCOperand &MO : MI)
    if (MO.isReg() && isWindowedReg(MO.getReg()))
      return compressWindowed(OutInst, MI, STI);
  return compressInst(OutInst, MI, STI);
}

bool RISCVRVC::compressFieldPreserving(MCInst &OutInst, const MCInst &MI,
                                       const MCSubtargetInfo &STI) {
  return compressWindowed(OutInst, MI, STI);
}

bool RISCVRVC::uncompress(MCInst &OutInst, const MCInst &MI,
                          const MCSubtargetInfo &STI) {
  return uncompressInst(OutInst, MI, STI);
}

// Lookup table for fli.s for entries 2-31.
static constexpr std::pair<uint8_t, uint8_t> LoadFP32ImmArr[] = {
    {0b01101111, 0b00}, {0b01110000, 0b00}, {0b01110111, 0b00},
    {0b01111000, 0b00}, {0b01111011, 0b00}, {0b01111100, 0b00},
    {0b01111101, 0b00}, {0b01111101, 0b01}, {0b01111101, 0b10},
    {0b01111101, 0b11}, {0b01111110, 0b00}, {0b01111110, 0b01},
    {0b01111110, 0b10}, {0b01111110, 0b11}, {0b01111111, 0b00},
    {0b01111111, 0b01}, {0b01111111, 0b10}, {0b01111111, 0b11},
    {0b10000000, 0b00}, {0b10000000, 0b01}, {0b10000000, 0b10},
    {0b10000001, 0b00}, {0b10000010, 0b00}, {0b10000011, 0b00},
    {0b10000110, 0b00}, {0b10000111, 0b00}, {0b10001110, 0b00},
    {0b10001111, 0b00}, {0b11111111, 0b00}, {0b11111111, 0b10},
};

int RISCVLoadFPImm::getLoadFPImm(APFloat FPImm) {
  assert((&FPImm.getSemantics() == &APFloat::IEEEsingle() ||
          &FPImm.getSemantics() == &APFloat::IEEEdouble() ||
          &FPImm.getSemantics() == &APFloat::IEEEhalf()) &&
         "Unexpected semantics");

  // Handle the minimum normalized value which is different for each type.
  if (FPImm.isSmallestNormalized() && !FPImm.isNegative())
    return 1;

  // Convert to single precision to use its lookup table.
  bool LosesInfo;
  APFloat::opStatus Status = FPImm.convert(
      APFloat::IEEEsingle(), APFloat::rmNearestTiesToEven, &LosesInfo);
  if (Status != APFloat::opOK || LosesInfo)
    return -1;

  APInt Imm = FPImm.bitcastToAPInt();

  if (Imm.extractBitsAsZExtValue(21, 0) != 0)
    return -1;

  bool Sign = Imm.extractBitsAsZExtValue(1, 31);
  uint8_t Mantissa = Imm.extractBitsAsZExtValue(2, 21);
  uint8_t Exp = Imm.extractBitsAsZExtValue(8, 23);

  auto EMI = llvm::lower_bound(LoadFP32ImmArr, std::make_pair(Exp, Mantissa));
  if (EMI == std::end(LoadFP32ImmArr) || EMI->first != Exp ||
      EMI->second != Mantissa)
    return -1;

  // Table doesn't have entry 0 or 1.
  int Entry = std::distance(std::begin(LoadFP32ImmArr), EMI) + 2;

  // The only legal negative value is -1.0(entry 0). 1.0 is entry 16.
  if (Sign) {
    if (Entry == 16)
      return 0;
    return -1;
  }

  return Entry;
}

float RISCVLoadFPImm::getFPImm(unsigned Imm) {
  assert(Imm != 1 && Imm != 30 && Imm != 31 && "Unsupported immediate");

  // Entry 0 is -1.0, the only negative value. Entry 16 is 1.0.
  uint32_t Sign = 0;
  if (Imm == 0) {
    Sign = 0b1;
    Imm = 16;
  }

  uint32_t Exp = LoadFP32ImmArr[Imm - 2].first;
  uint32_t Mantissa = LoadFP32ImmArr[Imm - 2].second;

  uint32_t I = Sign << 31 | Exp << 23 | Mantissa << 21;
  return bit_cast<float>(I);
}

void RISCVZC::printRlist(unsigned SlistEncode, raw_ostream &OS) {
  OS << "{ra";
  if (SlistEncode > 4) {
    OS << ", s0";
    if (SlistEncode == 15)
      OS << "-s11";
    else if (SlistEncode > 5 && SlistEncode <= 14)
      OS << "-s" << (SlistEncode - 5);
  }
  OS << "}";
}

} // namespace llvm
