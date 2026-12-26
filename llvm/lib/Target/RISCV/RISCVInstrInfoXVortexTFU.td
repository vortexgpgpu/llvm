//===-- RISCVInstrInfoXVortexTFU.td - Vortex TFU -----------*- tablegen -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// The Transcendental Function Unit of the Vortex GPU (custom-2):
//
//   vx_<fn>.s fd, fs1    R-type, funct7 0, funct3 0 (fmt: single), rs2 = fn
//
//   fn  0 rcp    1/x            4 sinpi  sin(pi*x)
//       1 rsqrt  1/sqrt(x)      5 cospi  cos(pi*x)
//       2 ex2    2^x            6 tanh   tanh(x)
//       3 lg2    log2(x)
//
// FP32 in, FP32 out, one rounding (half up). Results are approximate: frm is
// ignored, fflags are never raised and subnormal inputs read as zero. All seven
// are defined by xvortextfu, each selected from its llvm.riscv.vx.tfu.*
// intrinsic. fd and fs1 are f registers with F and x registers with Zfinx.
//
//===----------------------------------------------------------------------===//

let hasSideEffects = 0, mayLoad = 0, mayStore = 0 in
class VXTFUInst<bits<5> fn, string opcodestr, DAGOperand rty>
    : RVInstR<0b0000000, 0b000, OPC_CUSTOM_2, (outs rty:$rd), (ins rty:$rs1),
              opcodestr, "$rd, $rs1">,
      Sched<[WriteVXTFU, ReadVXTFU]> {
  let rs2 = fn;
}

// With F the operands are f registers; with Zfinx (the same encodings) they
// are x registers, as for every F instruction. The two sets decode from
// separate tables, chosen by the extension.
multiclass VXTFUInst_m<bits<5> fn, string opcodestr> {
  let Predicates = [HasVendorXVortexTFU, HasStdExtF],
      DecoderNamespace = "XVortex" in
  def NAME : VXTFUInst<fn, opcodestr, FPR32>;
  let Predicates = [HasVendorXVortexTFU, HasStdExtZfinx],
      DecoderNamespace = "XVortexZfinx" in
  def _INX : VXTFUInst<fn, opcodestr, FPR32INX>;
}

defm VX_RCP_S   : VXTFUInst_m<0, "vx_rcp.s">;
defm VX_RSQRT_S : VXTFUInst_m<1, "vx_rsqrt.s">;
defm VX_EX2_S   : VXTFUInst_m<2, "vx_ex2.s">;
defm VX_LG2_S   : VXTFUInst_m<3, "vx_lg2.s">;
defm VX_SINPI_S : VXTFUInst_m<4, "vx_sinpi.s">;
defm VX_COSPI_S : VXTFUInst_m<5, "vx_cospi.s">;
defm VX_TANH_S  : VXTFUInst_m<6, "vx_tanh.s">;

multiclass VXTFUPat_m<Intrinsic intr, string inst> {
  let Predicates = [HasVendorXVortexTFU, HasStdExtF] in
  def : Pat<(f32 (intr FPR32:$rs1)), (!cast<Instruction>(inst) FPR32:$rs1)>;
  let Predicates = [HasVendorXVortexTFU, HasStdExtZfinx] in
  def : Pat<(f32 (intr FPR32INX:$rs1)),
            (!cast<Instruction>(inst#"_INX") FPR32INX:$rs1)>;
}

defm : VXTFUPat_m<int_riscv_vx_tfu_rcp, "VX_RCP_S">;
defm : VXTFUPat_m<int_riscv_vx_tfu_rsqrt, "VX_RSQRT_S">;
defm : VXTFUPat_m<int_riscv_vx_tfu_ex2, "VX_EX2_S">;
defm : VXTFUPat_m<int_riscv_vx_tfu_lg2, "VX_LG2_S">;
defm : VXTFUPat_m<int_riscv_vx_tfu_sinpi, "VX_SINPI_S">;
defm : VXTFUPat_m<int_riscv_vx_tfu_cospi, "VX_COSPI_S">;
defm : VXTFUPat_m<int_riscv_vx_tfu_tanh, "VX_TANH_S">;
