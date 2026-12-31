; RUN: split-file %s %t
; RUN: not llc -mtriple=riscv32 -mattr=+xvortex,+xvortextcu,+zfinx \
; RUN:   < %t/ss32.ll 2>&1 | FileCheck %s --check-prefix=SS32
; RUN: not llc -mtriple=riscv32 -mattr=+xvortex,+xvortextcu,+zfinx \
; RUN:   < %t/rs16.ll 2>&1 | FileCheck %s --check-prefix=RS16
; RUN: not llc -mtriple=riscv32 -mattr=+xvortex,+xvortextcu,+zfinx \
; RUN:   < %t/st32.ll 2>&1 | FileCheck %s --check-prefix=ST32
; RUN: not llc -mtriple=riscv32 -mattr=+xvortex,+xvortextcu,+zfinx \
; RUN:   < %t/wmma8.ll 2>&1 | FileCheck %s --check-prefix=WMMA
; RUN: not llc -mtriple=riscv32 -mattr=+xvortex,+xvortextcu,+zfinx \
; RUN:   < %t/wmma4.ll 2>&1 | FileCheck %s --check-prefix=WMMA
; RUN: llc -mtriple=riscv32 -mattr=+xvortex,+xvortextcu,+zfinx \
; RUN:   -verify-machineinstrs < %t/ss8.ll | FileCheck %s --check-prefix=SS8

; Without register windows (32 registers per thread) there is no group of 32
; registers but x0's, no register A fragment at x56..x59 and no vx_wmma A
; group (an octet at 2 mod 4, above x31): say so instead of failing in the
; register allocator. An 8-register accumulator fits.

; SS32: LLVM ERROR: vx_wgmma on a group of 32 registers needs at least 64 registers per thread (-riscv-vortex-max-regs=32)
; RS16: LLVM ERROR: vx_wgmma with its A fragment in registers needs at least 64 registers per thread (-riscv-vortex-max-regs=32)
; ST32: LLVM ERROR: vx_tmem_st on a group of 32 registers needs at least 64 registers per thread (-riscv-vortex-max-regs=32)
; WMMA: LLVM ERROR: vx_wmma needs at least 64 registers per thread (-riscv-vortex-max-regs=32)
; SS8: vx_wgmma

;--- ss32.ll
define <32 x float> @ss32(<32 x float> %c, i32 %a, i32 %b) {
  %d = call <32 x float> @llvm.riscv.vx.wgmma.ss.v32f32(<32 x float> %c, i32 %a, i32 %b, i32 1, i32 0, i32 0)
  ret <32 x float> %d
}
declare <32 x float> @llvm.riscv.vx.wgmma.ss.v32f32(<32 x float>, i32, i32, i32, i32, i32)

;--- rs16.ll
define <16 x float> @rs16(<16 x float> %c, <4 x float> %a, i32 %b) {
  %d = call <16 x float> @llvm.riscv.vx.wgmma.rs.v16f32(<16 x float> %c, <4 x float> %a, i32 %b, i32 1, i32 0, i32 0)
  ret <16 x float> %d
}
declare <16 x float> @llvm.riscv.vx.wgmma.rs.v16f32(<16 x float>, <4 x float>, i32, i32, i32, i32)

;--- st32.ll
define void @st32(i32 %addr, <32 x float> %v) {
  call void @llvm.riscv.vx.tmem.st.v32f32(i32 %addr, <32 x float> %v, i32 0)
  ret void
}
declare void @llvm.riscv.vx.tmem.st.v32f32(i32, <32 x float>, i32)

;--- ss8.ll
define <8 x float> @ss8(<8 x float> %c, i32 %a, i32 %b) {
  %d = call <8 x float> @llvm.riscv.vx.wgmma.ss.v8f32(<8 x float> %c, i32 %a, i32 %b, i32 1, i32 0, i32 0)
  ret <8 x float> %d
}
declare <8 x float> @llvm.riscv.vx.wgmma.ss.v8f32(<8 x float>, i32, i32, i32, i32, i32)

;--- wmma8.ll
define { float, float, float, float, float, float, float, float } @wmma8(float %c0, float %c1, float %c2, float %c3, float %c4, float %c5, float %c6, float %c7, float %a0, float %a1, float %a2, float %a3, float %a4, float %a5, float %a6, float %a7, float %b0, float %b1, float %b2, float %b3, float %b4, float %b5, float %b6, float %b7) {
  %r = call { float, float, float, float, float, float, float, float } @llvm.riscv.vx.wmma8(float %c0, float %c1, float %c2, float %c3, float %c4, float %c5, float %c6, float %c7, float %a0, float %a1, float %a2, float %a3, float %a4, float %a5, float %a6, float %a7, float %b0, float %b1, float %b2, float %b3, float %b4, float %b5, float %b6, float %b7, i32 0, i32 2, i32 0)
  ret { float, float, float, float, float, float, float, float } %r
}
declare { float, float, float, float, float, float, float, float } @llvm.riscv.vx.wmma8(float, float, float, float, float, float, float, float, float, float, float, float, float, float, float, float, float, float, float, float, float, float, float, float, i32, i32, i32)

;--- wmma4.ll
define { float, float, float, float, float, float, float, float } @wmma4(float %c0, float %c1, float %c2, float %c3, float %c4, float %c5, float %c6, float %c7, float %a0, float %a1, float %a2, float %a3, float %a4, float %a5, float %a6, float %a7, float %b0, float %b1, float %b2, float %b3) {
  %r = call { float, float, float, float, float, float, float, float } @llvm.riscv.vx.wmma4(float %c0, float %c1, float %c2, float %c3, float %c4, float %c5, float %c6, float %c7, float %a0, float %a1, float %a2, float %a3, float %a4, float %a5, float %a6, float %a7, float %b0, float %b1, float %b2, float %b3, i32 0, i32 2, i32 0)
  ret { float, float, float, float, float, float, float, float } %r
}
declare { float, float, float, float, float, float, float, float } @llvm.riscv.vx.wmma4(float, float, float, float, float, float, float, float, float, float, float, float, float, float, float, float, float, float, float, float, i32, i32, i32)
