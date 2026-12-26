; RUN: llc -mtriple=riscv32 -mattr=+xvortex < %s | FileCheck %s --check-prefix=RV32

; llvm.riscv.vx.tex.i32 (RV32) selects vx_tex.s0/.s1/.d from its funct2
; immediate. The latency and the RV64 form are in xvortex-tex.ll.

declare i32 @llvm.riscv.vx.tex.i32(i32 immarg, i32, i32, i32)

define i32 @tex_s0_rv32(i32 %u, i32 %v, i32 %l) nounwind {
; RV32-LABEL: tex_s0_rv32:
; RV32:         vx_tex.s0 a0, a0, a1, a2
; RV32-NEXT:    ret
  %t = call i32 @llvm.riscv.vx.tex.i32(i32 0, i32 %u, i32 %v, i32 %l)
  ret i32 %t
}

define i32 @tex_s1_rv32(i32 %u, i32 %v, i32 %l) nounwind {
; RV32-LABEL: tex_s1_rv32:
; RV32:         vx_tex.s1 a0, a0, a1, a2
; RV32-NEXT:    ret
  %t = call i32 @llvm.riscv.vx.tex.i32(i32 1, i32 %u, i32 %v, i32 %l)
  ret i32 %t
}

define i32 @tex_d_rv32(i32 %u, i32 %v, i32 %l) nounwind {
; RV32-LABEL: tex_d_rv32:
; RV32:         vx_tex.d a0, a0, a1, a2
; RV32-NEXT:    ret
  %t = call i32 @llvm.riscv.vx.tex.i32(i32 2, i32 %u, i32 %v, i32 %l)
  ret i32 %t
}
