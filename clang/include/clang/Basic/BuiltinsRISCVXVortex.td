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
// vx_flw.d/.q and vx_fsw.d/.q on x-register groups (Zfinx): 2 or 4
// consecutive words, 4-byte aligned.
let Features = "xvortexldstwide,zfinx,32bit" in {
def flw_d : RISCVXVortexBuiltin<"_Vector<2, unsigned int>(void const *)">;
def flw_q : RISCVXVortexBuiltin<"_Vector<4, unsigned int>(void const *)">;
def fsw_d : RISCVXVortexBuiltin<"void(_Vector<2, unsigned int>, void *)">;
def fsw_q : RISCVXVortexBuiltin<"void(_Vector<4, unsigned int>, void *)">;
} // Features = "xvortexldstwide,zfinx,32bit"
} // Attributes = [NoThrow]
