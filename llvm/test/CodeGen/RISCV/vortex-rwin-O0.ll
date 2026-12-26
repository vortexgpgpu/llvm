; RUN: llc -mtriple=riscv32 -mattr=+m,+xvortex,+zfinx -O0 -verify-machineinstrs \
; RUN:   -riscv-vortex-max-regs=64 < %s | FileCheck %s
; RUN: llc -mtriple=riscv32 -mattr=+m,+xvortex,+zfinx -O0 -verify-machineinstrs \
; RUN:   -riscv-vortex-max-regs=256 < %s | FileCheck %s

; Register windows at -O0: the fast register allocator puts the eight-lane
; group in the registers above x31, the placement writes the windows around
; it, and the replay after the late branch relaxation (which fails the
; compile on a wrong window, or on windows not zero at the return) passes.

; CHECK-LABEL: sum:
; CHECK:         vx_rwin 1, 0, 0, 0
; CHECK-NEXT:    lw x40, 16(sp)
; CHECK:         vx_rwin 0, 0, 0, 0
; CHECK:         ret

define void @sum(ptr %out, ptr %in, i32 %n) {
entry:
  %a = alloca [64 x float], align 4
  br label %fill
fill:
  %i = phi i32 [ 0, %entry ], [ %i1, %fill ]
  %pi = getelementptr inbounds float, ptr %in, i32 %i
  %v = load float, ptr %pi, align 4
  %pa = getelementptr inbounds [64 x float], ptr %a, i32 0, i32 %i
  store float %v, ptr %pa, align 4
  %i1 = add i32 %i, 1
  %c = icmp ult i32 %i1, 64
  br i1 %c, label %fill, label %done
done:
  %v0 = load <8 x float>, ptr %a, align 4
  %p1 = getelementptr inbounds float, ptr %a, i32 8
  %v1 = load <8 x float>, ptr %p1, align 4
  %s = fadd <8 x float> %v0, %v1
  %m = fmul <8 x float> %s, %v1
  store <8 x float> %m, ptr %out, align 4
  ret void
}
