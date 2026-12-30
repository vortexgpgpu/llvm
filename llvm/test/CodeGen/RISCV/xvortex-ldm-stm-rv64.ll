; RUN: llc -mtriple=riscv64 -mattr=+zfinx,+xvortex,+xvortextcu \
; RUN:   -riscv-vortex-max-regs=64 -verify-machineinstrs < %s | FileCheck %s

; On RV64 vx_ldm/vx_stm move fragments of 64-bit lanes (two fragment words a
; register). A 4-register fragment takes any even base of a window, so a
; packed A loaded by vx_ldm goes to vx_wmma's A operand (2 mod 4) without
; register moves, and the store reads the accumulator where the MMA wrote it.

declare <2 x i64> @llvm.riscv.vx.ldm.v2i64.v2i64(<2 x i64>, i32 immarg)
declare <4 x i64> @llvm.riscv.vx.ldm.v4i64.v2i64(<2 x i64>, i32 immarg)
declare <4 x i64> @llvm.riscv.vx.ldm.v4i64.v4i64(<4 x i64>, i32 immarg)
declare <8 x i64> @llvm.riscv.vx.ldm.v8i64.v2i64(<2 x i64>, i32 immarg)
declare void @llvm.riscv.vx.stm.v2i64.v2i64(<2 x i64>, <2 x i64>, i32 immarg)
declare void @llvm.riscv.vx.stm.v4i64.v2i64(<4 x i64>, <2 x i64>, i32 immarg)
declare void @llvm.riscv.vx.stm.v8i64.v2i64(<8 x i64>, <2 x i64>, i32 immarg)
declare { i64, i64, i64, i64 } @llvm.riscv.vx.wmma8p(i64, i64, i64, i64, i64, i64, i64, i64, i64, i64, i64, i64, i32, i32, i32)

; One vx_ldm per operand, one vx_stm of the result; no moves between them.
define void @ldm_wmma_stm(<2 x i64> %ga, <2 x i64> %gb, <2 x i64> %gc) {
; CHECK-LABEL: ldm_wmma_stm:
; CHECK-DAG:   vx_ldm [[A:[a-z0-9]+]], 0(
; CHECK-DAG:   vx_ldm [[B:[a-z0-9]+]], 2(
; CHECK-DAG:   vx_ldm [[C:[a-z0-9]+]], 4(
; CHECK-NOT:   mv
; CHECK:       vx_wmma [[C]], [[A]], [[B]],
; CHECK-NOT:   mv
; CHECK:       vx_stm [[C]], 4(
entry:
  %a = call <4 x i64> @llvm.riscv.vx.ldm.v4i64.v2i64(<2 x i64> %ga, i32 0)
  %b = call <4 x i64> @llvm.riscv.vx.ldm.v4i64.v2i64(<2 x i64> %gb, i32 2)
  %c = call <4 x i64> @llvm.riscv.vx.ldm.v4i64.v2i64(<2 x i64> %gc, i32 4)
  %a0 = extractelement <4 x i64> %a, i32 0
  %a1 = extractelement <4 x i64> %a, i32 1
  %a2 = extractelement <4 x i64> %a, i32 2
  %a3 = extractelement <4 x i64> %a, i32 3
  %b0 = extractelement <4 x i64> %b, i32 0
  %b1 = extractelement <4 x i64> %b, i32 1
  %b2 = extractelement <4 x i64> %b, i32 2
  %b3 = extractelement <4 x i64> %b, i32 3
  %c0 = extractelement <4 x i64> %c, i32 0
  %c1 = extractelement <4 x i64> %c, i32 1
  %c2 = extractelement <4 x i64> %c, i32 2
  %c3 = extractelement <4 x i64> %c, i32 3
  %d = call { i64, i64, i64, i64 } @llvm.riscv.vx.wmma8p(i64 %c0, i64 %c1, i64 %c2, i64 %c3, i64 %a0, i64 %a1, i64 %a2, i64 %a3, i64 %b0, i64 %b1, i64 %b2, i64 %b3, i32 0, i32 0, i32 0)
  %d0 = extractvalue { i64, i64, i64, i64 } %d, 0
  %d1 = extractvalue { i64, i64, i64, i64 } %d, 1
  %d2 = extractvalue { i64, i64, i64, i64 } %d, 2
  %d3 = extractvalue { i64, i64, i64, i64 } %d, 3
  %v0 = insertelement <4 x i64> poison, i64 %d0, i32 0
  %v1 = insertelement <4 x i64> %v0, i64 %d1, i32 1
  %v2 = insertelement <4 x i64> %v1, i64 %d2, i32 2
  %v3 = insertelement <4 x i64> %v2, i64 %d3, i32 3
  call void @llvm.riscv.vx.stm.v4i64.v2i64(<4 x i64> %v3, <2 x i64> %gc, i32 4)
  ret void
}

; The 4-row-group and 8-register forms.
define void @ldm_j4_g8(<4 x i64> %g4, <2 x i64> %g2) {
; CHECK-LABEL: ldm_j4_g8:
; CHECK:       vx_ldm [[F:[a-z0-9]+]], 16(
; CHECK:       vx_ldm [[W:[a-z0-9]+]], 5(
; CHECK:       vx_stm [[W]], 5(
; CHECK:       vx_stm [[F]], 16(
entry:
  %f = call <4 x i64> @llvm.riscv.vx.ldm.v4i64.v4i64(<4 x i64> %g4, i32 16)
  %w = call <8 x i64> @llvm.riscv.vx.ldm.v8i64.v2i64(<2 x i64> %g2, i32 5)
  call void @llvm.riscv.vx.stm.v8i64.v2i64(<8 x i64> %w, <2 x i64> %g2, i32 5)
  call void @llvm.riscv.vx.stm.v4i64.v2i64(<4 x i64> %f, <2 x i64> %g2, i32 16)
  ret void
}

; The 2-register form: the packed B of the one-sub-block shapes.
define void @ldm2(<2 x i64> %g2) {
; CHECK-LABEL: ldm2:
; CHECK:       vx_ldm [[B:[a-z0-9]+]], 2(
; CHECK:       vx_stm [[B]], 2(
entry:
  %b = call <2 x i64> @llvm.riscv.vx.ldm.v2i64.v2i64(<2 x i64> %g2, i32 2)
  call void @llvm.riscv.vx.stm.v2i64.v2i64(<2 x i64> %b, <2 x i64> %g2, i32 2)
  ret void
}
