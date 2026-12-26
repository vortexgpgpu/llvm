; RUN: llc -mtriple=riscv64 -mattr=+m,+xvortex < %s | FileCheck %s --check-prefix=RV64

; llvm.riscv.vx.tex selects vx_tex.s0/.s1/.d from its funct2 immediate, and
; RISCVInstrInfo::isHighLatencyDef gives the texel the TEX latency: the
; scheduler issues the sample before independent work that precedes it in the
; IR, so that work fills the shadow before the first use. The same sample as
; inline asm (latency 1) keeps the IR order, which is what the intrinsic fixes.

declare i64 @llvm.riscv.vx.tex.i64(i64 immarg, i64, i64, i64)

define i64 @tex_s0_rv64(i64 %u, i64 %v, i64 %l) nounwind {
; RV64-LABEL: tex_s0_rv64:
; RV64:         vx_tex.s0 a0, a0, a1, a2
; RV64-NEXT:    ret
  %t = call i64 @llvm.riscv.vx.tex.i64(i64 0, i64 %u, i64 %v, i64 %l)
  ret i64 %t
}

define i64 @tex_s1_rv64(i64 %u, i64 %v, i64 %l) nounwind {
; RV64-LABEL: tex_s1_rv64:
; RV64:         vx_tex.s1 a0, a0, a1, a2
; RV64-NEXT:    ret
  %t = call i64 @llvm.riscv.vx.tex.i64(i64 1, i64 %u, i64 %v, i64 %l)
  ret i64 %t
}

; On RV64 the TEX unit reads the low 32 bits of u, v and lod, so the zero
; extensions are dropped (no slli/srli pairs).
define i64 @tex_d_rv64(i32 %u, i32 %v, i32 %l) nounwind {
; RV64-LABEL: tex_d_rv64:
; RV64-NOT:     slli
; RV64-NOT:     srli
; RV64:         vx_tex.d a0, a0, a1, a2
; RV64-NEXT:    ret
  %u64 = zext i32 %u to i64
  %v64 = zext i32 %v to i64
  %l64 = zext i32 %l to i64
  %t = call i64 @llvm.riscv.vx.tex.i64(i64 2, i64 %u64, i64 %v64, i64 %l64)
  ret i64 %t
}

; The latency: the multiply chain precedes the sample in the IR and does not
; feed it; with the TEX latency the sample is scheduled first.
define i64 @tex_latency_intrinsic(i64 %u, i64 %v, i64 %l, i64 %a, i64 %b) nounwind {
; RV64-LABEL: tex_latency_intrinsic:
; RV64:         vx_tex.d a0, a0, a1, a2
; RV64-NEXT:    mul a1, a3, a4
; RV64-NEXT:    mul a1, a1, a3
; RV64-NEXT:    add a0, a0, a1
; RV64-NEXT:    ret
  %x = mul i64 %a, %b
  %y = mul i64 %x, %a
  %t = call i64 @llvm.riscv.vx.tex.i64(i64 2, i64 %u, i64 %v, i64 %l)
  %r = add i64 %t, %y
  ret i64 %r
}

define i64 @tex_latency_asm(i64 %u, i64 %v, i64 %l, i64 %a, i64 %b) nounwind {
; RV64-LABEL: tex_latency_asm:
; RV64:         mul a4, a3, a4
; RV64-NEXT:    mul a3, a4, a3
; RV64-NEXT:    #APP
; RV64-NEXT:    .insn r4 43, 5, 2, a0, a0, a1, a2
; RV64-NEXT:    #NO_APP
; RV64-NEXT:    add a0, a0, a3
; RV64-NEXT:    ret
  %x = mul i64 %a, %b
  %y = mul i64 %x, %a
  %t = call i64 asm sideeffect ".insn r4 43, 5, 2, $0, $1, $2, $3", "=r,r,r,r"(i64 %u, i64 %v, i64 %l)
  %r = add i64 %t, %y
  ret i64 %r
}
