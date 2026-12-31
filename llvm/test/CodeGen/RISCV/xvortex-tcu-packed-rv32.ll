; RUN: split-file %s %t
; RUN: not llc -mtriple=riscv32 -mattr=+xvortex,+xvortextcu,+zfinx \
; RUN:   < %t/wmma8p.ll 2>&1 | FileCheck %s --check-prefix=WMMA
; RUN: not llc -mtriple=riscv32 -mattr=+xvortex,+xvortextcu,+zfinx \
; RUN:   < %t/wmma4p.ll 2>&1 | FileCheck %s --check-prefix=WMMA
; RUN: not llc -O0 -mtriple=riscv32 -mattr=+xvortex,+xvortextcu,+zfinx \
; RUN:   < %t/wmma4p.ll 2>&1 | FileCheck %s --check-prefix=WMMA
; RUN: not llc -mtriple=riscv32 -mattr=+xvortex,+xvortextcu,+zfinx \
; RUN:   < %t/ss8p.ll 2>&1 | FileCheck %s --check-prefix=WGMMA
; RUN: not llc -mtriple=riscv32 -mattr=+xvortex,+xvortextcu,+zfinx \
; RUN:   < %t/rs8p.ll 2>&1 | FileCheck %s --check-prefix=WGMMA
; RUN: not llc -mtriple=riscv32 -mattr=+xvortex,+xvortextcu,+zfinx \
; RUN:   < %t/ldm.ll 2>&1 | FileCheck %s --check-prefix=LDM
; RUN: not llc -mtriple=riscv32 -mattr=+xvortex,+xvortextcu,+zfinx \
; RUN:   < %t/stm.ll 2>&1 | FileCheck %s --check-prefix=STM
; RUN: not llc -mtriple=riscv64 -mattr=+xvortex,+xvortextcu,+zdinx \
; RUN:   < %t/ldm32.ll 2>&1 | FileCheck %s --check-prefix=LDM

; The packed TCU intrinsics (i64 lanes, two fragment words a register) exist
; on XLEN 64 only; vx_ldm/vx_stm take lanes of XLEN bits. Say so instead of
; failing in type legalization.

; WMMA: LLVM ERROR: vx_wmma on packed (i64) fragments needs RV64
; WGMMA: LLVM ERROR: vx_wgmma on packed (i64) groups needs RV64
; LDM: LLVM ERROR: vx_ldm needs fragment and address lanes of XLEN bits (i32 on RV32, i64 on RV64)
; STM: LLVM ERROR: vx_stm needs fragment and address lanes of XLEN bits (i32 on RV32, i64 on RV64)

;--- wmma8p.ll
declare { i64, i64, i64, i64 } @llvm.riscv.vx.wmma8p(i64, i64, i64, i64, i64, i64, i64, i64, i64, i64, i64, i64, i32, i32, i32)
define { i64, i64, i64, i64 } @wmma8p(i64 %c0, i64 %c1, i64 %c2, i64 %c3, i64 %a0, i64 %a1, i64 %a2, i64 %a3, i64 %b0, i64 %b1, i64 %b2, i64 %b3) {
  %r = call { i64, i64, i64, i64 } @llvm.riscv.vx.wmma8p(i64 %c0, i64 %c1, i64 %c2, i64 %c3, i64 %a0, i64 %a1, i64 %a2, i64 %a3, i64 %b0, i64 %b1, i64 %b2, i64 %b3, i32 0, i32 1, i32 0)
  ret { i64, i64, i64, i64 } %r
}

;--- wmma4p.ll
declare { i64, i64, i64, i64 } @llvm.riscv.vx.wmma4p(i64, i64, i64, i64, i64, i64, i64, i64, i64, i64, i32, i32, i32)
define { i64, i64, i64, i64 } @wmma4p(i64 %c0, i64 %c1, i64 %c2, i64 %c3, i64 %a0, i64 %a1, i64 %a2, i64 %a3, i64 %b0, i64 %b1) {
  %r = call { i64, i64, i64, i64 } @llvm.riscv.vx.wmma4p(i64 %c0, i64 %c1, i64 %c2, i64 %c3, i64 %a0, i64 %a1, i64 %a2, i64 %a3, i64 %b0, i64 %b1, i32 0, i32 3, i32 1)
  ret { i64, i64, i64, i64 } %r
}

;--- ss8p.ll
declare <4 x i64> @llvm.riscv.vx.wgmma.ss.v4i64(<4 x i64>, i32, i32, i32, i32, i32)
define <4 x i64> @ss8p(<4 x i64> %c, i32 %a, i32 %b) {
  %d = call <4 x i64> @llvm.riscv.vx.wgmma.ss.v4i64(<4 x i64> %c, i32 %a, i32 %b, i32 1, i32 0, i32 0)
  ret <4 x i64> %d
}

;--- rs8p.ll
declare <4 x i64> @llvm.riscv.vx.wgmma.rsp.v4i64(<4 x i64>, <2 x i64>, i32, i32, i32, i32)
define <4 x i64> @rs8p(<4 x i64> %c, <2 x i64> %a, i32 %b) {
  %d = call <4 x i64> @llvm.riscv.vx.wgmma.rsp.v4i64(<4 x i64> %c, <2 x i64> %a, i32 %b, i32 1, i32 0, i32 0)
  ret <4 x i64> %d
}

;--- ldm.ll
declare <4 x i64> @llvm.riscv.vx.ldm.v4i64.v2i64(<2 x i64>, i32 immarg)
define <4 x i64> @ldm(<2 x i64> %g) {
  %a = call <4 x i64> @llvm.riscv.vx.ldm.v4i64.v2i64(<2 x i64> %g, i32 0)
  ret <4 x i64> %a
}

;--- stm.ll
declare void @llvm.riscv.vx.stm.v4i64.v2i64(<4 x i64>, <2 x i64>, i32 immarg)
define void @stm(<4 x i64> %c, <2 x i64> %g) {
  call void @llvm.riscv.vx.stm.v4i64.v2i64(<4 x i64> %c, <2 x i64> %g, i32 4)
  ret void
}

;--- ldm32.ll
declare <4 x i32> @llvm.riscv.vx.ldm.v4i32.v2i32(<2 x i32>, i32 immarg)
define <4 x i32> @ldm32(<2 x i32> %g) {
  %a = call <4 x i32> @llvm.riscv.vx.ldm.v4i32.v2i32(<2 x i32> %g, i32 0)
  ret <4 x i32> %a
}
