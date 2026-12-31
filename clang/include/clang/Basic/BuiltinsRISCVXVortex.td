//==- BuiltinsRISCVXVortex.td - RISC-V Vortex Builtin database ---*- C++ -*-==//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// This file defines the Vortex-specific builtin function database.  Users of
// this file must define the BUILTIN macro to make use of this information.
//
//===----------------------------------------------------------------------===//

class RISCVXVortexBuiltin<string prototype, string features = ""> : TargetBuiltin {
  let Spellings = ["__builtin_riscv_vx_" # NAME];
  let Prototype = prototype;
  let Features = features;
}

let Attributes = [NoThrow, Const] in {
//===----------------------------------------------------------------------===//
// XVortexTFU extension: approximate FP32 functions.
//===----------------------------------------------------------------------===//
def tfu_rcpf   : RISCVXVortexBuiltin<"float(float)", "xvortextfu">;
def tfu_rsqrtf : RISCVXVortexBuiltin<"float(float)", "xvortextfu">;
def tfu_ex2f   : RISCVXVortexBuiltin<"float(float)", "xvortextfu">;
def tfu_lg2f   : RISCVXVortexBuiltin<"float(float)", "xvortextfu">;
def tfu_sinpif : RISCVXVortexBuiltin<"float(float)", "xvortextfu">;
def tfu_cospif : RISCVXVortexBuiltin<"float(float)", "xvortextfu">;
def tfu_tanhf  : RISCVXVortexBuiltin<"float(float)", "xvortextfu">;
} // Attributes = [NoThrow, Const]

//===----------------------------------------------------------------------===//
// XVortex register-group loads and stores (RV32). A group is a vector of
// 32-bit lanes that the compiler keeps in one aligned register group.
//===----------------------------------------------------------------------===//
let Attributes = [NoThrow] in {
// vx_ldm/vx_stm of a matrix fragment of 4 or 8 registers; _j2/_j4: the lane
// addresses of its 2 or 4 row groups. The constant is the fragment shape ORed
// with a byte offset.
let Features = "xvortex,32bit" in {
def ldm4_j2 : RISCVXVortexBuiltin<"_Vector<4, unsigned int>(_Vector<2, unsigned int>, _Constant int)">;
def ldm4_j4 : RISCVXVortexBuiltin<"_Vector<4, unsigned int>(_Vector<4, unsigned int>, _Constant int)">;
def ldm8_j2 : RISCVXVortexBuiltin<"_Vector<8, unsigned int>(_Vector<2, unsigned int>, _Constant int)">;
def ldm8_j4 : RISCVXVortexBuiltin<"_Vector<8, unsigned int>(_Vector<4, unsigned int>, _Constant int)">;
def stm4_j2 : RISCVXVortexBuiltin<"void(_Vector<4, unsigned int>, _Vector<2, unsigned int>, _Constant int)">;
def stm4_j4 : RISCVXVortexBuiltin<"void(_Vector<4, unsigned int>, _Vector<4, unsigned int>, _Constant int)">;
def stm8_j2 : RISCVXVortexBuiltin<"void(_Vector<8, unsigned int>, _Vector<2, unsigned int>, _Constant int)">;
def stm8_j4 : RISCVXVortexBuiltin<"void(_Vector<8, unsigned int>, _Vector<4, unsigned int>, _Constant int)">;
} // Features = "xvortex,32bit"
// RV64: a fragment register holds two 32-bit words (the packed TCU layout),
// so the fragment and address lanes are 64-bit. A packed fragment has 2 or 4
// registers (_2p, _4p). The 8-register forms (_8p) move the sparse shapes (1
// and 3), which stay unpacked on RV64; no packed fragment has 8 registers.
let Features = "xvortex,64bit" in {
def ldm2p_j2 : RISCVXVortexBuiltin<"_Vector<2, uint64_t>(_Vector<2, uint64_t>, _Constant int)">;
def ldm2p_j4 : RISCVXVortexBuiltin<"_Vector<2, uint64_t>(_Vector<4, uint64_t>, _Constant int)">;
def ldm4p_j2 : RISCVXVortexBuiltin<"_Vector<4, uint64_t>(_Vector<2, uint64_t>, _Constant int)">;
def ldm4p_j4 : RISCVXVortexBuiltin<"_Vector<4, uint64_t>(_Vector<4, uint64_t>, _Constant int)">;
def ldm8p_j2 : RISCVXVortexBuiltin<"_Vector<8, uint64_t>(_Vector<2, uint64_t>, _Constant int)">;
def ldm8p_j4 : RISCVXVortexBuiltin<"_Vector<8, uint64_t>(_Vector<4, uint64_t>, _Constant int)">;
def stm2p_j2 : RISCVXVortexBuiltin<"void(_Vector<2, uint64_t>, _Vector<2, uint64_t>, _Constant int)">;
def stm2p_j4 : RISCVXVortexBuiltin<"void(_Vector<2, uint64_t>, _Vector<4, uint64_t>, _Constant int)">;
def stm4p_j2 : RISCVXVortexBuiltin<"void(_Vector<4, uint64_t>, _Vector<2, uint64_t>, _Constant int)">;
def stm4p_j4 : RISCVXVortexBuiltin<"void(_Vector<4, uint64_t>, _Vector<4, uint64_t>, _Constant int)">;
def stm8p_j2 : RISCVXVortexBuiltin<"void(_Vector<8, uint64_t>, _Vector<2, uint64_t>, _Constant int)">;
def stm8p_j4 : RISCVXVortexBuiltin<"void(_Vector<8, uint64_t>, _Vector<4, uint64_t>, _Constant int)">;
} // Features = "xvortex,64bit"
// vx_flw.d/.q and vx_fsw.d/.q on x-register groups (Zfinx): 2 or 4
// consecutive words, 4-byte aligned.
let Features = "xvortexldstwide,zfinx,32bit" in {
def flw_d : RISCVXVortexBuiltin<"_Vector<2, unsigned int>(void const *)">;
def flw_q : RISCVXVortexBuiltin<"_Vector<4, unsigned int>(void const *)">;
def fsw_d : RISCVXVortexBuiltin<"void(_Vector<2, unsigned int>, void *)">;
def fsw_q : RISCVXVortexBuiltin<"void(_Vector<4, unsigned int>, void *)">;
} // Features = "xvortexldstwide,zfinx,32bit"
} // Attributes = [NoThrow]

//===----------------------------------------------------------------------===//
// XVortexTCU extension: warp matrix multiply-accumulate and metadata load
// (vx_tensor.h). A fragment is a vector of its registers' f32 lanes.
//===----------------------------------------------------------------------===//
let Attributes = [NoThrow] in {
// D = A * B + C: (C, A, B, fmt_d, fmt_s, flags)
def wmma8 : RISCVXVortexBuiltin<"_ExtVector<8, float>(_ExtVector<8, float>, _ExtVector<8, float>, _ExtVector<8, float>, _Constant int, _Constant int, _Constant int)", "xvortextcu">;
def wmma4 : RISCVXVortexBuiltin<"_ExtVector<8, float>(_ExtVector<8, float>, _ExtVector<8, float>, _ExtVector<4, float>, _Constant int, _Constant int, _Constant int)", "xvortextcu">;
// The XLEN-64 forms: each register packs two 32-bit fragment words, so a
// fragment is a vector of half as many uint64_t registers.
def wmma8p : RISCVXVortexBuiltin<"_ExtVector<4, uint64_t>(_ExtVector<4, uint64_t>, _ExtVector<4, uint64_t>, _ExtVector<4, uint64_t>, _Constant int, _Constant int, _Constant int)", "xvortextcu,64bit">;
def wmma4p : RISCVXVortexBuiltin<"_ExtVector<4, uint64_t>(_ExtVector<4, uint64_t>, _ExtVector<4, uint64_t>, _ExtVector<2, uint64_t>, _Constant int, _Constant int, _Constant int)", "xvortextcu,64bit">;
// Metadata slot from an address: (addr, slot, fmt)
def tcu_ld : RISCVXVortexBuiltin<"void(void const *, _Constant int, _Constant int)", "xvortextcu">;
} // Attributes = [NoThrow]

//===----------------------------------------------------------------------===//
// Vortex tensor core: WGMMA and tensor memory. A register group (an
// accumulator, a register A fragment, a TMEM transfer) is a float vector;
// the compiler allocates it to an aligned register group.
//===----------------------------------------------------------------------===//
let Attributes = [NoThrow] in {
// D = A x B + C, asynchronous (C, A, B, input format, output format, sparse).
def wgmma_ss_8  : RISCVXVortexBuiltin<"_Vector<8, float>(_Vector<8, float>, unsigned int, unsigned int, _Constant int, _Constant int, _Constant int)", "xvortextcu">;
def wgmma_ss_16 : RISCVXVortexBuiltin<"_Vector<16, float>(_Vector<16, float>, unsigned int, unsigned int, _Constant int, _Constant int, _Constant int)", "xvortextcu">;
def wgmma_ss_32 : RISCVXVortexBuiltin<"_Vector<32, float>(_Vector<32, float>, unsigned int, unsigned int, _Constant int, _Constant int, _Constant int)", "xvortextcu">;
def wgmma_rs_8  : RISCVXVortexBuiltin<"_Vector<8, float>(_Vector<8, float>, _Vector<4, float>, unsigned int, _Constant int, _Constant int, _Constant int)", "xvortextcu">;
def wgmma_rs_16 : RISCVXVortexBuiltin<"_Vector<16, float>(_Vector<16, float>, _Vector<4, float>, unsigned int, _Constant int, _Constant int, _Constant int)", "xvortextcu">;
// The XLEN-64 forms: NRC accumulator words in NRC / 2 uint64_t registers,
// the register A fragment in 2.
def wgmma_ss_8p  : RISCVXVortexBuiltin<"_Vector<4, uint64_t>(_Vector<4, uint64_t>, unsigned int, unsigned int, _Constant int, _Constant int, _Constant int)", "xvortextcu,64bit">;
def wgmma_ss_16p : RISCVXVortexBuiltin<"_Vector<8, uint64_t>(_Vector<8, uint64_t>, unsigned int, unsigned int, _Constant int, _Constant int, _Constant int)", "xvortextcu,64bit">;
def wgmma_ss_32p : RISCVXVortexBuiltin<"_Vector<16, uint64_t>(_Vector<16, uint64_t>, unsigned int, unsigned int, _Constant int, _Constant int, _Constant int)", "xvortextcu,64bit">;
def wgmma_rs_8p  : RISCVXVortexBuiltin<"_Vector<4, uint64_t>(_Vector<4, uint64_t>, _Vector<2, uint64_t>, unsigned int, _Constant int, _Constant int, _Constant int)", "xvortextcu,64bit">;
def wgmma_rs_16p : RISCVXVortexBuiltin<"_Vector<8, uint64_t>(_Vector<8, uint64_t>, _Vector<2, uint64_t>, unsigned int, _Constant int, _Constant int, _Constant int)", "xvortextcu,64bit">;
def wg_commit   : RISCVXVortexBuiltin<"void(unsigned int, unsigned int)", "xvortextcu">;
def wg_wait     : RISCVXVortexBuiltin<"void(unsigned int, unsigned int)", "xvortextcu">;
// TMEM <-> registers (address, shape: 0 lane per thread, 1 fragment).
def tmem_ld_8   : RISCVXVortexBuiltin<"_Vector<8, float>(unsigned int, _Constant int)", "xvortextcu">;
def tmem_ld_16  : RISCVXVortexBuiltin<"_Vector<16, float>(unsigned int, _Constant int)", "xvortextcu">;
def tmem_ld_32  : RISCVXVortexBuiltin<"_Vector<32, float>(unsigned int, _Constant int)", "xvortextcu">;
def tmem_st_8   : RISCVXVortexBuiltin<"void(unsigned int, _Vector<8, float>, _Constant int)", "xvortextcu">;
def tmem_st_16  : RISCVXVortexBuiltin<"void(unsigned int, _Vector<16, float>, _Constant int)", "xvortextcu">;
def tmem_st_32  : RISCVXVortexBuiltin<"void(unsigned int, _Vector<32, float>, _Constant int)", "xvortextcu">;
def tmem_alloc  : RISCVXVortexBuiltin<"unsigned int(unsigned int)", "xvortextcu">;
def tmem_dealloc : RISCVXVortexBuiltin<"void(unsigned int, unsigned int)", "xvortextcu">;
// tc.mma (instruction descriptor, A, B), tc.commit (barrier, count),
// tc.cp ({columns, column}, shared-memory offset).
def tc_mma      : RISCVXVortexBuiltin<"void(unsigned int, unsigned int, unsigned int)", "xvortextcu">;
def tc_commit   : RISCVXVortexBuiltin<"void(unsigned int, unsigned int)", "xvortextcu">;
def tc_cp       : RISCVXVortexBuiltin<"void(unsigned int, unsigned int)", "xvortextcu">;
} // Attributes = [NoThrow]
