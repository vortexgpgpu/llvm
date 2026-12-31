// Vortex instructions definitions

def RISCV_CUSTOM0 : RISCVOpcode<"CUSTOM0", 0b0001011>;   // 0x0B
def RISCV_CUSTOM1 : RISCVOpcode<"CUSTOM1", 0b0101011>;   // 0x2B
def RISCV_CUSTOM2 : RISCVOpcode<"CUSTOM2", 0b1011011>;   // 0x5B
def RISCV_CUSTOM3 : RISCVOpcode<"CUSTOM3", 0b1111011>;   // 0x7B

let hasSideEffects = 1, mayStore = 0 , mayLoad = 0 in {

def VX_TMC : RVInstR<0, 0, RISCV_CUSTOM0, (outs), (ins GPR:$rs1), "vx_tmc", "$rs1">, Sched<[]> {
    let rd  = 0;
    let rs2 = 0;
}

def VX_WSPAWN : RVInstR<0, 1, RISCV_CUSTOM0, (outs), (ins GPR:$rs1, GPR:$rs2), "vx_wspawn", "$rs1, $rs2">, Sched<[]> {
    let rd = 0;
}

def VX_SPLIT : RVInstR<0, 2, RISCV_CUSTOM0, (outs GPR:$rd), (ins GPR:$rs1), "vx_split", "$rd, $rs1">, Sched<[]> {
    let rs2 = 0;
}

def VX_SPLIT_N : RVInstR<0, 2, RISCV_CUSTOM0, (outs GPR:$rd), (ins GPR:$rs1), "vx_split_n", "$rd, $rs1">, Sched<[]> {
    let rs2 = 1;
}

// A join is where the lanes its split parted meet again: the first lane group
// to reach it hands the warp to the other group, and only the last one carries
// on past it, with every lane. Code that follows a join therefore runs once,
// for all of them, only if every group reaches the same join. A copy of the
// join block in each predecessor (tail duplication) gives each group its own
// join: the first group's copy switches away and its lanes never run what
// follows it there -- such as the reloads the register allocator put after it.
def VX_JOIN : RVInstR<0, 3, RISCV_CUSTOM0, (outs), (ins GPR:$rs1), "vx_join", "$rs1">, Sched<[]> {
    let rd  = 0;
    let rs2 = 0;
    let isNotDuplicable = 1;
}

def VX_BAR : RVInstR<0, 4, RISCV_CUSTOM0, (outs), (ins GPR:$rs1, GPR:$rs2), "vx_bar", "$rs1, $rs2">, Sched<[]> {
    let rd = 0;
    let isBarrier = 1;
}

def VX_PRED : RVInstR<0, 5, RISCV_CUSTOM0, (outs), (ins GPR:$rs1, GPR:$rs2), "vx_pred", "$rs1, $rs2">, Sched<[]> {
    let rd = 0;
}

def VX_PRED_N : RVInstR<0, 5, RISCV_CUSTOM0, (outs), (ins GPR:$rs1, GPR:$rs2), "vx_pred_n", "$rs1, $rs2">, Sched<[]> {
    let rd = 1;
}

def VX_RAST : RVInstR<1, 0, RISCV_CUSTOM0, (outs GPR:$rd), (ins), "vx_rast", "">, Sched<[]> {
    let rs1 = 0;
    let rs2 = 0;
}

def VX_TEX : RVInstR4<0, 0, RISCV_CUSTOM1, (outs GPR:$rd), (ins GPR:$rs1, GPR:$rs2, GPR:$rs3), "vx_tex", "$rd, $rs1, $rs2, $rs3">, Sched<[]> {}

def VX_ROP : RVInstR4<0, 1, RISCV_CUSTOM1, (outs), (ins GPR:$rs1, GPR:$rs2, GPR:$rs3), "vx_rop", "$rs1, $rs2, $rs3">, Sched<[]> {
    let rd = 0;
}

}

// Register windows: sets the warp's window for the rd, rs1, rs2 and rs3 fields.
// Each window sits in the low bits of its own field, rs3's in funct3.
let Predicates = [HasVendorXVortex], DecoderNamespace = "XVortex" in {
let hasSideEffects = 1, mayStore = 0, mayLoad = 0 in
def VX_RWIN : RVInst<(outs), (ins uimm3:$wrd, uimm3:$wrs1, uimm3:$wrs2, uimm3:$wrs3),
                     "vx_rwin", "$wrd, $wrs1, $wrs2, $wrs3", [], InstFormatR>, Sched<[]> {
  bits<3> wrd;
  bits<3> wrs1;
  bits<3> wrs2;
  bits<3> wrs3;
  let Inst{31-25} = 0b0000001;
  let Inst{24-23} = 0;
  let Inst{22-20} = wrs2;
  let Inst{19-18} = 0;
  let Inst{17-15} = wrs1;
  let Inst{14-12} = wrs3;
  let Inst{11-10} = 0;
  let Inst{9-7} = wrd;
  let Inst{6-0} = RISCV_CUSTOM2.Value;
}

// One-shot prefix (funct7 2) with the same layout: the windows of the next
// instruction only, after which the warp's windows apply again.
let hasSideEffects = 1, mayStore = 0, mayLoad = 0 in
def VX_RPFX : RVInst<(outs), (ins uimm3:$wrd, uimm3:$wrs1, uimm3:$wrs2, uimm3:$wrs3),
                     "vx_rpfx", "$wrd, $wrs1, $wrs2, $wrs3", [], InstFormatR>, Sched<[]> {
  bits<3> wrd;
  bits<3> wrs1;
  bits<3> wrs2;
  bits<3> wrs3;
  let Inst{31-25} = 0b0000010;
  let Inst{24-23} = 0;
  let Inst{22-20} = wrs2;
  let Inst{19-18} = 0;
  let Inst{17-15} = wrs1;
  let Inst{14-12} = wrs3;
  let Inst{11-10} = 0;
  let Inst{9-7} = wrd;
  let Inst{6-0} = RISCV_CUSTOM2.Value;
}
} // Predicates = [HasVendorXVortex], DecoderNamespace = "XVortex"

def VX_MOV : Pseudo<(outs GPR:$dst), (ins GPR:$src), [], "vx_mov", "$dst, $src"> {}

// A divergent loop exit from before register allocation until branch
// relaxation: its vx_pred[_n]s and the exit branch as one terminator, so that
// the copies, spills and reloads placed at the end of the block run before the
// vx_preds (VortexBranchDivergence2 modes 0 and 2). Operands: the branch
// (0 BEQ, 1 BNE) and its two registers, then for each vx_pred in order its
// kind (0 vx_pred, 1 vx_pred_n), condition and mask, then the target block;
// the vx_preds' clobbers, early.
let isBranch = 1, isTerminator = 1, hasSideEffects = 1, mayLoad = 0,
    mayStore = 0, isCodeGenOnly = 1 in
def PseudoVX_PRED_BR : Pseudo<(outs), (ins variable_ops), []>;

def CSR_NT : SysReg<"nt", 0xFC0>;
def CSR_NW : SysReg<"nw", 0xFC1>;
def CSR_NC : SysReg<"nc", 0xFC2>;
def CSR_NG : SysReg<"ng", 0xFC3>;
def CSR_TID : SysReg<"tid", 0xCC0>;
def CSR_WID : SysReg<"wid", 0xCC1>;
def CSR_CID : SysReg<"cid", 0xCC2>;
def CSR_GID : SysReg<"gid", 0xCC3>;
def CSR_TMASK : SysReg<"tmask", 0xCC4>;

def : Pat<(int_riscv_vx_tid_i32), (CSRRS CSR_TID.Encoding, (XLenVT X0))>;
def : Pat<(int_riscv_vx_tid_i64), (CSRRS CSR_TID.Encoding, (XLenVT X0))>;

def : Pat<(int_riscv_vx_wid_i32), (CSRRS CSR_WID.Encoding, (XLenVT X0))>;
def : Pat<(int_riscv_vx_wid_i64), (CSRRS CSR_WID.Encoding, (XLenVT X0))>;

def : Pat<(int_riscv_vx_cid_i32), (CSRRS CSR_CID.Encoding, (XLenVT X0))>;
def : Pat<(int_riscv_vx_cid_i64), (CSRRS CSR_CID.Encoding, (XLenVT X0))>;

def : Pat<(int_riscv_vx_nt_i32), (CSRRS CSR_NT.Encoding, (XLenVT X0))>;
def : Pat<(int_riscv_vx_nt_i64), (CSRRS CSR_NT.Encoding, (XLenVT X0))>;

def : Pat<(int_riscv_vx_nw_i32), (CSRRS CSR_NW.Encoding, (XLenVT X0))>;
def : Pat<(int_riscv_vx_nw_i64), (CSRRS CSR_NW.Encoding, (XLenVT X0))>;

def : Pat<(int_riscv_vx_nc_i32), (CSRRS CSR_NC.Encoding, (XLenVT X0))>;
def : Pat<(int_riscv_vx_nc_i64), (CSRRS CSR_NC.Encoding, (XLenVT X0))>;

def : Pat<(int_riscv_vx_tmask_i32), (CSRRS CSR_TMASK.Encoding, (XLenVT X0))>;
def : Pat<(int_riscv_vx_tmask_i64), (CSRRS CSR_TMASK.Encoding, (XLenVT X0))>;

def : Pat<(int_riscv_vx_tmc_i32 GPR:$rs1), (VX_TMC GPR:$rs1)>;
def : Pat<(int_riscv_vx_tmc_i64 GPR:$rs1), (VX_TMC GPR:$rs1)>;

def : Pat<(int_riscv_vx_pred_i32 GPR:$rs1, GPR:$rs2), (VX_PRED GPR:$rs1, GPR:$rs2)>;
def : Pat<(int_riscv_vx_pred_i64 GPR:$rs1, GPR:$rs2), (VX_PRED GPR:$rs1, GPR:$rs2)>;

def : Pat<(int_riscv_vx_pred_n_i32 GPR:$rs1, GPR:$rs2), (VX_PRED_N GPR:$rs1, GPR:$rs2)>;
def : Pat<(int_riscv_vx_pred_n_i64 GPR:$rs1, GPR:$rs2), (VX_PRED_N GPR:$rs1, GPR:$rs2)>;

def : Pat<(int_riscv_vx_split_i32 GPR:$rs1), (VX_SPLIT GPR:$rs1)>;
def : Pat<(int_riscv_vx_split_i64 GPR:$rs1), (VX_SPLIT GPR:$rs1)>;

def : Pat<(int_riscv_vx_split_n_i32 GPR:$rs1), (VX_SPLIT_N GPR:$rs1)>;
def : Pat<(int_riscv_vx_split_n_i64 GPR:$rs1), (VX_SPLIT_N GPR:$rs1)>;

def : Pat<(int_riscv_vx_join_i32 GPR:$rs1), (VX_JOIN GPR:$rs1)>;
def : Pat<(int_riscv_vx_join_i64 GPR:$rs1), (VX_JOIN GPR:$rs1)>;

def : Pat<(int_riscv_vx_mov_i32 GPR:$src), (VX_MOV GPR:$src)>;
def : Pat<(int_riscv_vx_mov_i64 GPR:$src), (VX_MOV GPR:$src)>;

def : Pat<(int_riscv_vx_bar_i32 GPR:$rs1, GPR:$rs2), (VX_BAR GPR:$rs1, GPR:$rs2)>;
def : Pat<(int_riscv_vx_bar_i64 GPR:$rs1, GPR:$rs2), (VX_BAR GPR:$rs1, GPR:$rs2)>;

// vx_tex: the texture sample (custom-1, R4-type, funct3 5). funct2 names the
// TEX stage (0, 1) or the warp's descriptor (2). The texel returns after the
// TEX unit's latency, which RISCVInstrInfo::isHighLatencyDef reports.
let hasSideEffects = 1, mayLoad = 0, mayStore = 0,
    DecoderNamespace = "XVortex" in
class VXTexInst<bits<2> funct2, string opcodestr>
    : RVInstR4<funct2, 0b101, RISCV_CUSTOM1, (outs GPR:$rd),
               (ins GPR:$rs1, GPR:$rs2, GPR:$rs3), opcodestr,
               "$rd, $rs1, $rs2, $rs3">, Sched<[]>;

let Predicates = [HasVendorXVortex] in {
def VX_TEX_S0 : VXTexInst<0, "vx_tex.s0">;
def VX_TEX_S1 : VXTexInst<1, "vx_tex.s1">;
def VX_TEX_D  : VXTexInst<2, "vx_tex.d">;
}

def VXTexStage0 : TImmLeaf<XLenVT, [{ return Imm == 0; }]>;
def VXTexStage1 : TImmLeaf<XLenVT, [{ return Imm == 1; }]>;
def VXTexDesc   : TImmLeaf<XLenVT, [{ return Imm == 2; }]>;

multiclass VXTexPat<ValueType vt, Intrinsic intr> {
  def : Pat<(vt (intr VXTexStage0, GPR:$rs1, GPR:$rs2, GPR:$rs3)),
            (VX_TEX_S0 GPR:$rs1, GPR:$rs2, GPR:$rs3)>;
  def : Pat<(vt (intr VXTexStage1, GPR:$rs1, GPR:$rs2, GPR:$rs3)),
            (VX_TEX_S1 GPR:$rs1, GPR:$rs2, GPR:$rs3)>;
  def : Pat<(vt (intr VXTexDesc, GPR:$rs1, GPR:$rs2, GPR:$rs3)),
            (VX_TEX_D GPR:$rs1, GPR:$rs2, GPR:$rs3)>;
}

let Predicates = [HasVendorXVortex, IsRV32] in
defm : VXTexPat<i32, int_riscv_vx_tex_i32>;
let Predicates = [HasVendorXVortex, IsRV64] in
defm : VXTexPat<i64, int_riscv_vx_tex_i64>;

//===----------------------------------------------------------------------===//
// XVortexAMOD: 64-bit atomics on RV32
//===----------------------------------------------------------------------===//

// The RV64 .D encodings, naming even-aligned register pairs for the operand and
// the old value, as Zacas's AMOCAS_D_RV32 does. Selected from i64 atomics by
// RISCVTargetLowering (replaceAMO64Results).
// The pair parser declines without the extension, so a plain RV32 assembler
// still reports the .D atomics as RV64-only.
def GPRPairXVortexAMODOperand : AsmOperandClass {
  let Name = "GPRPairXVortexAMOD";
  let ParserMethod = "parseGPRPairXVortexAMOD";
  let PredicateMethod = "isGPRPair";
  let RenderMethod = "addRegOperands";
}

def GPRPairXVortexAMOD : RegisterOperand<GPRPair> {
  let ParserMatchClass = GPRPairXVortexAMODOperand;
}

let hasSideEffects = 0, mayLoad = 1, mayStore = 1 in
class VXAMO64_rr<bits<5> funct5, bit aq, bit rl, string opcodestr>
    : RVInstRAtomic<funct5, aq, rl, 0b011, OPC_AMO,
                    (outs GPRPairXVortexAMOD:$rd),
                    (ins GPRMemZeroOffset:$rs1, GPRPairXVortexAMOD:$rs2),
                    opcodestr, "$rd, $rs2, $rs1">,
      Sched<[WriteAtomicD, ReadAtomicDA, ReadAtomicDD]>;

multiclass VXAMO64_rr_aq_rl<bits<5> funct5, string opcodestr> {
  def ""     : VXAMO64_rr<funct5, 0, 0, opcodestr>;
  def _AQ    : VXAMO64_rr<funct5, 1, 0, opcodestr # ".aq">;
  def _RL    : VXAMO64_rr<funct5, 0, 1, opcodestr # ".rl">;
  def _AQ_RL : VXAMO64_rr<funct5, 1, 1, opcodestr # ".aqrl">;
}

let Predicates = [HasVendorXVortexAMOD, IsRV32],
    DecoderNamespace = "RV32XVortexAMOD" in {
defm AMOSWAP_D_RV32 : VXAMO64_rr_aq_rl<0b00001, "amoswap.d">;
defm AMOADD_D_RV32  : VXAMO64_rr_aq_rl<0b00000, "amoadd.d">;
defm AMOXOR_D_RV32  : VXAMO64_rr_aq_rl<0b00100, "amoxor.d">;
defm AMOAND_D_RV32  : VXAMO64_rr_aq_rl<0b01100, "amoand.d">;
defm AMOOR_D_RV32   : VXAMO64_rr_aq_rl<0b01000, "amoor.d">;
defm AMOMIN_D_RV32  : VXAMO64_rr_aq_rl<0b10000, "amomin.d">;
defm AMOMAX_D_RV32  : VXAMO64_rr_aq_rl<0b10100, "amomax.d">;
defm AMOMINU_D_RV32 : VXAMO64_rr_aq_rl<0b11000, "amominu.d">;
defm AMOMAXU_D_RV32 : VXAMO64_rr_aq_rl<0b11100, "amomaxu.d">;
} // Predicates = [HasVendorXVortexAMOD, IsRV32]
