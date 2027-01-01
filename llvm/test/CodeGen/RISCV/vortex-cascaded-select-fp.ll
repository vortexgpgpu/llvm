; A cascaded FP select lowered for Vortex's divergence (VX_SPLIT/VX_JOIN) takes
; the inner PHI's register class from the select (FPR32/FPR64, GPRF32/GPRPair
; under Zfinx/Zdinx). With a GPR PHI the Zfinx/Zdinx cases and RV32 with D
; (f64 in a 32-bit GPR) crashed in copyPhysReg, and with F/D the value made a
; round trip through an integer register (no fmv.x.w or fmv.x.d with F/D).
; The last vx_join and the conversion may come in either order. On RV64 with
; Zdinx and Zicond both selects are integer selects (ZINX64): no branch.
; RUN: llc -mtriple=riscv64 -mattr=+m,+zdinx,+zicond,+xvortex -target-abi=lp64 \
; RUN:   -verify-machineinstrs < %s | FileCheck %s --check-prefix=ZINX64
; Without Zicond (S64N) VortexBranchDivergence turns divergent IR selects into
; branches before ISel (select_f32/select_f64: sequential split/join pairs).
; Selects on vx.uniform conditions skip that pass and reach the cascaded
; Select_FPR*INX pseudo, whose divergent form is nested split/split/join/join:
; they cover the GPRF32 (f32) and GPR (f64) inner PHIs of RV64 Zfinx/Zdinx.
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

; Uniform conditions: no IR unswitch, so the cascaded select pseudo is used.
define i32 @select_f32_uniform(float %x, i32 %ci) {
; ALL-LABEL: select_f32_uniform:
; S64N-LABEL: select_f32_uniform:
; S64N: vx_split
; S64N-NOT: vx_join
; S64N: vx_split
; S64N-DAG: vx_join
; S64N-DAG: vx_join
; S64N-DAG: fcvt.w.s
; ZINX64-LABEL: select_f32_uniform:
; ZINX64-NOT: vx_split
; ZINX64: czero.eqz
; ZINX64-NEXT: czero.nez
; ZINX64-NEXT: fcvt.w.s
; FD-LABEL: select_f32_uniform:
; FD-NOT: fmv.x.w
; FD: fcvt.w.s
  %cu = call i32 @llvm.riscv.vx.uniform.i32.i32(i32 %ci)
  %c = icmp ne i32 %cu, 0
  %xi = bitcast float %x to i32
  %xu = call i32 @llvm.riscv.vx.uniform.i32.i32(i32 %xi)
  %xf = bitcast i32 %xu to float
  %lt = fcmp olt float %xf, 0.000000e+00
  %a = select i1 %c, float 0x41F0000000000000, float 0.000000e+00
  %b = select i1 %lt, float 0.000000e+00, float %a
  %r = fptosi float %b to i32
  ret i32 %r
}

define i32 @select_f64_uniform(double %x, i32 %ci) {
; ALL-LABEL: select_f64_uniform:
; S64N-LABEL: select_f64_uniform:
; S64N: vx_split
; S64N-NOT: vx_join
; S64N: vx_split
; S64N-DAG: vx_join
; S64N-DAG: vx_join
; S64N-DAG: fcvt.w.d
; ZINX64-LABEL: select_f64_uniform:
; ZINX64-NOT: vx_split
; ZINX64: czero.eqz
; ZINX64-NEXT: czero.nez
; ZINX64-NEXT: fcvt.w.d
; FD-LABEL: select_f64_uniform:
; FD-NOT: fmv.x.d
; FD: ret
  %cu = call i32 @llvm.riscv.vx.uniform.i32.i32(i32 %ci)
  %c = icmp ne i32 %cu, 0
  %xi = bitcast double %x to i64
  %xu = call i64 @llvm.riscv.vx.uniform.i64.i64(i64 %xi)
  %xf = bitcast i64 %xu to double
  %lt = fcmp olt double %xf, 0.000000e+00
  %a = select i1 %c, double 4.0e+09, double 0.000000e+00
  %b = select i1 %lt, double 0.000000e+00, double %a
  %r = fptosi double %b to i32
  ret i32 %r
}

declare i32 @llvm.riscv.vx.uniform.i32.i32(i32)
declare i64 @llvm.riscv.vx.uniform.i64.i64(i64)
