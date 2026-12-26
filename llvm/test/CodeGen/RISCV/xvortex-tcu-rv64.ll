; RUN: llc -mtriple=riscv64 -mattr=+xvortex,+zdinx,+zhinx,+xvortextcu \
; RUN:   -riscv-vortex-max-regs=256 -verify-machineinstrs < %s | FileCheck %s

; The tensor-core intrinsics select on RV64: the WGMMA descriptors and the
; TMEM addresses (i32 operands) are widened to XLen, and the control
; intrinsics take XLen operands.

; CHECK-LABEL: wgmma_ss:
; CHECK:         vx_wgmma x{{[0-9]+}}, 1, 8
define <8 x float> @wgmma_ss(<8 x float> %c, i32 %a, i32 %b) {
  %d = call <8 x float> @llvm.riscv.vx.wgmma.ss.v8f32(<8 x float> %c, i32 %a, i32 %b, i32 1, i32 0, i32 0)
  ret <8 x float> %d
}

; CHECK-LABEL: wgmma_rs:
; CHECK:         vx_wgmma x{{[0-9]+}}, 1, 2
define <16 x float> @wgmma_rs(<16 x float> %c, <4 x float> %a, i32 %b) {
  %d = call <16 x float> @llvm.riscv.vx.wgmma.rs.v16f32(<16 x float> %c, <4 x float> %a, i32 %b, i32 1, i32 0, i32 0)
  ret <16 x float> %d
}

; CHECK-LABEL: tmem:
; CHECK:         vx_tmem_ld x{{[0-9]+}}, a0, 16
; CHECK:         vx_tmem_st x{{[0-9]+}}, a1, 16
define void @tmem(i32 %a, i32 %b) {
  %v = call <16 x float> @llvm.riscv.vx.tmem.ld.v16f32(i32 %a, i32 0)
  call void @llvm.riscv.vx.tmem.st.v16f32(i32 %b, <16 x float> %v, i32 0)
  ret void
}

; CHECK-LABEL: ctl:
; CHECK:         vx_wg_commit a4, a5
; CHECK:         vx_wg_wait a4, a5
; CHECK:         vx_tmem_alloc
; CHECK:         vx_tc_mma a3, a1, a2
; CHECK:         vx_tc_commit a4, a5
; CHECK:         vx_tc_cp a4, a5
; CHECK:         vx_tmem_dealloc
define void @ctl(i64 %n, i64 %idesc, i64 %a, i64 %b, i64 %bar, i64 %ph) {
  call void @llvm.riscv.vx.wg.commit.i64(i64 %bar, i64 %ph)
  call void @llvm.riscv.vx.wg.wait.i64(i64 %bar, i64 %ph)
  %t = call i64 @llvm.riscv.vx.tmem.alloc.i64(i64 %n)
  call void @llvm.riscv.vx.tc.mma.i64(i64 %idesc, i64 %a, i64 %b)
  call void @llvm.riscv.vx.tc.commit.i64(i64 %bar, i64 %ph)
  call void @llvm.riscv.vx.tc.cp.i64(i64 %bar, i64 %ph)
  call void @llvm.riscv.vx.tmem.dealloc.i64(i64 %t, i64 %n)
  ret void
}

declare <8 x float> @llvm.riscv.vx.wgmma.ss.v8f32(<8 x float>, i32, i32, i32, i32, i32)
declare <16 x float> @llvm.riscv.vx.wgmma.rs.v16f32(<16 x float>, <4 x float>, i32, i32, i32, i32)
declare <16 x float> @llvm.riscv.vx.tmem.ld.v16f32(i32, i32)
declare void @llvm.riscv.vx.tmem.st.v16f32(i32, <16 x float>, i32)
declare void @llvm.riscv.vx.wg.commit.i64(i64, i64)
declare void @llvm.riscv.vx.wg.wait.i64(i64, i64)
declare i64 @llvm.riscv.vx.tmem.alloc.i64(i64)
declare void @llvm.riscv.vx.tc.mma.i64(i64, i64, i64)
declare void @llvm.riscv.vx.tc.commit.i64(i64, i64)
declare void @llvm.riscv.vx.tc.cp.i64(i64, i64)
declare void @llvm.riscv.vx.tmem.dealloc.i64(i64, i64)
