; REQUIRES: asserts
; RUN: llc -mtriple=riscv32 -mattr=+m,+zfinx,+xvortex -O3 \
; RUN:   -riscv-vortex-sched-critical-first=0 \
; RUN:   -riscv-vortex-max-regs=64 -o /dev/null \
; RUN:   -debug-only=riscv-vortex-window-recolor < %s 2>&1 \
; RUN:   | FileCheck %s
; The scheduler's critical-first pick is off so that the allocation these
; checks follow does not move with the scheduling heuristics.

; Eleven <8 x i32> accumulators do not fit in 64 registers: the allocator spills
; groups of eight with PseudoVX_GPRG8_SPILL and reloads them. The recoloring
; prices those pseudos as their eight scalar accesses (the group in rs2 or rd,
; the stack slot in rs1) and the group copies as eight moves, and exchanges
; two aligned blocks of eight.

; CHECK: Recolor exchange of 8 from 16 and 40
; CHECK: Recolor spill: cost 1.570000e+02 -> 1.220000e+02, 115 values moved

define void @spill(ptr %a, ptr %s, ptr %out, i32 %n) {
entry:
  br label %loop
loop:
  %i = phi i32 [0, %entry], [%i.next, %loop]
  %v0 = phi <8 x i32> [zeroinitializer, %entry], [%v0.n, %loop]
  %v1 = phi <8 x i32> [zeroinitializer, %entry], [%v1.n, %loop]
  %v2 = phi <8 x i32> [zeroinitializer, %entry], [%v2.n, %loop]
  %v3 = phi <8 x i32> [zeroinitializer, %entry], [%v3.n, %loop]
  %v4 = phi <8 x i32> [zeroinitializer, %entry], [%v4.n, %loop]
  %v5 = phi <8 x i32> [zeroinitializer, %entry], [%v5.n, %loop]
  %v6 = phi <8 x i32> [zeroinitializer, %entry], [%v6.n, %loop]
  %v7 = phi <8 x i32> [zeroinitializer, %entry], [%v7.n, %loop]
  %v8 = phi <8 x i32> [zeroinitializer, %entry], [%v8.n, %loop]
  %v9 = phi <8 x i32> [zeroinitializer, %entry], [%v9.n, %loop]
  %v10 = phi <8 x i32> [zeroinitializer, %entry], [%v10.n, %loop]
  %p = getelementptr <8 x i32>, ptr %a, i32 %i
  %q0 = getelementptr <8 x i32>, ptr %p, i32 0
  %x0 = load <8 x i32>, ptr %q0, align 4
  %v0.n = add <8 x i32> %v0, %x0
  %q1 = getelementptr <8 x i32>, ptr %p, i32 1
  %x1 = load <8 x i32>, ptr %q1, align 4
  %v1.n = add <8 x i32> %v1, %x1
  %q2 = getelementptr <8 x i32>, ptr %p, i32 2
  %x2 = load <8 x i32>, ptr %q2, align 4
  %v2.n = add <8 x i32> %v2, %x2
  %q3 = getelementptr <8 x i32>, ptr %p, i32 3
  %x3 = load <8 x i32>, ptr %q3, align 4
  %v3.n = add <8 x i32> %v3, %x3
  %q4 = getelementptr <8 x i32>, ptr %p, i32 4
  %x4 = load <8 x i32>, ptr %q4, align 4
  %v4.n = add <8 x i32> %v4, %x4
  %q5 = getelementptr <8 x i32>, ptr %p, i32 5
  %x5 = load <8 x i32>, ptr %q5, align 4
  %v5.n = add <8 x i32> %v5, %x5
  %q6 = getelementptr <8 x i32>, ptr %p, i32 6
  %x6 = load <8 x i32>, ptr %q6, align 4
  %v6.n = add <8 x i32> %v6, %x6
  %q7 = getelementptr <8 x i32>, ptr %p, i32 7
  %x7 = load <8 x i32>, ptr %q7, align 4
  %v7.n = add <8 x i32> %v7, %x7
  %q8 = getelementptr <8 x i32>, ptr %p, i32 8
  %x8 = load <8 x i32>, ptr %q8, align 4
  %v8.n = add <8 x i32> %v8, %x8
  %q9 = getelementptr <8 x i32>, ptr %p, i32 9
  %x9 = load <8 x i32>, ptr %q9, align 4
  %v9.n = add <8 x i32> %v9, %x9
  %q10 = getelementptr <8 x i32>, ptr %p, i32 10
  %x10 = load <8 x i32>, ptr %q10, align 4
  %v10.n = add <8 x i32> %v10, %x10
  %i.next = add i32 %i, 1
  %c = icmp ult i32 %i.next, %n
  br i1 %c, label %loop, label %exit
exit:
  %o0 = getelementptr <8 x i32>, ptr %out, i32 0
  store <8 x i32> %v0.n, ptr %o0, align 4
  %o1 = getelementptr <8 x i32>, ptr %out, i32 1
  store <8 x i32> %v1.n, ptr %o1, align 4
  %o2 = getelementptr <8 x i32>, ptr %out, i32 2
  store <8 x i32> %v2.n, ptr %o2, align 4
  %o3 = getelementptr <8 x i32>, ptr %out, i32 3
  store <8 x i32> %v3.n, ptr %o3, align 4
  %o4 = getelementptr <8 x i32>, ptr %out, i32 4
  store <8 x i32> %v4.n, ptr %o4, align 4
  %o5 = getelementptr <8 x i32>, ptr %out, i32 5
  store <8 x i32> %v5.n, ptr %o5, align 4
  %o6 = getelementptr <8 x i32>, ptr %out, i32 6
  store <8 x i32> %v6.n, ptr %o6, align 4
  %o7 = getelementptr <8 x i32>, ptr %out, i32 7
  store <8 x i32> %v7.n, ptr %o7, align 4
  %o8 = getelementptr <8 x i32>, ptr %out, i32 8
  store <8 x i32> %v8.n, ptr %o8, align 4
  %o9 = getelementptr <8 x i32>, ptr %out, i32 9
  store <8 x i32> %v9.n, ptr %o9, align 4
  %o10 = getelementptr <8 x i32>, ptr %out, i32 10
  store <8 x i32> %v10.n, ptr %o10, align 4
  ret void
}

