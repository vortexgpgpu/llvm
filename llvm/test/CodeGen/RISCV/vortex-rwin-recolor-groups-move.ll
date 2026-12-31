; REQUIRES: asserts
; RUN: llc -mtriple=riscv32 -mattr=+m,+zfinx,+xvortex -O3 \
; RUN:   -riscv-vortex-sched-critical-first=0 -riscv-vortex-sched-revert=false \
; RUN:   -riscv-vortex-max-regs=256 -o /dev/null \
; RUN:   -debug-only=riscv-vortex-window-recolor < %s 2>&1 \
; RUN:   | FileCheck %s
; RUN: llc -mtriple=riscv32 -mattr=+m,+zfinx,+xvortex -O3 \
; RUN:   -riscv-vortex-sched-critical-first=0 -riscv-vortex-sched-revert=false \
; RUN:   -riscv-vortex-max-regs=64 -o /dev/null \
; RUN:   -debug-only=riscv-vortex-window-recolor < %s 2>&1 \
; RUN:   | FileCheck %s --check-prefix=SCALARS
; The scheduler's critical-first pick and its reverts are off so that the
; allocation these checks follow does not move with the scheduling heuristics.

; The recoloring moves of <4 x i32> values, each a group of four registers:
; a group alone into a free aligned group of another window (value_move:
; x28..x31 -> x92..x95), and a field's values moved together, groups and
; scalars (group_move). An exchange of two aligned blocks moves every value in
; them, the scalars inside a block with the groups (exchange_scalars, in 64
; registers: x16 and x16..x19 -> x60 and x60..x63).

; CHECK:      Recolor exchange of 4 from 28 and 60
; CHECK:      Recolor value to window 2
; CHECK-NEXT: Recolor gain 2.000000e+00: %{{[0-9]+}} $x28_x29_x30_x31->$x92_x93_x94_x95{{$}}
; CHECK:      Recolor value_move: cost 5.800000e+01 -> 4.900000e+01, 7 values moved
; CHECK:      Recolor group to window 1
; CHECK-NEXT: Recolor gain 2.000000e+00: %{{[0-9]+}} $x13->$x49 %{{[0-9]+}} $x16_x17_x18_x19->$x52_x53_x54_x55 %{{[0-9]+}} $x16_x17_x18_x19->$x56_x57_x58_x59{{$}}
; CHECK:      Recolor group to window 1
; CHECK-NEXT: Recolor gain 2.000000e+00: {{.*}} %{{[0-9]+}} $x14->$x50 %{{[0-9]+}} $x15->$x51 {{.*}}
; CHECK:      Recolor group_move: cost 2.900000e+01 -> 2.400000e+01, 8 values moved

; SCALARS:      Recolor group_move: cost
; SCALARS:      Recolor exchange of 4 from 16 and 60
; SCALARS-NEXT: Recolor gain 1.400000e+01: %{{[0-9]+}} $x16->$x60 %{{[0-9]+}} $x16_x17_x18_x19->$x60_x61_x62_x63 {{.*}}
; SCALARS:      Recolor exchange_scalars: cost 5.000000e+01 -> 3.700000e+01, 10 values moved

define void @value_move(ptr %a, ptr %out, i32 %n) {
entry:
  br label %loop
loop:
  %i = phi i32 [0, %entry], [%i.next, %loop]
  %v0 = phi <4 x i32> [zeroinitializer, %entry], [%v0.n, %loop]
  %v1 = phi <4 x i32> [zeroinitializer, %entry], [%v1.n, %loop]
  %v2 = phi <4 x i32> [zeroinitializer, %entry], [%v2.n, %loop]
  %v3 = phi <4 x i32> [zeroinitializer, %entry], [%v3.n, %loop]
  %v4 = phi <4 x i32> [zeroinitializer, %entry], [%v4.n, %loop]
  %v5 = phi <4 x i32> [zeroinitializer, %entry], [%v5.n, %loop]
  %v6 = phi <4 x i32> [zeroinitializer, %entry], [%v6.n, %loop]
  %v7 = phi <4 x i32> [zeroinitializer, %entry], [%v7.n, %loop]
  %p = getelementptr <4 x i32>, ptr %a, i32 %i
  %q0 = getelementptr <4 x i32>, ptr %p, i32 0
  %x0 = load <4 x i32>, ptr %q0, align 4
  %v0.n = add <4 x i32> %v0, %x0
  %q1 = getelementptr <4 x i32>, ptr %p, i32 1
  %x1 = load <4 x i32>, ptr %q1, align 4
  %v1.n = add <4 x i32> %v1, %x1
  %q2 = getelementptr <4 x i32>, ptr %p, i32 2
  %x2 = load <4 x i32>, ptr %q2, align 4
  %v2.n = add <4 x i32> %v2, %x2
  %q3 = getelementptr <4 x i32>, ptr %p, i32 3
  %x3 = load <4 x i32>, ptr %q3, align 4
  %v3.n = add <4 x i32> %v3, %x3
  %q4 = getelementptr <4 x i32>, ptr %p, i32 4
  %x4 = load <4 x i32>, ptr %q4, align 4
  %v4.n = add <4 x i32> %v4, %x4
  %q5 = getelementptr <4 x i32>, ptr %p, i32 5
  %x5 = load <4 x i32>, ptr %q5, align 4
  %v5.n = add <4 x i32> %v5, %x5
  %q6 = getelementptr <4 x i32>, ptr %p, i32 6
  %x6 = load <4 x i32>, ptr %q6, align 4
  %v6.n = add <4 x i32> %v6, %x6
  %q7 = getelementptr <4 x i32>, ptr %p, i32 7
  %x7 = load <4 x i32>, ptr %q7, align 4
  %v7.n = add <4 x i32> %v7, %x7
  %i.next = add i32 %i, 1
  %c = icmp ult i32 %i.next, %n
  br i1 %c, label %loop, label %exit
exit:
  %o0 = getelementptr <4 x i32>, ptr %out, i32 0
  store <4 x i32> %v0.n, ptr %o0, align 4
  %o1 = getelementptr <4 x i32>, ptr %out, i32 1
  store <4 x i32> %v1.n, ptr %o1, align 4
  %o2 = getelementptr <4 x i32>, ptr %out, i32 2
  store <4 x i32> %v2.n, ptr %o2, align 4
  %o3 = getelementptr <4 x i32>, ptr %out, i32 3
  store <4 x i32> %v3.n, ptr %o3, align 4
  %o4 = getelementptr <4 x i32>, ptr %out, i32 4
  store <4 x i32> %v4.n, ptr %o4, align 4
  %o5 = getelementptr <4 x i32>, ptr %out, i32 5
  store <4 x i32> %v5.n, ptr %o5, align 4
  %o6 = getelementptr <4 x i32>, ptr %out, i32 6
  store <4 x i32> %v6.n, ptr %o6, align 4
  %o7 = getelementptr <4 x i32>, ptr %out, i32 7
  store <4 x i32> %v7.n, ptr %o7, align 4
  ret void
}
define void @group_move(ptr %a, ptr %s, ptr %out, i32 %n) {
entry:
  br label %loop
loop:
  %i = phi i32 [0, %entry], [%i.next, %loop]
  %v0 = phi <4 x i32> [zeroinitializer, %entry], [%v0.n, %loop]
  %v1 = phi <4 x i32> [zeroinitializer, %entry], [%v1.n, %loop]
  %v2 = phi <4 x i32> [zeroinitializer, %entry], [%v2.n, %loop]
  %p = getelementptr <4 x i32>, ptr %a, i32 %i
  %q0 = getelementptr <4 x i32>, ptr %p, i32 0
  %x0 = load <4 x i32>, ptr %q0, align 4
  %v0.n = add <4 x i32> %v0, %x0
  %q1 = getelementptr <4 x i32>, ptr %p, i32 1
  %x1 = load <4 x i32>, ptr %q1, align 4
  %v1.n = add <4 x i32> %v1, %x1
  %q2 = getelementptr <4 x i32>, ptr %p, i32 2
  %x2 = load <4 x i32>, ptr %q2, align 4
  %v2.n = add <4 x i32> %v2, %x2
  %i.next = add i32 %i, 1
  %c = icmp ult i32 %i.next, %n
  br i1 %c, label %loop, label %exit
exit:
  %o0 = getelementptr <4 x i32>, ptr %out, i32 0
  store <4 x i32> %v0.n, ptr %o0, align 4
  %o1 = getelementptr <4 x i32>, ptr %out, i32 1
  store <4 x i32> %v1.n, ptr %o1, align 4
  %o2 = getelementptr <4 x i32>, ptr %out, i32 2
  store <4 x i32> %v2.n, ptr %o2, align 4
  ret void
}

define void @exchange_scalars(ptr %a, ptr %s, ptr %out, i32 %n) {
entry:
  br label %loop
loop:
  %i = phi i32 [0, %entry], [%i.next, %loop]
  %v0 = phi <4 x i32> [zeroinitializer, %entry], [%v0.n, %loop]
  %v1 = phi <4 x i32> [zeroinitializer, %entry], [%v1.n, %loop]
  %v2 = phi <4 x i32> [zeroinitializer, %entry], [%v2.n, %loop]
  %v3 = phi <4 x i32> [zeroinitializer, %entry], [%v3.n, %loop]
  %v4 = phi <4 x i32> [zeroinitializer, %entry], [%v4.n, %loop]
  %v5 = phi <4 x i32> [zeroinitializer, %entry], [%v5.n, %loop]
  %p = getelementptr <4 x i32>, ptr %a, i32 %i
  %q0 = getelementptr <4 x i32>, ptr %p, i32 0
  %x0 = load <4 x i32>, ptr %q0, align 4
  %v0.n = add <4 x i32> %v0, %x0
  %q1 = getelementptr <4 x i32>, ptr %p, i32 1
  %x1 = load <4 x i32>, ptr %q1, align 4
  %v1.n = add <4 x i32> %v1, %x1
  %q2 = getelementptr <4 x i32>, ptr %p, i32 2
  %x2 = load <4 x i32>, ptr %q2, align 4
  %v2.n = add <4 x i32> %v2, %x2
  %q3 = getelementptr <4 x i32>, ptr %p, i32 3
  %x3 = load <4 x i32>, ptr %q3, align 4
  %v3.n = add <4 x i32> %v3, %x3
  %q4 = getelementptr <4 x i32>, ptr %p, i32 4
  %x4 = load <4 x i32>, ptr %q4, align 4
  %v4.n = add <4 x i32> %v4, %x4
  %q5 = getelementptr <4 x i32>, ptr %p, i32 5
  %x5 = load <4 x i32>, ptr %q5, align 4
  %v5.n = add <4 x i32> %v5, %x5
  %i.next = add i32 %i, 1
  %c = icmp ult i32 %i.next, %n
  br i1 %c, label %loop, label %exit
exit:
  %o0 = getelementptr <4 x i32>, ptr %out, i32 0
  store <4 x i32> %v0.n, ptr %o0, align 4
  %o1 = getelementptr <4 x i32>, ptr %out, i32 1
  store <4 x i32> %v1.n, ptr %o1, align 4
  %o2 = getelementptr <4 x i32>, ptr %out, i32 2
  store <4 x i32> %v2.n, ptr %o2, align 4
  %o3 = getelementptr <4 x i32>, ptr %out, i32 3
  store <4 x i32> %v3.n, ptr %o3, align 4
  %o4 = getelementptr <4 x i32>, ptr %out, i32 4
  store <4 x i32> %v4.n, ptr %o4, align 4
  %o5 = getelementptr <4 x i32>, ptr %out, i32 5
  store <4 x i32> %v5.n, ptr %o5, align 4
  ret void
}

