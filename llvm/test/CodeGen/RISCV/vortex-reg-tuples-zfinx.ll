; RUN: llc -mtriple=riscv32 -mattr=+m,+zfinx,+xvortex \
; RUN:   -riscv-vortex-max-regs=32 \
; RUN:   -verify-machineinstrs < %s | FileCheck %s --check-prefix=OFF
; RUN: llc -mtriple=riscv32 -mattr=+m,+zfinx,+xvortex \
; RUN:   -riscv-vortex-max-regs=256 -verify-machineinstrs < %s \
; RUN:   | FileCheck %s --check-prefix=ON

; With register windows, Zfinx keeps f32 vectors in the GPR groups: a lane is
; the sub_32 of a register of the group. Without windows they are scalarized.

; The lanes are computed into their registers (no moves); without wide
; accesses the group is stored one register at a time, so its lanes need not
; stay together.
define void @build4(ptr %q, float %x, float %y) {
; OFF-LABEL: build4:
; OFF-COUNT-4: sw
;
; ON-LABEL: build4:
; ON-NOT:     mv
; ON-COUNT-4: sw
; ON-NEXT:    ret
  %a = fadd float %x, %y
  %b = fsub float %x, %y
  %c = fmul float %x, %y
  %d = fdiv float %x, %y
  %v0 = insertelement <4 x float> poison, float %a, i32 0
  %v1 = insertelement <4 x float> %v0, float %b, i32 1
  %v2 = insertelement <4 x float> %v1, float %c, i32 2
  %v3 = insertelement <4 x float> %v2, float %d, i32 3
  store <4 x float> %v3, ptr %q, align 4
  ret void
}

; A lane of a group read by FP code, and a lane updated in place. The
; incoming lanes (a1..a4) are not an aligned quad, so the group costs a move.
define <4 x float> @lanes(<4 x float> %v, float %s) {
; OFF-LABEL: lanes:
; OFF-NOT:    mv
; OFF:        ret
;
; ON-LABEL: lanes:
; ON:         mv
; ON:         fmul.s
; ON:         ret
  %e = extractelement <4 x float> %v, i32 2
  %m = fmul float %e, %s
  %r = insertelement <4 x float> %v, float %m, i32 1
  ret <4 x float> %r
}
