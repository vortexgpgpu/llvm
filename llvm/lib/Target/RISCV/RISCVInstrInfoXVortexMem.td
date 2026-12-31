//===-- RISCVInstrInfoXVortexMem.td - Vortex wide accesses -*- tablegen -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// Wide loads and stores of the Vortex GPU (custom-3):
//
//   vx_flw.d fd, imm12(rs1)    I-type, funct3 3: fd, fd+1    <- 2 words
//   vx_flw.q fd, imm12(rs1)    I-type, funct3 4: fd..fd+3    <- 4 words
//   vx_fsw.d fs2, imm12(rs1)   S-type, funct3 5: 2 words <- fs2, fs2+1
//   vx_fsw.q fs2, imm12(rs1)   S-type, funct3 6: 4 words <- fs2..fs2+3
//
// Each is exactly its sequence of flw/fsw: word k at rs1 + imm12 + 4k to or
// from register fd/fs2 + k, at any address, with 4-byte alignment. The
// register is an aligned FPR32 group (FPRG2 / FPRG4) and imm12 a multiple of
// 8 (.d) or 16 (.q), so the hardware expands the macro-op without an adder.
// Defined on RV32 with FLEN 32 by the xvortexldstwide extension. Selected for
// v2f32 / v4f32 loads and stores.
//
//===----------------------------------------------------------------------===//

// A 12-bit signed immediate that is a multiple of 8 / 16.
class VXSImm12LsbZero<int LsbZeros, string Suffix>
    : RISCVOp, ImmLeaf<XLenVT, "return isShiftedInt<" # !sub(12, LsbZeros) #
                               ", " # LsbZeros # ">(Imm);"> {
  let ParserMatchClass = SImmAsmOperand<12, Suffix>;
  let EncoderMethod = "getImmOpValue";
  let DecoderMethod = "decodeSImmOperandLsbZero<12, " # LsbZeros # ">";
  let MCOperandPredicate = "int64_t Imm; return MCOp.evaluateAsConstantImm(Imm) && "
                           "isShiftedInt<" # !sub(12, LsbZeros) # ", " #
                           LsbZeros # ">(Imm);";
  let OperandType = "OPERAND_SIMM12_" # !toupper(Suffix);
}

def simm12_lsb000 : VXSImm12LsbZero<3, "Lsb000">;
def simm12_lsb0000 : VXSImm12LsbZero<4, "Lsb0000">;

// Base register plus an offset folded only when it is a multiple of 8 / 16.
def AddrRegImmLsb000 : ComplexPattern<iPTR, 2, "SelectAddrRegImmLsb000">;
def AddrRegImmLsb0000 : ComplexPattern<iPTR, 2, "SelectAddrRegImmLsb0000">;

def SDT_RISCVVXFlw : SDTypeProfile<1, 1, [SDTCisVec<0>, SDTCisPtrTy<1>]>;
def SDT_RISCVVXFsw : SDTypeProfile<0, 2, [SDTCisVec<0>, SDTCisPtrTy<1>]>;
def riscv_vx_flw : SDNode<"RISCVISD::VX_FLW", SDT_RISCVVXFlw,
                          [SDNPHasChain, SDNPMayLoad, SDNPMemOperand]>;
def riscv_vx_fsw : SDNode<"RISCVISD::VX_FSW", SDT_RISCVVXFsw,
                          [SDNPHasChain, SDNPMayStore, SDNPMemOperand]>;

let hasSideEffects = 0, mayLoad = 1, mayStore = 0 in
class VXFlwWide<bits<3> funct3, string opcodestr, RegisterClass rty,
                DAGOperand immty>
    : RVInstI<funct3, OPC_CUSTOM_3, (outs rty:$rd),
              (ins GPRMem:$rs1, immty:$imm12), opcodestr,
              "$rd, ${imm12}(${rs1})">,
      Sched<[WriteFLD32, ReadFMemBase]>;

let hasSideEffects = 0, mayLoad = 0, mayStore = 1 in
class VXFswWide<bits<3> funct3, string opcodestr, RegisterClass rty,
                DAGOperand immty>
    : RVInstS<funct3, OPC_CUSTOM_3, (outs),
              (ins rty:$rs2, GPRMem:$rs1, immty:$imm12), opcodestr,
              "$rs2, ${imm12}(${rs1})">,
      Sched<[WriteFST32, ReadFStoreData, ReadFMemBase]>;

// FLEN 32: the registers are 32-bit FP registers.
def NoStdExtD : Predicate<"!Subtarget->hasStdExtD()">,
                AssemblerPredicate<(all_of (not FeatureStdExtD)),
                                   "FLEN 32 ('D' disabled)">;

let Predicates = [HasVendorXVortexLdstWide, HasStdExtF, NoStdExtD, IsRV32] in {
let DecoderNamespace = "XVortex" in {
def VX_FLW_D : VXFlwWide<0b011, "vx_flw.d", FPRG2, simm12_lsb000>;
def VX_FLW_Q : VXFlwWide<0b100, "vx_flw.q", FPRG4, simm12_lsb0000>;
def VX_FSW_D : VXFswWide<0b101, "vx_fsw.d", FPRG2, simm12_lsb000>;
def VX_FSW_Q : VXFswWide<0b110, "vx_fsw.q", FPRG4, simm12_lsb0000>;
}

def : Pat<(v2f32 (riscv_vx_flw
                     (AddrRegImmLsb000 (XLenVT GPR:$rs1), simm12_lsb000:$imm12))),
          (VX_FLW_D GPR:$rs1, simm12_lsb000:$imm12)>;
def : Pat<(v4f32 (riscv_vx_flw
                     (AddrRegImmLsb0000 (XLenVT GPR:$rs1), simm12_lsb0000:$imm12))),
          (VX_FLW_Q GPR:$rs1, simm12_lsb0000:$imm12)>;
def : Pat<(riscv_vx_fsw (v2f32 FPRG2:$rs2),
                        (AddrRegImmLsb000 (XLenVT GPR:$rs1), simm12_lsb000:$imm12)),
          (VX_FSW_D FPRG2:$rs2, GPR:$rs1, simm12_lsb000:$imm12)>;
def : Pat<(riscv_vx_fsw (v4f32 FPRG4:$rs2),
                        (AddrRegImmLsb0000 (XLenVT GPR:$rs1), simm12_lsb0000:$imm12)),
          (VX_FSW_Q FPRG4:$rs2, GPR:$rs1, simm12_lsb0000:$imm12)>;
} // Predicates = [HasVendorXVortexLdstWide, HasStdExtF, NoStdExtD, IsRV32]

// FP in x registers ('F' disabled): Zfinx keeps f32 values in GPRs.
def NoStdExtF : Predicate<"!Subtarget->hasStdExtF()">,
                AssemblerPredicate<(all_of (not FeatureStdExtF)),
                                   "FP in x registers ('F' disabled)">;

// Zfinx: the same accesses to aligned x-register groups (GPRG2 / GPRG4). With
// register windows the instruction field names the group's first register in
// its window, so a group above x31 is one window requirement of its field.
let Predicates = [HasVendorXVortexLdstWide, HasStdExtZfinx, NoStdExtF, IsRV32] in {
let DecoderNamespace = "XVortexZfinx" in {
def VX_FLW_D_INX : VXFlwWide<0b011, "vx_flw.d", GPRG2, simm12_lsb000>;
def VX_FLW_Q_INX : VXFlwWide<0b100, "vx_flw.q", GPRG4, simm12_lsb0000>;
def VX_FSW_D_INX : VXFswWide<0b101, "vx_fsw.d", GPRG2, simm12_lsb000>;
def VX_FSW_Q_INX : VXFswWide<0b110, "vx_fsw.q", GPRG4, simm12_lsb0000>;
}

def : Pat<(v2f32 (riscv_vx_flw
                     (AddrRegImmLsb000 (XLenVT GPR:$rs1), simm12_lsb000:$imm12))),
          (VX_FLW_D_INX GPR:$rs1, simm12_lsb000:$imm12)>;
def : Pat<(v4f32 (riscv_vx_flw
                     (AddrRegImmLsb0000 (XLenVT GPR:$rs1), simm12_lsb0000:$imm12))),
          (VX_FLW_Q_INX GPR:$rs1, simm12_lsb0000:$imm12)>;
def : Pat<(riscv_vx_fsw (v2f32 GPRG2:$rs2),
                        (AddrRegImmLsb000 (XLenVT GPR:$rs1), simm12_lsb000:$imm12)),
          (VX_FSW_D_INX GPRG2:$rs2, GPR:$rs1, simm12_lsb000:$imm12)>;
def : Pat<(riscv_vx_fsw (v4f32 GPRG4:$rs2),
                        (AddrRegImmLsb0000 (XLenVT GPR:$rs1), simm12_lsb0000:$imm12)),
          (VX_FSW_Q_INX GPRG4:$rs2, GPR:$rs1, simm12_lsb0000:$imm12)>;

// The llvm.riscv.vx.flw.wide/fsw.wide intrinsics: x-register groups of XLen
// lanes, which are legal whether or not the f32 vectors are.
def : Pat<(v2i32 (int_riscv_vx_flw_wide
                     (AddrRegImmLsb000 (XLenVT GPR:$rs1), simm12_lsb000:$imm12))),
          (VX_FLW_D_INX GPR:$rs1, simm12_lsb000:$imm12)>;
def : Pat<(v4i32 (int_riscv_vx_flw_wide
                     (AddrRegImmLsb0000 (XLenVT GPR:$rs1), simm12_lsb0000:$imm12))),
          (VX_FLW_Q_INX GPR:$rs1, simm12_lsb0000:$imm12)>;
def : Pat<(int_riscv_vx_fsw_wide (v2i32 GPRG2:$rs2),
              (AddrRegImmLsb000 (XLenVT GPR:$rs1), simm12_lsb000:$imm12)),
          (VX_FSW_D_INX GPRG2:$rs2, GPR:$rs1, simm12_lsb000:$imm12)>;
def : Pat<(int_riscv_vx_fsw_wide (v4i32 GPRG4:$rs2),
              (AddrRegImmLsb0000 (XLenVT GPR:$rs1), simm12_lsb0000:$imm12)),
          (VX_FSW_Q_INX GPRG4:$rs2, GPR:$rs1, simm12_lsb0000:$imm12)>;
} // Predicates = [HasVendorXVortexLdstWide, HasStdExtZfinx, NoStdExtF, IsRV32]

// Zfinx keeps an f32 vector in the GPR group class of the XLen vector of its
// size (with the register tuples), so a bitcast between them is no
// instruction.
multiclass VXGroupBitcast<ValueType IntVT, ValueType FPVT, RegisterClass RC> {
  def : Pat<(FPVT (bitconvert (IntVT RC:$rs))), (FPVT RC:$rs)>;
  def : Pat<(IntVT (bitconvert (FPVT RC:$rs))), (IntVT RC:$rs)>;
}
let Predicates = [HasVendorXVortex, HasStdExtZfinx, NoStdExtF, IsRV32] in {
defm : VXGroupBitcast<v2i32, v2f32, GPRG2>;
defm : VXGroupBitcast<v4i32, v4f32, GPRG4>;
defm : VXGroupBitcast<v8i32, v8f32, GPRG8>;
}

// Spill and reload of the XVortex register groups. Each stays one instruction
// through register allocation, so the group's live interval is one def or
// use, and RISCVExpandPseudo splits it into one scalar access per register.
multiclass VXGroupSpill<RegisterClass RC, int NumRegs> {
  let mayLoad = 0, mayStore = 1, Size = !mul(NumRegs, 4) in
  def _SPILL : Pseudo<(outs), (ins RC:$rs2, GPR:$rs1, simm12:$imm12), []>;
  let mayLoad = 1, mayStore = 0, Size = !mul(NumRegs, 4) in
  def _RELOAD : Pseudo<(outs RC:$rd), (ins GPR:$rs1, simm12:$imm12), []>;
}

let hasSideEffects = 0 in {
defm PseudoVX_GPRG2 : VXGroupSpill<GPRG2, 2>;
defm PseudoVX_GPRG4 : VXGroupSpill<GPRG4A2, 4>;
defm PseudoVX_GPRG8 : VXGroupSpill<GPRG8A2, 8>;
defm PseudoVX_GPRG16 : VXGroupSpill<GPRG16, 16>;
defm PseudoVX_GPRG32 : VXGroupSpill<GPRG32, 32>;
defm PseudoVX_FPRG2 : VXGroupSpill<FPRG2, 2>;
defm PseudoVX_FPRG4 : VXGroupSpill<FPRG4, 4>;
defm PseudoVX_FPRG8 : VXGroupSpill<FPRG8, 8>;
}

//===----------------------------------------------------------------------===//
// Matrix loads and stores (custom-3)
//===----------------------------------------------------------------------===//
//
//   vx_ldm fd, imm12(rs1)      I-type, funct3 0
//   vx_stm fs2, imm12(rs1)     S-type, funct3 2
//
// move a warp's matrix fragment of NR = 4 or 8 registers from fd/fs2 on, in
// the fragment register order of the warp MMA, between registers and the J =
// 2 or 4 row groups whose lane addresses are the J registers from rs1 (a
// multiple of J). imm12[2:0] is the fragment shape, imm12[11:3] a byte
// offset. Each field names its whole group, so under register windows a group
// is a run of consecutive registers of one window.
//
// The definitions with plain GPR operands are the assembler's. The
// codegen-only ones take the groups as register tuples (GPRG2/4/8), so the
// register allocator picks each group and the window passes see its window in
// the tuple's encoding. They are selected for llvm.riscv.vx.ldm/stm.

let Predicates = [HasVendorXVortex], DecoderNamespace = "XVortex" in {
let hasSideEffects = 0, mayLoad = 1, mayStore = 0 in
def VX_LDM : RVInstI<0b000, OPC_CUSTOM_3, (outs GPR:$rd),
                     (ins GPRMem:$rs1, simm12:$imm12), "vx_ldm",
                     "$rd, ${imm12}(${rs1})">,
             Sched<[WriteLDW, ReadMemBase]>;
let hasSideEffects = 0, mayLoad = 0, mayStore = 1 in
def VX_STM : RVInstS<0b010, OPC_CUSTOM_3, (outs),
                     (ins GPR:$rs2, GPRMem:$rs1, simm12:$imm12), "vx_stm",
                     "$rs2, ${imm12}(${rs1})">,
             Sched<[WriteSTW, ReadStoreData, ReadMemBase]>;
} // Predicates = [HasVendorXVortex], DecoderNamespace = "XVortex"

// vx_ldm is a macro-op of one load per fragment register, each reading its
// row group's address register: the fragment may not overlap the addresses.
let hasSideEffects = 0, mayLoad = 1, mayStore = 0, isCodeGenOnly = 1,
    Constraints = "@earlyclobber $rd" in
class VXLdmGroup<RegisterClass FragRC, RegisterClass AddrRC>
    : RVInstI<0b000, OPC_CUSTOM_3, (outs FragRC:$rd),
              (ins AddrRC:$rs1, simm12:$imm12), "vx_ldm",
              "$rd, ${imm12}(${rs1})">,
      Sched<[WriteLDW, ReadMemBase]>;

let hasSideEffects = 0, mayLoad = 0, mayStore = 1, isCodeGenOnly = 1 in
class VXStmGroup<RegisterClass FragRC, RegisterClass AddrRC>
    : RVInstS<0b010, OPC_CUSTOM_3, (outs),
              (ins FragRC:$rs2, AddrRC:$rs1, simm12:$imm12), "vx_stm",
              "$rs2, ${imm12}(${rs1})">,
      Sched<[WriteSTW, ReadStoreData, ReadMemBase]>;

multiclass VXLdmStmPat<ValueType FragVT, RegisterClass FragRC,
                       ValueType AddrVT, RegisterClass AddrRC,
                       Instruction Ldm, Instruction Stm> {
  def : Pat<(FragVT (int_riscv_vx_ldm (AddrVT AddrRC:$rs1), timm:$imm)),
            (Ldm AddrRC:$rs1, timm:$imm)>;
  def : Pat<(int_riscv_vx_stm (FragVT FragRC:$rs2), (AddrVT AddrRC:$rs1),
                              timm:$imm),
            (Stm FragRC:$rs2, AddrRC:$rs1, timm:$imm)>;
}

let Predicates = [HasVendorXVortex, IsRV32] in {
// VX_LDM<NR>_J<J>: NR fragment registers, J address registers. The hardware
// adds each register's offset to the field (VX_uop_packld, SimX frag_reg),
// so a fragment may start at any base whose run stays in its window: an
// 8-register fragment takes any even base (GPRG8A2), which holds every TCU
// fragment class (an A at 2 mod 4, a C/D at 0 mod 4 above x31), so the
// allocator can load and store a fragment where the MMA reads it.
def VX_LDM4_J2 : VXLdmGroup<GPRG4, GPRG2>;
def VX_LDM4_J4 : VXLdmGroup<GPRG4, GPRG4>;
def VX_LDM8_J2 : VXLdmGroup<GPRG8A2, GPRG2>;
def VX_LDM8_J4 : VXLdmGroup<GPRG8A2, GPRG4>;
def VX_STM4_J2 : VXStmGroup<GPRG4, GPRG2>;
def VX_STM4_J4 : VXStmGroup<GPRG4, GPRG4>;
def VX_STM8_J2 : VXStmGroup<GPRG8A2, GPRG2>;
def VX_STM8_J4 : VXStmGroup<GPRG8A2, GPRG4>;

defm : VXLdmStmPat<v4i32, GPRG4, v2i32, GPRG2, VX_LDM4_J2, VX_STM4_J2>;
defm : VXLdmStmPat<v4i32, GPRG4, v4i32, GPRG4, VX_LDM4_J4, VX_STM4_J4>;
defm : VXLdmStmPat<v8i32, GPRG8A2, v2i32, GPRG2, VX_LDM8_J2, VX_STM8_J2>;
defm : VXLdmStmPat<v8i32, GPRG8A2, v4i32, GPRG4, VX_LDM8_J4, VX_STM8_J4>;
} // Predicates = [HasVendorXVortex, IsRV32]

// On RV64 a fragment register lane holds two 32-bit fragment words (the
// packed TCU layout, XB = 8), so the fragment and address lanes are i64. A
// 4-register fragment takes any even base (GPRG4A2) as well, which holds the
// packed A at 2 mod 4 and the packed B and C at 0 mod 4; a 2-register one is
// the packed B of the one-sub-block shapes (NT 16, 4). An 8-register one is a
// sparse fragment (shapes 1 and 3), which stays unpacked on RV64.
// The intrinsics' immediate is an i32; the instruction's simm12 is XLenVT.
def VXLdmImmXLen : SDNodeXForm<timm, [{
  return CurDAG->getTargetConstant(N->getSExtValue(), SDLoc(N),
                                   Subtarget->getXLenVT());
}]>;

multiclass VXLdmStmPat64<ValueType FragVT, RegisterClass FragRC,
                         ValueType AddrVT, RegisterClass AddrRC,
                         Instruction Ldm, Instruction Stm> {
  def : Pat<(FragVT (int_riscv_vx_ldm (AddrVT AddrRC:$rs1), timm:$imm)),
            (Ldm AddrRC:$rs1, (VXLdmImmXLen timm:$imm))>;
  def : Pat<(int_riscv_vx_stm (FragVT FragRC:$rs2), (AddrVT AddrRC:$rs1),
                              timm:$imm),
            (Stm FragRC:$rs2, AddrRC:$rs1, (VXLdmImmXLen timm:$imm))>;
}

let Predicates = [HasVendorXVortex, IsRV64] in {
def VX_LDM2_J2_RV64 : VXLdmGroup<GPRG2, GPRG2>;
def VX_LDM2_J4_RV64 : VXLdmGroup<GPRG2, GPRG4>;
def VX_LDM4_J2_RV64 : VXLdmGroup<GPRG4A2, GPRG2>;
def VX_LDM4_J4_RV64 : VXLdmGroup<GPRG4A2, GPRG4>;
def VX_LDM8_J2_RV64 : VXLdmGroup<GPRG8A2, GPRG2>;
def VX_LDM8_J4_RV64 : VXLdmGroup<GPRG8A2, GPRG4>;
def VX_STM2_J2_RV64 : VXStmGroup<GPRG2, GPRG2>;
def VX_STM2_J4_RV64 : VXStmGroup<GPRG2, GPRG4>;
def VX_STM4_J2_RV64 : VXStmGroup<GPRG4A2, GPRG2>;
def VX_STM4_J4_RV64 : VXStmGroup<GPRG4A2, GPRG4>;
def VX_STM8_J2_RV64 : VXStmGroup<GPRG8A2, GPRG2>;
def VX_STM8_J4_RV64 : VXStmGroup<GPRG8A2, GPRG4>;

defm : VXLdmStmPat64<v2i64, GPRG2, v2i64, GPRG2, VX_LDM2_J2_RV64, VX_STM2_J2_RV64>;
defm : VXLdmStmPat64<v2i64, GPRG2, v4i64, GPRG4, VX_LDM2_J4_RV64, VX_STM2_J4_RV64>;
defm : VXLdmStmPat64<v4i64, GPRG4A2, v2i64, GPRG2, VX_LDM4_J2_RV64, VX_STM4_J2_RV64>;
defm : VXLdmStmPat64<v4i64, GPRG4A2, v4i64, GPRG4, VX_LDM4_J4_RV64, VX_STM4_J4_RV64>;
defm : VXLdmStmPat64<v8i64, GPRG8A2, v2i64, GPRG2, VX_LDM8_J2_RV64, VX_STM8_J2_RV64>;
defm : VXLdmStmPat64<v8i64, GPRG8A2, v4i64, GPRG4, VX_LDM8_J4_RV64, VX_STM8_J4_RV64>;
} // Predicates = [HasVendorXVortex, IsRV64]
