; RUN: rm -rf %t && split-file %s %t
;
; Without xvortextcu no TCU MMA or metadata-load intrinsic selects.
; RUN: not --crash llc -mtriple=riscv32 -mattr=+zfinx,+xvortex \
; RUN:     < %t/wmma.ll 2>&1 | FileCheck %t/wmma.ll
; RUN: not --crash llc -mtriple=riscv32 -mattr=+zfinx,+xvortex \
; RUN:     < %t/tcu_ld.ll 2>&1 | FileCheck %t/tcu_ld.ll
; RUN: not llc -mtriple=riscv32 -mattr=+zfinx,+xvortex \
; RUN:     -riscv-vortex-max-regs=256 < %t/wgmma.ll 2>&1 | FileCheck %t/wgmma.ll

;--- wmma.ll
; CHECK: LLVM ERROR: Cannot select: intrinsic %llvm.riscv.vx.wmma8
define float @f(float %x) {
  %r = call { float, float, float, float, float, float, float, float } @llvm.riscv.vx.wmma8(float %x, float %x, float %x, float %x, float %x, float %x, float %x, float %x, float %x, float %x, float %x, float %x, float %x, float %x, float %x, float %x, float %x, float %x, float %x, float %x, float %x, float %x, float %x, float %x, i32 0, i32 2, i32 0)
  %d = extractvalue { float, float, float, float, float, float, float, float } %r, 0
  ret float %d
}

;--- tcu_ld.ll
; CHECK: LLVM ERROR: Cannot select: intrinsic %llvm.riscv.vx.tcu.ld
define void @f(ptr %p) {
  call void @llvm.riscv.vx.tcu.ld(ptr %p, i32 16, i32 8)
  ret void
}

;--- wgmma.ll
; The group intrinsics are rewritten before type legalization, which tells.
; CHECK: LLVM ERROR: llvm.riscv.vx.wgmma.ss needs the XVortexTCU extension (+xvortextcu)
define <8 x float> @f(<8 x float> %c, i32 %a, i32 %b) {
  %d = call <8 x float> @llvm.riscv.vx.wgmma.ss.v8f32(<8 x float> %c, i32 %a, i32 %b, i32 2, i32 0, i32 0)
  ret <8 x float> %d
}
