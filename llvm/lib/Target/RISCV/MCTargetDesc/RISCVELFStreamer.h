//===-- RISCVELFStreamer.h - RISC-V ELF Target Streamer ---------*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#ifndef LLVM_LIB_TARGET_RISCV_MCTARGETDESC_RISCVELFSTREAMER_H
#define LLVM_LIB_TARGET_RISCV_MCTARGETDESC_RISCVELFSTREAMER_H

#include "RISCVTargetStreamer.h"
#include "llvm/ADT/MapVector.h"
#include "llvm/MC/MCELFStreamer.h"
#include "llvm/MC/MCSubtargetInfo.h"

namespace llvm {

class RISCVELFStreamer : public MCELFStreamer {
  void reset() override;
  void emitDataMappingSymbol();
  void emitInstructionsMappingSymbol();
  void emitMappingSymbol(StringRef Name);

  enum ElfMappingSymbol { EMS_None, EMS_Instructions, EMS_Data };

  DenseMap<const MCSection *, ElfMappingSymbol> LastMappingSymbols;
  ElfMappingSymbol LastEMS = EMS_None;

  // Vortex register windows (.note.vortex): whether the object has XVortex
  // code; per executable section, the registers its instructions name
  // (highest encoding + 1) and the highest window a window write the compiler
  // did not account for sets or inline asm names (-1 for none), and whether
  // a value the linker fills may make a window write there; whether inline
  // asm is being assembled; and the last data bytes of each executable
  // section, which a window write in data may continue.
  struct VortexSectionRegs {
    unsigned Named = 0;
    int MaxWindow = -1;
    bool LinkTime = false;
  };
  bool VortexCode = false;
  MapVector<const MCSection *, VortexSectionRegs> VortexSections;
  bool VortexInlineAsm = false;
  unsigned VortexMaxRegs = 32; // .vortex_max_regs
  DenseMap<const MCSection *, SmallString<4>> VortexDataTail;
  // Each subtarget an instruction came with, without the relax feature.
  DenseMap<const MCSubtargetInfo *, std::unique_ptr<MCSubtargetInfo>>
      NoRelaxSTI;
  const MCSubtargetInfo &windowRelaxSTI(const MCInst &Inst,
                                        const MCSubtargetInfo &STI);
  bool inExecutableSection() const;
  VortexSectionRegs *vortexSection();
  void noteVortexWindow(unsigned Win);
  void noteVortexLinkTimeWindow();
  void noteVortexReg(unsigned Enc, unsigned Count = 1);
  void noteVortexInstruction(const MCInst &Inst, const MCSubtargetInfo &STI);
  void noteVortexData(StringRef Bytes);
  void noteVortexFill(uint64_t Value, unsigned ValueSize);

public:
  RISCVELFStreamer(MCContext &C, std::unique_ptr<MCAsmBackend> MAB,
                   std::unique_ptr<MCObjectWriter> MOW,
                   std::unique_ptr<MCCodeEmitter> MCE)
      : MCELFStreamer(C, std::move(MAB), std::move(MOW), std::move(MCE)) {}

  void changeSection(MCSection *Section, uint32_t Subsection) override;
  void emitInstruction(const MCInst &Inst, const MCSubtargetInfo &STI) override;
  void emitBytes(StringRef Data) override;
  void emitFill(const MCExpr &NumBytes, uint64_t FillValue, SMLoc Loc) override;
  void emitValueImpl(const MCExpr *Value, unsigned Size, SMLoc Loc) override;
  void emitFill(const MCExpr &NumValues, int64_t Size, int64_t Expr,
                SMLoc Loc) override;
  void emitValueToAlignment(Align Alignment, int64_t Value, unsigned ValueSize,
                            unsigned MaxBytesToEmit) override;
  void emitValueToOffset(const MCExpr *Offset, unsigned char Value,
                         SMLoc Loc) override;

  void setVortexCode() { VortexCode = true; }
  void setVortexInlineAsm(bool On) { VortexInlineAsm = On; }
  void setVortexMaxRegs(unsigned N) {
    VortexMaxRegs = std::max(VortexMaxRegs, N);
  }
  void emitVortexRegsNote();
};

class RISCVTargetELFStreamer : public RISCVTargetStreamer {
private:
  StringRef CurrentVendor;

  MCSection *AttributeSection = nullptr;

  void emitAttribute(unsigned Attribute, unsigned Value) override;
  void emitTextAttribute(unsigned Attribute, StringRef String) override;
  void emitIntTextAttribute(unsigned Attribute, unsigned IntValue,
                            StringRef StringValue) override;
  void finishAttributeSection() override;

  void reset() override;

public:
  RISCVELFStreamer &getStreamer();
  RISCVTargetELFStreamer(MCStreamer &S, const MCSubtargetInfo &STI);

  void emitDirectiveOptionPush() override;
  void emitDirectiveOptionPop() override;
  void emitDirectiveOptionPIC() override;
  void emitDirectiveOptionNoPIC() override;
  void emitDirectiveOptionRVC() override;
  void emitDirectiveOptionNoRVC() override;
  void emitDirectiveOptionRelax() override;
  void emitDirectiveOptionNoRelax() override;
  void emitDirectiveVariantCC(MCSymbol &Symbol) override;
  void emitDirectiveVortexMaxRegs(unsigned MaxRegs) override;
  void setVortexInlineAsm(bool On) override;

  void finish() override;
};

MCELFStreamer *createRISCVELFStreamer(MCContext &C,
                                      std::unique_ptr<MCAsmBackend> MAB,
                                      std::unique_ptr<MCObjectWriter> MOW,
                                      std::unique_ptr<MCCodeEmitter> MCE);
} // namespace llvm

#endif // LLVM_LIB_TARGET_RISCV_MCTARGETDESC_RISCVELFSTREAMER_H
