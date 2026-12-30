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

void RISCVTargetELFStreamer::setVortexInlineAsm(bool On) {
  getStreamer().setVortexInlineAsm(On);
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
  VortexSections.clear();
  VortexInlineAsm = false;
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
    noteVortexLinkTimeWindow();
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

// .note.vortex: how many registers per thread the object's code needs, never
// fewer than it uses (the hardware traps above the count). Only a window
// write (vx_rwin or vx_rpfx) reaches a register above x31, and the compiler
// names every register its code reaches as an operand: the count is the
// highest register any instruction names, plus one. A window write the
// compiler emitted (RISCV::VortexWindowExact) adds nothing more. Any other
// counts its whole window, up to 32 per window: from inline asm, module asm or
// an assembler source, as a mnemonic, `.insn` or a raw `.insn` word, as is a
// register inline asm names (its text runs with the windows at zero, so a
// register there says nothing exact). Data in an executable section is
// scanned at every byte offset for a window write; a value only the linker
// knows counts as the highest window. The linker takes the most any input
// needs and checks the linked code again (lld).
bool RISCVELFStreamer::inExecutableSection() const {
  const MCSection *Sec = getCurrentSectionOnly();
  return Sec && (cast<MCSectionELF>(Sec)->getFlags() & ELF::SHF_EXECINSTR);
}

// The counts of the current section, if it is executable: code elsewhere does
// not run.
RISCVELFStreamer::VortexSectionRegs *RISCVELFStreamer::vortexSection() {
  if (!inExecutableSection())
    return nullptr;
  return &VortexSections[getCurrentSectionOnly()];
}

void RISCVELFStreamer::noteVortexWindow(unsigned Win) {
  if (VortexSectionRegs *S = vortexSection())
    S->MaxWindow = std::max<int>(S->MaxWindow, Win);
}

// A word the linker fills may be a window write to any window: the highest
// window counts, and the section's note is version 1, so that the linker
// counts the linked word instead (lld).
void RISCVELFStreamer::noteVortexLinkTimeWindow() {
  noteVortexWindow(7);
  if (VortexSectionRegs *S = vortexSection())
    S->LinkTime = true;
}

// Count registers from encoding Enc on.
void RISCVELFStreamer::noteVortexReg(unsigned Enc, unsigned Count) {
  if (VortexInlineAsm)
    noteVortexWindow((Enc + Count - 1) / 32);
  else if (VortexSectionRegs *S = vortexSection())
    S->Named = std::max(S->Named, Enc + Count);
}

void RISCVELFStreamer::noteVortexInstruction(const MCInst &Inst,
                                             const MCSubtargetInfo &STI) {
  if (STI.hasFeature(RISCV::FeatureVendorXVortex))
    VortexCode = true;
  if (const MCSection *Sec = getCurrentSectionOnly())
    VortexDataTail.erase(Sec);
  // every section with code gets a count, if only x0..x31
  vortexSection();

  const MCRegisterInfo &MRI = *getContext().getRegisterInfo();
  switch (Inst.getOpcode()) {
  case RISCV::VX_RWIN:
  case RISCV::VX_RPFX:
    if ((Inst.getFlags() & RISCV::VortexWindowExact) && !VortexInlineAsm)
      break;
    [[fallthrough]];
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
      noteVortexLinkTimeWindow();
    break;
  }
  // The assembler forms of the tensor core's group operations name the first
  // register of a group whose size is an immediate. A TMEM transfer moves n
  // registers. A WGMMA's accumulator is 8, 16 or 32 registers (flags bits
  // 2:1; the reserved code counts 32), and its A fragment in registers (flags
  // bit 3 clear) is x56..x59.
  case RISCV::VX_TMEM_LD:
  case RISCV::VX_TMEM_LDF:
  case RISCV::VX_TMEM_ST:
  case RISCV::VX_TMEM_STF:
    if (Inst.getOperand(0).isReg() && Inst.getOperand(2).isImm())
      noteVortexReg(MRI.getEncodingValue(Inst.getOperand(0).getReg()),
                    Inst.getOperand(2).getImm());
    break;
  case RISCV::VX_WGMMA: {
    if (!Inst.getOperand(2).isImm())
      break;
    unsigned Flags = Inst.getOperand(2).getImm();
    unsigned SizeCode = (Flags >> 1) & 3;
    if (Inst.getOperand(0).isReg())
      noteVortexReg(MRI.getEncodingValue(Inst.getOperand(0).getReg()),
                    SizeCode < 3 ? 8u << SizeCode : 32);
    if (!(Flags & 8))
      noteVortexReg(56, 4);
    break;
  }
  default:
    break;
  }

  const MCRegisterClass &GPR = MRI.getRegClass(RISCV::GPRRegClassID);
  const MCRegisterClass &GPRF16 = MRI.getRegClass(RISCV::GPRF16RegClassID);
  const MCRegisterClass &GPRF32 = MRI.getRegClass(RISCV::GPRF32RegClassID);
  for (const MCOperand &MO : Inst) {
    if (!MO.isReg() || !MO.getReg())
      continue;
    // A register group (tuple) counts by each of its registers.
    for (MCRegister R : MRI.subregs_inclusive(MO.getReg()))
      if (GPR.contains(R) || GPRF16.contains(R) || GPRF32.contains(R))
        noteVortexReg(MRI.getEncodingValue(R));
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
//   desc = { version (2), registers named (exact, at least 32),
//            registers the code was built for (-riscv-vortex-max-regs) }
// so that a device with fewer registers per thread refuses the kernel instead
// of running it with the wrong registers, and a warp gets as many registers
// as its code names. Version 1 counts 32 per window: a section with a word
// the linker fills that may be a window write gets one, as only the linked
// word tells (the linker then counts the section's windows). An object has one
// note
// per executable section, linked to it (SHF_LINK_ORDER, in its group), so
// that the linker counts only the code it keeps (--gc-sections, COMDAT); the
// linker writes one note for the output. Non-allocated, so the device image
// does not change. A section of XVortex code that names only x0..x31, in an
// object built for 32 registers, has none: no note means 32.
void RISCVELFStreamer::emitVortexRegsNote() {
  if (!VortexCode)
    return;
  for (auto &[Sec, Regs] : VortexSections) {
    unsigned Named = std::max(
        {32u, Regs.Named, 32 * unsigned(std::max(Regs.MaxWindow, 0) + 1)});
    unsigned BuiltFor =
        std::max({RISCV::getVortexMaxRegs(), VortexMaxRegs, Named});
    if (BuiltFor <= 32)
      continue;
    const auto &Text = cast<MCSectionELF>(*Sec);
    unsigned Flags = ELF::SHF_LINK_ORDER;
    StringRef Group;
    if (const MCSymbol *G = Text.getGroup()) {
      Group = G->getName();
      Flags |= ELF::SHF_GROUP;
    }
    MCSection *Note = getContext().getELFSection(
        ".note.vortex", ELF::SHT_NOTE, Flags, 0, Group, /*IsComdat=*/true,
        Text.getUniqueID(), cast<MCSymbolELF>(Text.getBeginSymbol()));
    pushSection();
    switchSection(Note);
    emitValueToAlignment(Align(4), 0, 1, 0);
    emitInt32(7);  // namesz
    emitInt32(12); // descsz
    emitInt32(1);  // NT_VORTEX_REGS
    emitBytes(StringRef("Vortex\0", 7));
    emitValueToAlignment(Align(4), 0, 1, 0);
    emitInt32(Regs.LinkTime ? 1 : 2); // version
    emitInt32(Named);
    emitInt32(BuiltFor);
    popSection();
  }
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
