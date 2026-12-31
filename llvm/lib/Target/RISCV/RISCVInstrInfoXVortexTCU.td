//===-- RISCVInstrInfoXVortexTCU.td - Vortex tensor core ---*- tablegen -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// The Vortex tensor core's warp MMA and its metadata load (XVortexTCU),
// selected from the llvm.riscv.vx.wmma* and llvm.riscv.vx.tcu.ld intrinsics
// (RISCVDAGToDAGISel::selectVXWmma). A fragment is a group of consecutive
// registers holding one 32-bit lane each (Zfinx f32 or an integer).
//
//   vx_wmma rd, rs1, rs2, fmt_s, sp   custom-0 R-type, funct3 0, funct7
//       {1, sp, fmt_s}: C/D in the group rd names, A in rs1's, B in rs2's,
//       each field widened by its register window. fmt_d follows from fmt_s
//       (int32 for the integer inputs, fp32 otherwise). C/D and B start at
//       0 mod 4 and A at 2 mod 4 (so the three operands of each uop sit in
//       different register banks), each group lies in one window and none
//       holds x0.
//   vx_tcu_ld slot, (rs1), fmt      custom-0 R-type, funct7 2, funct3 2: the
//       sparse or MX metadata slot (rd field) from the address in rs1.
//
// custom-0 funct7 2 with funct3 0 or 1 is no instruction: the hardware raises
// illegal instruction there, where earlier Vortex cores had MMAs on fragments
// at fixed registers (x32..x63).
//
//===----------------------------------------------------------------------===//

def VXTcuFmt : RISCVOp<XLenVT>, ImmLeaf<XLenVT, [{return isUInt<5>(Imm);}]> {
  let ParserMatchClass = UImmAsmOperand<5>;
  let DecoderMethod = "decodeUImmOperand<5>";
  let OperandType = "OPERAND_UIMM5";
}

// vx_wmma reads metadata vx_tcu_ld wrote: both access the TCU's metadata
// store as memory, so they stay in order.
let Predicates = [HasVendorXVortexTCU], hasSideEffects = 0, mayLoad = 1,
    mayStore = 1, DecoderNamespace = "XVortex" in
def VX_TCU_LD : RVInstR<0b0000010, 0b010, RISCV_CUSTOM0, (outs),
                        (ins VXTcuFmt:$rd, GPR:$rs1, VXTcuFmt:$rs2),
                        "vx_tcu_ld", "$rd, (${rs1}), $rs2">, Sched<[]>;

//===----------------------------------------------------------------------===//
// vx_wmma
//===----------------------------------------------------------------------===//

// The fragment operand classes, on the register-group tuples: octets at a base
// of 0 mod 4 (C/D and an 8-register B) or 2 mod 4 (A), quads (a 4-register B),
// none holding x0. Window 0 has only the 8-aligned octets and the quads.
let RegInfos = XLenG8RI, GeneratePressureSet = 0 in {
def VXTcuCB8 : RISCVRegisterClass<[XLenG8VT, v8f32], 256, (add
    (sub GPRLoOcts, X0_X1_X2_X3_X4_X5_X6_X7),
    (decimate GPRHiOcts1, 2), (decimate GPRHiOcts2, 2),
    (decimate GPRHiOcts3, 2), (decimate GPRHiOcts4, 2),
    (decimate GPRHiOcts5, 2), (decimate GPRHiOcts6, 2),
    (decimate GPRHiOcts7, 2))>;
def VXTcuA8 : RISCVRegisterClass<[XLenG8VT, v8f32], 256, (add
    (decimate (shl GPRHiOcts1, 1), 2), (decimate (shl GPRHiOcts2, 1), 2),
    (decimate (shl GPRHiOcts3, 1), 2), (decimate (shl GPRHiOcts4, 1), 2),
    (decimate (shl GPRHiOcts5, 1), 2), (decimate (shl GPRHiOcts6, 1), 2),
    (decimate (shl GPRHiOcts7, 1), 2))>;
}
let RegInfos = XLenG4RI, GeneratePressureSet = 0 in
def VXTcuB4 : RISCVRegisterClass<[XLenG4VT, v4f32], 128,
                                 (sub GPRG4, X0_X1_X2_X3)>;

// XLEN 64 packs two fragment words per register, so each group has half the
// registers: C/D, A and an 8-word B are quads (C/D and B at 0 mod 4, A at 2
// mod 4), a 4-word B a pair at 0 mod 4, which keeps B out of the banks of A.
// A and the B pair live above x31, as the packed forms need those windows.
let RegInfos = XLenG4RI, GeneratePressureSet = 0 in
def VXTcuA4 : RISCVRegisterClass<[XLenG4VT, v4f32], 128, GPRHiQuadsA2>;
let RegInfos = XLenPairRI, GeneratePressureSet = 0 in
def VXTcuB2 : RISCVRegisterClass<[XLenG2VT, v2f32], 64,
                                 (decimate GPRHiPairs, 2)>;

class VXWmma<RegisterClass BRC, RegisterClass CRC = VXTcuCB8,
             RegisterClass ARC = VXTcuA8>
    : RVInst<(outs CRC:$rd),
             (ins CRC:$rd_in, ARC:$rs1, BRC:$rs2, VXTcuFmt:$fmt,
                  uimm1:$sp),
             "vx_wmma", "$rd, $rs1, $rs2, $fmt, $sp", [], InstFormatR>,
      Sched<[]> {
  bits<5> rd;
  bits<5> rs1;
  bits<5> rs2;
  bits<5> fmt;
  bits<1> sp;
  let Inst{31} = 1;
  let Inst{30} = sp;
  let Inst{29-25} = fmt;
  let Inst{24-20} = rs2;
  let Inst{19-15} = rs1;
  let Inst{14-12} = 0b000;
  let Inst{11-7} = rd;
  let Inst{6-0} = RISCV_CUSTOM0.Value;
  let Constraints = "$rd = $rd_in";
}

// Both forms encode alike; the 4-register-B form disassembles, as every
// 8-register B base is also a quad's.
let Predicates = [HasVendorXVortexTCU], hasSideEffects = 0, mayLoad = 1,
    mayStore = 0, DecoderNamespace = "XVortex" in {
let isCodeGenOnly = 1 in
def VX_WMMA : VXWmma<VXTcuCB8>;
def VX_WMMA_B4 : VXWmma<VXTcuB4>;
}

// The packed forms (XLEN 64) encode alike too. The quad form is also the
// assembler and disassembler form of XLEN 64: its bases (C/D and B any quad at
// 0 mod 4 but x0's, A any quad at 2 mod 4 above x31) take in those of the
// pair-B form and of the unpacked forms. Its decoder table is tried on RV64
// only, so RV32 keeps the unpacked forms' bases.
let Predicates = [HasVendorXVortexTCU, IsRV64], hasSideEffects = 0,
    mayLoad = 1, mayStore = 0 in {
let DecoderNamespace = "RV64XVortex" in
def VX_WMMA_P : VXWmma<VXTcuB4, VXTcuB4, VXTcuA4>;
let isCodeGenOnly = 1 in
def VX_WMMA_P_B2 : VXWmma<VXTcuB2, VXTcuB4, VXTcuA4>;
}

//===----------------------------------------------------------------------===//
// Warpgroup MMA and tensor memory
//===----------------------------------------------------------------------===//
//
// The warpgroup MMA (WGMMA) and tensor-memory (UMMA) instructions of the
// Vortex tensor core, all on custom-0 (R-type, funct7 selects the group):
//
//   funct7 {1, sparse, fmt_s}, funct3 1:
//     vx_wgmma     rd, fmts, flags     D = A x B + C, asynchronous
//   funct7 2: warp tensor ops
//     vx_wg_commit rs1, rs2            funct3 3: arrive on barrier rs1 once
//                                                the warp's MMAs have read
//                                                their operands
//     vx_wg_wait   rs1, rs2            funct3 4: wait for barrier rs1's
//                                                generation in phase rs2
//   funct7 5: tensor memory
//     vx_tmem_ld[.f] rd, rs1, n        funct3 0 / 4: rd..rd+n-1 <- TMEM[rs1]
//     vx_tmem_st[.f] rd, rs1, n        funct3 1 / 5: TMEM[rs1] <- rd..rd+n-1
//     vx_tmem_alloc  rd, rs1           funct3 6
//     vx_tmem_dealloc rs1, rs2         funct3 7
//   funct7 6: asynchronous tensor ops (one thread issues)
//     vx_tc_commit rs1, rs2            funct3 1
//     vx_tc_cp     rs1, rs2            funct3 2
//     vx_tc_mma    rd, rs1, rs2        funct3 4: rd is a source (B)
//
// A WGMMA's accumulator (C in, D out, one register group) has NRC = 8, 16 or
// 32 registers, its register A fragment 4 and a TMEM transfer n = 8, 16 or
// 32. Each is an aligned group of registers (GPRG4/8/16/32), allocated as one
// value: copies and spills keep it whole.
//
// vx_wgmma names the first register of its accumulator group in rd, widened
// by the rd field's register window like any rd operand: any group aligned to
// its size but x0's. rs1 is reserved (0) and rs2 holds the flags without the
// sparse bit, which funct7 carries with the input format: {0, A in shared
// memory, accumulator size, 0}. The output format follows from the input
// format (fp32, or int32 for integer inputs). The tensor core reads a register
// A fragment at x56..x59 and the shared-memory descriptors in a0 and a1.
// Instruction selection models the A fragment as an explicit operand of a
// single-register group class, so the register allocator places the value
// there (and moves or spills it only when two values need those registers);
// its operand type marks it as not encoded (OPERAND_VX_HWREG), so the
// register-window placement asks no window for it. The descriptors are
// implicit uses of a0 and a1, written by copies glued to the WGMMA: a0 and a1
// also carry arguments, so a value pinned to them over a longer range would
// collide with those. An accumulator group that overlaps the A fragment is
// undefined.
//
// A WGMMA is asynchronous: the warp continues once its last uop has issued,
// and the uops write the accumulator registers as they complete. The
// scoreboard tracks those registers like any other result, so a read or a
// write of them waits for the MMA; the compiler needs no extra ordering. Its
// shared-memory operands stay in use until a later vx_wg_commit's barrier
// completes, which the program orders with vx_wg_wait (side effects).
//
//===----------------------------------------------------------------------===//

// A register the tensor core names itself: not encoded in any field.
class VXTCUHWReg<RegisterClass RC> : RegisterOperand<RC> {
  let OperandType = "OPERAND_VX_HWREG";
  let OperandNamespace = "RISCVOp";
}

def VXTCUAFragX56 : VXTCUHWReg<GPRG4X56>;
// XLEN 64: the A fragment packs into x56..x57.
def VXTCUAFragX56P : VXTCUHWReg<GPRG2X56>;

// The accumulator operand of the assembler form: an aligned octet (the first
// eight registers of any aligned group) other than x0's.
let RegInfos = XLenG8RI, GeneratePressureSet = 0 in
def VXTcuAcc8 : RISCVRegisterClass<[XLenG8VT, v8f32], 256,
                                   (sub GPRG8, X0_X1_X2_X3_X4_X5_X6_X7)>;

// The flags operand: bit 0 sparse, bits 2:1 accumulator size (8, 16 or 32
// registers), bit 3 A in shared memory; the sparse bit is encoded in funct7.
class VXWGMMABase<dag outs, dag ins>
    : RVInst<outs, ins, "vx_wgmma", "$rd, $fmts, $flags", [], InstFormatR>,
      Sched<[]> {
  bits<5> rd;
  bits<5> fmts;
  bits<4> flags;
  let Inst{31} = 1;
  let Inst{30} = flags{0};
  let Inst{29-25} = fmts;
  let Inst{24-20} = {0b0, flags{3}, flags{2}, flags{1}, 0b0};
  let Inst{19-15} = 0;
  let Inst{14-12} = 0b001;
  let Inst{11-7} = rd;
  let Inst{6-0} = RISCV_CUSTOM0.Value;
}

let hasSideEffects = 0, mayLoad = 1, mayStore = 0, isCodeGenOnly = 1,
    Constraints = "$rd = $rd_wb" in {
let Uses = [X10, X11] in
class VXWGMMASS<RegisterClass Acc>
    : VXWGMMABase<(outs Acc:$rd_wb), (ins Acc:$rd, uimm5:$fmts, uimm4:$flags)>;

let Uses = [X11] in
class VXWGMMARS<RegisterClass Acc, RegisterOperand AFrag = VXTCUAFragX56>
    : VXWGMMABase<(outs Acc:$rd_wb),
                  (ins Acc:$rd, AFrag:$afrag, uimm5:$fmts,
                   uimm4:$flags)>;
} // hasSideEffects = 0, mayLoad = 1, ...

let Predicates = [HasVendorXVortexTCU], hasSideEffects = 1, mayLoad = 1,
    mayStore = 0, DecoderNamespace = "XVortex" in
def VX_WGMMA : VXWGMMABase<(outs), (ins VXTcuAcc8:$rd, uimm5:$fmts,
                                         uimm4:$flags)>;

let Predicates = [HasVendorXVortexTCU] in {
def VX_WGMMA_SS8 : VXWGMMASS<GPRG8>;
def VX_WGMMA_SS16 : VXWGMMASS<GPRG16>;
def VX_WGMMA_SS32 : VXWGMMASS<GPRG32>;
def VX_WGMMA_RS8 : VXWGMMARS<GPRG8>;
def VX_WGMMA_RS16 : VXWGMMARS<GPRG16>;
}

// XLEN 64 packs two accumulator words per register: an accumulator of NRC
// words is a group of NRC / 2 registers (the SS8 and SS16 forms serve 16 and
// 32 words) and the register A fragment two registers.
let Predicates = [HasVendorXVortexTCU, IsRV64] in {
def VX_WGMMA_SS4 : VXWGMMASS<GPRG4>;
def VX_WGMMA_RS4P : VXWGMMARS<GPRG4, VXTCUAFragX56P>;
def VX_WGMMA_RS8P : VXWGMMARS<GPRG8, VXTCUAFragX56P>;
}

// The assembler and disassembler form of XLEN 64: the accumulator is any
// aligned quad but x0's (VXTcuB4 has those quads), which takes in the octets
// of the unpacked form. RV64 only, as for vx_wmma.
let Predicates = [HasVendorXVortexTCU, IsRV64], hasSideEffects = 1,
    mayLoad = 1, mayStore = 0, DecoderNamespace = "RV64XVortex" in
def VX_WGMMA_P : VXWGMMABase<(outs), (ins VXTcuB4:$rd, uimm5:$fmts,
                                           uimm4:$flags)>;

//===----------------------------------------------------------------------===//
// Barriers, tensor memory and asynchronous tensor ops
//===----------------------------------------------------------------------===//

// R-type with rd = x0 and two register sources. These order memory accesses
// (barriers, asynchronous reads and writes of shared and tensor memory), so
// they are memory operations of unknown address with side effects, as their
// intrinsics are.
let hasSideEffects = 1, mayLoad = 1, mayStore = 1, rd = 0 in
class VXTCURR<bits<7> funct7, bits<3> funct3, string opcodestr>
    : RVInstR<funct7, funct3, RISCV_CUSTOM0, (outs), (ins GPR:$rs1, GPR:$rs2),
              opcodestr, "$rs1, $rs2">, Sched<[]>;

let Predicates = [HasVendorXVortexTCU], DecoderNamespace = "XVortex" in {
def VX_WG_COMMIT : VXTCURR<0b0000010, 0b011, "vx_wg_commit">;
def VX_WG_WAIT : VXTCURR<0b0000010, 0b100, "vx_wg_wait">;
def VX_TMEM_DEALLOC : VXTCURR<0b0000101, 0b111, "vx_tmem_dealloc">;
def VX_TC_COMMIT : VXTCURR<0b0000110, 0b001, "vx_tc_commit">;
def VX_TC_CP : VXTCURR<0b0000110, 0b010, "vx_tc_cp">;

let hasSideEffects = 1, mayLoad = 1, mayStore = 1, rs2 = 0 in
def VX_TMEM_ALLOC : RVInstR<0b0000101, 0b110, RISCV_CUSTOM0, (outs GPR:$rd),
                            (ins GPR:$rs1), "vx_tmem_alloc", "$rd, $rs1">,
                    Sched<[]>;

let hasSideEffects = 1, mayLoad = 1, mayStore = 1 in
def VX_TC_MMA : RVInstR<0b0000110, 0b100, RISCV_CUSTOM0, (outs),
                        (ins GPR:$rd, GPR:$rs1, GPR:$rs2),
                        "vx_tc_mma", "$rd, $rs1, $rs2">, Sched<[]>;
} // Predicates = [HasVendorXVortexTCU], DecoderNamespace = "XVortex"

// TMEM <-> an aligned group of N registers, named by rd with its window;
// rs2 holds N - 1. Shape: 0 lane per thread, 1 fragment (funct3 bit 2).
// Instruction selection uses one form per N, on the group register classes
// (isCodeGenOnly); the assembler and the disassembler use VXTMEMAsm, which
// writes the same encoding as `vx_tmem_ld rd, rs1, n`.
let Predicates = [HasVendorXVortexTCU], hasSideEffects = 0,
    isCodeGenOnly = 1 in {
// Each of a load's uops reads rs1 as it issues, after the earlier uops have
// written their registers: the group must not hold the address.
class VXTMEMLd<bits<3> funct3, RegisterClass RC, int N, string opcodestr>
    : RVInstR<0b0000101, funct3, RISCV_CUSTOM0, (outs RC:$rd), (ins GPR:$rs1),
              opcodestr, "$rd, $rs1, " # N>, Sched<[]> {
  let rs2 = !sub(N, 1);
  let mayLoad = 1;
  let mayStore = 0;
  let Constraints = "@earlyclobber $rd";
}

class VXTMEMSt<bits<3> funct3, RegisterClass RC, int N, string opcodestr>
    : RVInstR<0b0000101, funct3, RISCV_CUSTOM0, (outs), (ins RC:$rd, GPR:$rs1),
              opcodestr, "$rd, $rs1, " # N>, Sched<[]> {
  let rs2 = !sub(N, 1);
  let mayLoad = 0;
  let mayStore = 1;
}
}

foreach N = [8, 16, 32] in {
  defvar RC = !cast<RegisterClass>("GPRG" # N);
  def VX_TMEM_LD # N : VXTMEMLd<0b000, RC, N, "vx_tmem_ld">;
  def VX_TMEM_LDF # N : VXTMEMLd<0b100, RC, N, "vx_tmem_ld.f">;
  def VX_TMEM_ST # N : VXTMEMSt<0b001, RC, N, "vx_tmem_st">;
  def VX_TMEM_STF # N : VXTMEMSt<0b101, RC, N, "vx_tmem_st.f">;
}

// The size of a TMEM transfer's register group: 8, 16 or 32, encoded as
// n - 1 in the rs2 field.
def VXTmemLenAsmOperand : AsmOperandClass {
  let Name = "VXTmemLen";
  let RenderMethod = "addImmOperands";
  let DiagnosticType = "InvalidVXTmemLen";
}

def VXTmemLen : RISCVOp<XLenVT> {
  let ParserMatchClass = VXTmemLenAsmOperand;
  let EncoderMethod = "getVXTmemLenOpValue";
  let DecoderMethod = "decodeVXTmemLen";
  let OperandType = "OPERAND_VX_TMEM_LEN";
}

// The first register of the group: any but x0, a multiple of n (checked by
// the parser). Without the window state the disassembler shows the field as
// a register of window 0, except field 0, which names x0 only in window 0
// and shows as x32.
def VXTmemGroupBase : RegisterOperand<GPRNoX0> {
  let DecoderMethod = "decodeVXTmemGroupBase";
}

class VXTMEMAsm<bits<3> funct3, string opcodestr, bit IsLoad>
    : RVInst<(outs), (ins VXTmemGroupBase:$rd, GPR:$rs1, VXTmemLen:$n),
             opcodestr, "$rd, $rs1, $n", [], InstFormatR>,
      Sched<[]> {
  bits<5> rd;
  bits<5> rs1;
  bits<5> n;
  let Inst{31-25} = 0b0000101;
  let Inst{24-20} = n;
  let Inst{19-15} = rs1;
  let Inst{14-12} = funct3;
  let Inst{11-7} = rd;
  let Inst{6-0} = RISCV_CUSTOM0.Value;
  let hasSideEffects = 1;
  let mayLoad = IsLoad;
  let mayStore = !not(IsLoad);
}

let Predicates = [HasVendorXVortexTCU], DecoderNamespace = "XVortex" in {
def VX_TMEM_LD : VXTMEMAsm<0b000, "vx_tmem_ld", /*IsLoad=*/1>;
def VX_TMEM_LDF : VXTMEMAsm<0b100, "vx_tmem_ld.f", /*IsLoad=*/1>;
def VX_TMEM_ST : VXTMEMAsm<0b001, "vx_tmem_st", /*IsLoad=*/0>;
def VX_TMEM_STF : VXTMEMAsm<0b101, "vx_tmem_st.f", /*IsLoad=*/0>;
}

//===----------------------------------------------------------------------===//
// Patterns (the group operations are selected in RISCVISelDAGToDAG)
//===----------------------------------------------------------------------===//

def : Pat<(int_riscv_vx_wg_commit (XLenVT GPR:$rs1), (XLenVT GPR:$rs2)),
          (VX_WG_COMMIT GPR:$rs1, GPR:$rs2)>;
def : Pat<(int_riscv_vx_wg_wait (XLenVT GPR:$rs1), (XLenVT GPR:$rs2)),
          (VX_WG_WAIT GPR:$rs1, GPR:$rs2)>;
def : Pat<(XLenVT (int_riscv_vx_tmem_alloc (XLenVT GPR:$rs1))),
          (VX_TMEM_ALLOC GPR:$rs1)>;
def : Pat<(int_riscv_vx_tmem_dealloc (XLenVT GPR:$rs1), (XLenVT GPR:$rs2)),
          (VX_TMEM_DEALLOC GPR:$rs1, GPR:$rs2)>;
def : Pat<(int_riscv_vx_tc_mma (XLenVT GPR:$idesc), (XLenVT GPR:$a),
                               (XLenVT GPR:$b)),
          (VX_TC_MMA GPR:$b, GPR:$idesc, GPR:$a)>;
def : Pat<(int_riscv_vx_tc_commit (XLenVT GPR:$rs1), (XLenVT GPR:$rs2)),
          (VX_TC_COMMIT GPR:$rs1, GPR:$rs2)>;
def : Pat<(int_riscv_vx_tc_cp (XLenVT GPR:$rs1), (XLenVT GPR:$rs2)),
          (VX_TC_CP GPR:$rs1, GPR:$rs2)>;
