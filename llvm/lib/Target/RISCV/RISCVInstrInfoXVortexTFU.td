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
// intrinsic.
//
//===----------------------------------------------------------------------===//

let hasSideEffects = 0, mayLoad = 0, mayStore = 0,
    DecoderNamespace = "XVortex" in
class VXTFUInst<bits<5> fn, string opcodestr>
    : RVInstR<0b0000000, 0b000, OPC_CUSTOM_2, (outs FPR32:$rd),
              (ins FPR32:$rs1), opcodestr, "$rd, $rs1">,
      Sched<[WriteVXTFU, ReadVXTFU]> {
  let rs2 = fn;
}

class VXTFUPat<Intrinsic intr, Instruction inst>
    : Pat<(f32 (intr FPR32:$rs1)), (inst FPR32:$rs1)>;

let Predicates = [HasVendorXVortexTFU] in {
def VX_RCP_S   : VXTFUInst<0, "vx_rcp.s">;
def VX_RSQRT_S : VXTFUInst<1, "vx_rsqrt.s">;
def VX_EX2_S   : VXTFUInst<2, "vx_ex2.s">;
def VX_LG2_S   : VXTFUInst<3, "vx_lg2.s">;
def VX_SINPI_S : VXTFUInst<4, "vx_sinpi.s">;
def VX_COSPI_S : VXTFUInst<5, "vx_cospi.s">;
def VX_TANH_S  : VXTFUInst<6, "vx_tanh.s">;

def : VXTFUPat<int_riscv_vx_tfu_rcp, VX_RCP_S>;
def : VXTFUPat<int_riscv_vx_tfu_rsqrt, VX_RSQRT_S>;
def : VXTFUPat<int_riscv_vx_tfu_ex2, VX_EX2_S>;
def : VXTFUPat<int_riscv_vx_tfu_lg2, VX_LG2_S>;
def : VXTFUPat<int_riscv_vx_tfu_sinpi, VX_SINPI_S>;
def : VXTFUPat<int_riscv_vx_tfu_cospi, VX_COSPI_S>;
def : VXTFUPat<int_riscv_vx_tfu_tanh, VX_TANH_S>;
}
