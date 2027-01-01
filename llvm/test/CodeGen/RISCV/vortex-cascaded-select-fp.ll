; A cascaded FP select lowered for Vortex's divergence (VX_SPLIT/VX_JOIN) takes
; the inner PHI's register class from the select (FPR32/FPR64, GPRF32/GPRPair
; under Zfinx/Zdinx). With a GPR PHI the Zfinx/Zdinx cases and RV32 with D
; (f64 in a 32-bit GPR) crashed in copyPhysReg, and with F/D the value made a
; round trip through an integer register (no fmv.x.w or fmv.x.d with F/D).
; The last vx_join and the conversion may come in either order. On RV64 with
; Zdinx and Zicond both selects are integer selects (ZINX64): no branch.
; RUN: llc -mtriple=riscv64 -mattr=+m,+zdinx,+zicond,+xvortex -target-abi=lp64 \
; RUN:   -verify-machineinstrs < %s | FileCheck %s --check-prefix=ZINX64
; Without Zicond the RV64 Zdinx selects stay branches, so the GPR PHIs that
; crashed copyPhysReg are still made (S64N).
; RUN: llc -mtriple=riscv64 -mattr=+m,+zdinx,+xvortex -target-abi=lp64 \
; RUN:   -verify-machineinstrs < %s | FileCheck %s --check-prefix=S64N
; RUN: llc -mtriple=riscv32 -mattr=+m,+zdinx,+zicond,+xvortex -target-abi=ilp32 \
; RUN:   -verify-machineinstrs < %s | FileCheck %s --check-prefixes=ALL,S64
; RUN: llc -mtriple=riscv32 -mattr=+m,+zfinx,+zicond,+xvortex -target-abi=ilp32 \
; RUN:   -verify-machineinstrs < %s | FileCheck %s --check-prefixes=ALL
; RUN: llc -mtriple=riscv64 -mattr=+m,+d,+zicond,+xvortex -target-abi=lp64d \
; RUN:   -verify-machineinstrs < %s | FileCheck %s --check-prefixes=ALL,S32,S64
; RUN: llc -mtriple=riscv32 -mattr=+m,+f,+d,+zicond,+xvortex -target-abi=ilp32d \
; RUN:   -verify-machineinstrs < %s | FileCheck %s --check-prefixes=ALL,S32,S64
; RUN: llc -mtriple=riscv32 -mattr=+m,+f,+zicond,+xvortex -target-abi=ilp32f \
; RUN:   -verify-machineinstrs < %s | FileCheck %s --check-prefixes=ALL,S32
; RUN: llc -mtriple=riscv64 -mattr=+m,+d,+zicond,+xvortex -target-abi=lp64d \
; RUN:   < %s | FileCheck %s --check-prefixes=FD
; RUN: llc -mtriple=riscv32 -mattr=+m,+f,+zicond,+xvortex -target-abi=ilp32f \
; RUN:   < %s | FileCheck %s --check-prefixes=FD

define i32 @select_f32(float %x, i1 %c) {
; ALL-LABEL: select_f32:
; S32: vx_split
; S32: vx_split
; S32-DAG: vx_join
; S32-DAG: vx_join
; ALL-DAG: fcvt.w.s
; S64N-LABEL: select_f32:
; S64N: vx_split
; S64N: vx_join
; S64N: vx_split
; S64N: vx_join
; S64N: fcvt.w.s
; ZINX64-LABEL: select_f32:
; ZINX64-NOT: vx_split
; ZINX64: czero.nez
; ZINX64-NEXT: fcvt.w.s
; FD-LABEL: select_f32:
; FD-NOT: fmv.x.w
; FD: fcvt.w.s
  %lt = fcmp olt float %x, 0.000000e+00
  %a = select i1 %c, float 0x41F0000000000000, float 0.000000e+00
  %b = select i1 %lt, float 0.000000e+00, float %a
  %r = fptosi float %b to i32
  ret i32 %r
}

define i32 @select_f64(double %x, i1 %c) {
; ALL-LABEL: select_f64:
; S64: vx_split
; S64: vx_split
; S64-DAG: vx_join
; S64-DAG: vx_join
; S64-DAG: fcvt.w.d
; S64N-LABEL: select_f64:
; S64N: vx_split
; S64N: vx_join
; S64N: vx_split
; S64N: vx_join
; S64N: fcvt.w.d
; ZINX64-LABEL: select_f64:
; ZINX64-NOT: vx_split
; ZINX64: czero.nez
; ZINX64-NEXT: fcvt.w.d
; FD-LABEL: select_f64:
; FD-NOT: fmv.x.d
; FD: ret
  %lt = fcmp olt double %x, 0.000000e+00
  %a = select i1 %c, double 4.0e+09, double 0.000000e+00
  %b = select i1 %lt, double 0.000000e+00, double %a
  %r = fptosi double %b to i32
  ret i32 %r
}
