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
