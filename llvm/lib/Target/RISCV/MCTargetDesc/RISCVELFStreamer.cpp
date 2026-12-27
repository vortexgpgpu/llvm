//===-- RISCVELFStreamer.cpp - RISC-V ELF Target Streamer Methods ---------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// This file provides RISC-V specific target streamer methods.
//
//===----------------------------------------------------------------------===//

#include "RISCVELFStreamer.h"
#include "RISCVAsmBackend.h"
#include "RISCVBaseInfo.h"
#include "RISCVMCExpr.h"
#include "RISCVMCTargetDesc.h"
#include "llvm/BinaryFormat/ELF.h"
#include "llvm/MC/MCAsmBackend.h"
#include "llvm/MC/MCAssembler.h"
#include "llvm/MC/MCCodeEmitter.h"
#include "llvm/MC/MCContext.h"
#include "llvm/MC/MCELFObjectWriter.h"
#include "llvm/MC/MCRegisterInfo.h"
#include "llvm/MC/MCSectionELF.h"
#include "llvm/MC/MCSubtargetInfo.h"
#include "llvm/Support/Endian.h"

using namespace llvm;

// This part is for ELF object output.
RISCVTargetELFStreamer::RISCVTargetELFStreamer(MCStreamer &S,
                                               const MCSubtargetInfo &STI)
    : RISCVTargetStreamer(S), CurrentVendor("riscv") {
  MCAssembler &MCA = getStreamer().getAssembler();
  const FeatureBitset &Features = STI.getFeatureBits();
  auto &MAB = static_cast<RISCVAsmBackend &>(MCA.getBackend());
  setTargetABI(RISCVABI::computeTargetABI(STI.getTargetTriple(), Features,
                                          MAB.getTargetOptions().getABIName()));
  setFlagsFromFeatures(STI);
  // `j label` in `.option norelax; j label; .option relax; ...; label:` needs a
  // relocation to ensure the jump target is correct after linking. This is due
  // to a limitation that shouldForceRelocation has to make the decision upfront
  // without knowing a possibly future .option relax. When RISCVAsmParser is used,
  // its ParseInstruction may call setForceRelocs as well.
  if (STI.hasFeature(RISCV::FeatureRelax))
    static_cast<RISCVAsmBackend &>(MAB).setForceRelocs();
  if (STI.hasFeature(RISCV::FeatureVendorXVortex))
    getStreamer().setVortexCode();
}

RISCVELFStreamer &RISCVTargetELFStreamer::getStreamer() {
  return static_cast<RISCVELFStreamer &>(Streamer);
}

void RISCVTargetELFStreamer::emitDirectiveOptionPush() {}
void RISCVTargetELFStreamer::emitDirectiveOptionPop() {}
void RISCVTargetELFStreamer::emitDirectiveOptionPIC() {}
void RISCVTargetELFStreamer::emitDirectiveOptionNoPIC() {}
void RISCVTargetELFStreamer::emitDirectiveOptionRVC() {}
void RISCVTargetELFStreamer::emitDirectiveOptionNoRVC() {}
void RISCVTargetELFStreamer::emitDirectiveOptionRelax() {}
void RISCVTargetELFStreamer::emitDirectiveOptionNoRelax() {}

void RISCVTargetELFStreamer::emitAttribute(unsigned Attribute, unsigned Value) {
  getStreamer().setAttributeItem(Attribute, Value, /*OverwriteExisting=*/true);
}

void RISCVTargetELFStreamer::emitTextAttribute(unsigned Attribute,
                                               StringRef String) {
  getStreamer().setAttributeItem(Attribute, String, /*OverwriteExisting=*/true);
}

void RISCVTargetELFStreamer::emitIntTextAttribute(unsigned Attribute,
                                                  unsigned IntValue,
                                                  StringRef StringValue) {
  getStreamer().setAttributeItems(Attribute, IntValue, StringValue,
                                  /*OverwriteExisting=*/true);
}

void RISCVTargetELFStreamer::finishAttributeSection() {
  RISCVELFStreamer &S = getStreamer();
  if (S.Contents.empty())
    return;

  S.emitAttributesSection(CurrentVendor, ".riscv.attributes",
                          ELF::SHT_RISCV_ATTRIBUTES, AttributeSection);
}

void RISCVTargetELFStreamer::finish() {
  getStreamer().emitVortexRegsNote();
  RISCVTargetStreamer::finish();
  ELFObjectWriter &W = getStreamer().getWriter();
  RISCVABI::ABI ABI = getTargetABI();

  unsigned EFlags = W.getELFHeaderEFlags();

  if (hasRVC())
    EFlags |= ELF::EF_RISCV_RVC;
  if (hasTSO())
    EFlags |= ELF::EF_RISCV_TSO;

  switch (ABI) {
  case RISCVABI::ABI_ILP32:
  case RISCVABI::ABI_LP64:
    break;
  case RISCVABI::ABI_ILP32F:
  case RISCVABI::ABI_LP64F:
    EFlags |= ELF::EF_RISCV_FLOAT_ABI_SINGLE;
    break;
  case RISCVABI::ABI_ILP32D:
  case RISCVABI::ABI_LP64D:
    EFlags |= ELF::EF_RISCV_FLOAT_ABI_DOUBLE;
    break;
  case RISCVABI::ABI_ILP32E:
  case RISCVABI::ABI_LP64E:
    EFlags |= ELF::EF_RISCV_RVE;
    break;
  case RISCVABI::ABI_Unknown:
    llvm_unreachable("Improperly initialised target ABI");
  }

  W.setELFHeaderEFlags(EFlags);
}

void RISCVTargetELFStreamer::reset() {
  AttributeSection = nullptr;
}

void RISCVTargetELFStreamer::emitDirectiveVortexMaxRegs(unsigned MaxRegs) {
  getStreamer().setVortexMaxRegs(MaxRegs);
}

void RISCVTargetELFStreamer::emitDirectiveVariantCC(MCSymbol &Symbol) {
  getStreamer().getAssembler().registerSymbol(Symbol);
  cast<MCSymbolELF>(Symbol).setOther(ELF::STO_RISCV_VARIANT_CC);
}

void RISCVELFStreamer::reset() {
  static_cast<RISCVTargetStreamer *>(getTargetStreamer())->reset();
  MCELFStreamer::reset();
  LastMappingSymbols.clear();
  LastEMS = EMS_None;
  VortexCode = false;
  VortexMaxWindow = -1;
  NoRelaxSTI.clear();
  VortexDataTail.clear();
}

void RISCVELFStreamer::emitDataMappingSymbol() {
  if (LastEMS == EMS_Data)
    return;
  emitMappingSymbol("$d");
  LastEMS = EMS_Data;
}

void RISCVELFStreamer::emitInstructionsMappingSymbol() {
  if (LastEMS == EMS_Instructions)
    return;
  emitMappingSymbol("$x");
  LastEMS = EMS_Instructions;
}

void RISCVELFStreamer::emitMappingSymbol(StringRef Name) {
  auto *Symbol = cast<MCSymbolELF>(getContext().createLocalSymbol(Name));
  emitLabel(Symbol);
  Symbol->setType(ELF::STT_NOTYPE);
  Symbol->setBinding(ELF::STB_LOCAL);
}

void RISCVELFStreamer::changeSection(MCSection *Section, uint32_t Subsection) {
  // We have to keep track of the mapping symbol state of any sections we
  // use. Each one should start off as EMS_None, which is provided as the
  // default constructor by DenseMap::lookup.
  LastMappingSymbols[getPreviousSection().first] = LastEMS;
  LastEMS = LastMappingSymbols.lookup(Section);

  MCELFStreamer::changeSection(Section, Subsection);
}

void RISCVELFStreamer::emitInstruction(const MCInst &Inst,
                                       const MCSubtargetInfo &STI) {
  emitInstructionsMappingSymbol();
  noteVortexInstruction(Inst, STI);
  MCELFStreamer::emitInstruction(Inst, windowRelaxSTI(Inst, STI));
}

// Whether the linker could relax Inst other than as a call: the hi/lo and
// TP-relative relocations, and the PC-relative ones a linker may turn
// gp-relative.
static bool hasNonCallRelaxation(const MCInst &Inst) {
  for (const MCOperand &MO : Inst) {
    if (!MO.isExpr())
      continue;
    const auto *Expr = dyn_cast<RISCVMCExpr>(MO.getExpr());
    if (!Expr)
      continue;
    switch (Expr->getKind()) {
    case RISCVMCExpr::VK_RISCV_HI:
    case RISCVMCExpr::VK_RISCV_LO:
    case RISCVMCExpr::VK_RISCV_PCREL_HI:
    case RISCVMCExpr::VK_RISCV_PCREL_LO:
    case RISCVMCExpr::VK_RISCV_TPREL_HI:
    case RISCVMCExpr::VK_RISCV_TPREL_LO:
    case RISCVMCExpr::VK_RISCV_TPREL_ADD:
      return true;
    default:
      break;
    }
  }
  return false;
}

// Code built for register windows (-riscv-vortex-max-regs or .vortex_max_regs
// above 32) lets the linker relax its calls, and the instructions code
// generation checked (RISCV::VortexWindowRelaxChecked), only. A call runs with
// the windows at 0, and the window placement counts it as the jal it becomes.
// The other relaxations rewrite a register field to gp or tp (the lo12 of a
// hi/lo or TP-relative pair) or delete an instruction (its hi20, the tprel
// add): the field may be under a nonzero window, and the deleted instruction
// may be the one a vx_rpfx names, whose windows would pass to the next one.
// Assembly does not show which, so such an instruction is emitted without the
// relax feature: it carries no R_RISCV_RELAX and the linker leaves it as it
// is.
const MCSubtargetInfo &
RISCVELFStreamer::windowRelaxSTI(const MCInst &Inst,
                                 const MCSubtargetInfo &STI) {
  if (!STI.hasFeature(RISCV::FeatureRelax) ||
      !STI.hasFeature(RISCV::FeatureVendorXVortex) ||
      std::max(RISCV::getVortexMaxRegs(), VortexMaxRegs) <= 32)
    return STI;
  // An instruction emitted without the relax feature still sits in a section
  // whose calls the linker shrinks, so its fixups must stay relocations: a
  // %pcrel_hi to a label in the same section resolved here would be off by
  // the bytes the linker deletes. The relax feature forces relocations per
  // fragment; the module's features may lack it (llc without -mattr, LTO)
  // while the function has it, so force them for the whole object.
  static_cast<RISCVAsmBackend &>(getAssembler().getBackend()).setForceRelocs();
  // With compressed instructions a call may become a 2-byte c.jal: nothing
  // is relaxed.
  bool RVC = STI.hasFeature(RISCV::FeatureStdExtC) ||
             STI.hasFeature(RISCV::FeatureStdExtZca);
  if (!RVC && ((Inst.getFlags() & RISCV::VortexWindowRelaxChecked) ||
               !hasNonCallRelaxation(Inst)))
    return STI;
  std::unique_ptr<MCSubtargetInfo> &NoRelax = NoRelaxSTI[&STI];
  if (!NoRelax) {
    NoRelax = std::make_unique<MCSubtargetInfo>(STI);
    NoRelax->ToggleFeature(RISCV::FeatureRelax);
  }
  return *NoRelax;
}

void RISCVELFStreamer::emitBytes(StringRef Data) {
  emitDataMappingSymbol();
  noteVortexData(Data);
  MCELFStreamer::emitBytes(Data);
}

void RISCVELFStreamer::emitFill(const MCExpr &NumBytes, uint64_t FillValue,
                                SMLoc Loc) {
  emitDataMappingSymbol();
  noteVortexFill(FillValue & 0xff, 1);
  MCELFStreamer::emitFill(NumBytes, FillValue, Loc);
}

void RISCVELFStreamer::emitValueImpl(const MCExpr *Value, unsigned Size,
                                     SMLoc Loc) {
  emitDataMappingSymbol();
  // A value known now reaches emitBytes; one the linker resolves could be
  // any word, a window write included.
  int64_t Abs;
  if (inExecutableSection() &&
      !Value->evaluateAsAbsolute(Abs, getAssemblerPtr()))
    noteVortexWindow(7);
  MCELFStreamer::emitValueImpl(Value, Size, Loc);
}

void RISCVELFStreamer::emitFill(const MCExpr &NumValues, int64_t Size,
                                int64_t Expr, SMLoc Loc) {
  // A count known now emits each value through emitBytes.
  int64_t Count;
  if (!NumValues.evaluateAsAbsolute(Count, getAssemblerPtr()) && Size > 0)
    noteVortexFill(Expr, std::min<int64_t>(Size, 8));
  MCELFStreamer::emitFill(NumValues, Size, Expr, Loc);
}

void RISCVELFStreamer::emitValueToAlignment(Align Alignment, int64_t Value,
                                            unsigned ValueSize,
                                            unsigned MaxBytesToEmit) {
  noteVortexFill(Value, ValueSize);
  MCELFStreamer::emitValueToAlignment(Alignment, Value, ValueSize,
                                      MaxBytesToEmit);
}

void RISCVELFStreamer::emitValueToOffset(const MCExpr *Offset,
                                         unsigned char Value, SMLoc Loc) {
  noteVortexFill(Value, 1);
  MCELFStreamer::emitValueToOffset(Offset, Value, Loc);
}

// .note.vortex: how many registers per thread the object's code needs. Only
// a window write (vx_rwin or vx_rpfx) reaches a register above x31, so the
// count is the highest window any of them sets, found from the encoding of
// every instruction that can be one: the mnemonics, `.insn` and raw `.insn`
// words, whether from the compiler, inline asm, module asm or an assembler
// source. Register operands above x31 count too. Data in an executable
// section is scanned at every byte offset for a window write; a value only
// the linker knows counts as the highest window. The linker takes the most
// any input needs and checks the linked code again (lld).
bool RISCVELFStreamer::inExecutableSection() const {
  const MCSection *Sec = getCurrentSectionOnly();
  return Sec && (cast<MCSectionELF>(Sec)->getFlags() & ELF::SHF_EXECINSTR);
}

void RISCVELFStreamer::noteVortexWindow(unsigned Win) {
  VortexMaxWindow = std::max<int>(VortexMaxWindow, Win);
}

void RISCVELFStreamer::noteVortexInstruction(const MCInst &Inst,
                                             const MCSubtargetInfo &STI) {
  if (STI.hasFeature(RISCV::FeatureVendorXVortex))
    VortexCode = true;
  if (const MCSection *Sec = getCurrentSectionOnly())
    VortexDataTail.erase(Sec);

  switch (Inst.getOpcode()) {
  case RISCV::VX_RWIN:
  case RISCV::VX_RPFX:
  case RISCV::InsnR:
  case RISCV::InsnR4:
  case RISCV::InsnI:
  case RISCV::InsnI_Mem:
  case RISCV::InsnS:
  case RISCV::InsnB:
  case RISCV::InsnU:
  case RISCV::InsnJ:
  case RISCV::Insn32: {
    SmallVector<char, 8> Code;
    SmallVector<MCFixup, 2> Fixups;
    getAssembler().getEmitter().encodeInstruction(Inst, Code, Fixups, STI);
    if (Code.size() != 4)
      break;
    uint32_t Word = support::endian::read32le(Code.data());
    if (auto Win = RISCV::getVortexWindowWrite(Word))
      noteVortexWindow(*Win);
    // A custom-2 word with a field the linker fills (`.insn i 0x5b, 3, x7,
    // x7, %lo(sym)`) may become a window write to any window.
    else if ((Word & 0x7f) == 0x5b && !Fixups.empty())
      noteVortexWindow(7);
    break;
  }
  default:
    break;
  }

  const MCRegisterInfo &MRI = *getContext().getRegisterInfo();
  const MCRegisterClass &GPR = MRI.getRegClass(RISCV::GPRRegClassID);
  const MCRegisterClass &GPRF16 = MRI.getRegClass(RISCV::GPRF16RegClassID);
  const MCRegisterClass &GPRF32 = MRI.getRegClass(RISCV::GPRF32RegClassID);
  for (const MCOperand &MO : Inst) {
    if (!MO.isReg() || !MO.getReg())
      continue;
    // A register group (tuple) counts by each of its registers.
    for (MCRegister R : MRI.subregs_inclusive(MO.getReg()))
      if (GPR.contains(R) || GPRF16.contains(R) || GPRF32.contains(R))
        noteVortexWindow(MRI.getEncodingValue(R) >> 5);
  }
}

void RISCVELFStreamer::noteVortexData(StringRef Bytes) {
  if (!inExecutableSection() || Bytes.empty())
    return;
  SmallString<4> &Tail = VortexDataTail[getCurrentSectionOnly()];
  SmallString<64> Buf(Tail);
  Buf.append(Bytes);
  for (size_t I = 0; I + 4 <= Buf.size(); ++I)
    if (auto Win = RISCV::getVortexWindowWrite(
            support::endian::read32le(Buf.data() + I)))
      noteVortexWindow(*Win);
  Tail = StringRef(Buf).take_back(3);
}

// Fill and alignment bytes: two copies of the value hold every word the fill
// can form, with the data before it.
void RISCVELFStreamer::noteVortexFill(uint64_t Value, unsigned ValueSize) {
  if (!inExecutableSection() || ValueSize == 0 || ValueSize > 8)
    return;
  SmallString<16> Bytes;
  for (unsigned Copy = 0; Copy < 2; ++Copy)
    for (unsigned I = 0; I < ValueSize; ++I)
      Bytes.push_back(char(Value >> (8 * I)));
  noteVortexData(Bytes);
}

// The note the Vortex loader reads (sw/kernel/scripts/vxbin.py):
//   namesz = 7, descsz = 12, type = NT_VORTEX_REGS (1), name = "Vortex"
//   desc = { version (1), registers named (32 x windows),
//            registers the code was built for (-riscv-vortex-max-regs) }
// so that a device with fewer registers per thread refuses the kernel instead
// of running it with the wrong registers. Non-allocated, so the device image
// does not change. An object with XVortex code that names only x0..x31 and
// was built for 32 registers carries none: no note means 32.
void RISCVELFStreamer::emitVortexRegsNote() {
  if (!VortexCode)
    return;
  unsigned Named = 32 * (std::max(VortexMaxWindow, 0) + 1);
  unsigned BuiltFor =
      std::max({RISCV::getVortexMaxRegs(), VortexMaxRegs, Named});
  if (BuiltFor <= 32)
    return;
  MCSection *Note =
      getContext().getELFSection(".note.vortex", ELF::SHT_NOTE, /*Flags=*/0);
  pushSection();
  switchSection(Note);
  emitValueToAlignment(Align(4), 0, 1, 0);
  emitInt32(7);  // namesz
  emitInt32(12); // descsz
  emitInt32(1);  // NT_VORTEX_REGS
  emitBytes(StringRef("Vortex\0", 7));
  emitValueToAlignment(Align(4), 0, 1, 0);
  emitInt32(1); // version
  emitInt32(Named);
  emitInt32(BuiltFor);
  popSection();
}

namespace llvm {
MCELFStreamer *createRISCVELFStreamer(MCContext &C,
                                      std::unique_ptr<MCAsmBackend> MAB,
                                      std::unique_ptr<MCObjectWriter> MOW,
                                      std::unique_ptr<MCCodeEmitter> MCE) {
  RISCVELFStreamer *S =
      new RISCVELFStreamer(C, std::move(MAB), std::move(MOW), std::move(MCE));
  return S;
}
} // namespace llvm
