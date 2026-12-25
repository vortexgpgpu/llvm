; RUN: llc -mtriple=riscv32 -mattr=+xvortex -riscv-vortex-max-regs=64 \
; RUN:   -stop-after=riscv-vortex-launch-counts < %s | FileCheck %s
; RUN: llc -mtriple=riscv32 -mattr=+xvortex -riscv-vortex-max-regs=64 \
; RUN:   -riscv-vortex-launch-calls=0 -stop-after=finalize-isel < %s \
; RUN:   | FileCheck %s --check-prefix=OFF
; RUN: llc -mtriple=riscv32 -mattr=+xvortex -stop-after=finalize-isel \
; RUN:   < %s | FileCheck %s --check-prefix=OFF
; RUN: llc -mtriple=riscv32 -mattr=+xvortex -riscv-vortex-max-regs=64 -O0 \
; RUN:   -stop-after=finalize-isel < %s | FileCheck %s --check-prefix=OFF

; -riscv-vortex-launch-calls gives each function its estimated runs per
; launch as a synthetic entry count. Kernel entries and functions whose address
; escapes (a vx_spawn_threads body, a kernel in a table) run 32 times; callees
; run as often as their call sites, weighted by the call block's frequency.
; Counts are stored in 1/1024 runs: 32 runs is 32768.
; The pass runs by default on register-window targets (more than 32
; registers). With -riscv-vortex-launch-calls=0, without windows, and at -O0
; it does not run: the IR after selection, past the pass's place in the
; pipeline, has no count.

declare void @spawn(ptr, ptr)

; A kernel entry: a launch root.
; CHECK: define void @kern(ptr %p, i1 %c) {{.*}}!prof ![[K:[0-9]+]]
define void @kern(ptr %p, i1 %c) "vortex-kernel" {
entry:
  call void @helper(ptr %p)
  call void @helper(ptr %p)
  call void @helper(ptr %p)
  call void @rec(i32 3)
  call void @ping(i32 3)
  br i1 %c, label %cold, label %exit, !prof !0
cold:
  call void @rarely(ptr %p)
  br label %exit
exit:
  ret void
}

; A callback: its address goes to @spawn, which calls it per thread.
; CHECK: define void @body(ptr %p) {{.*}}!prof ![[K]]
define void @body(ptr %p) {
entry:
  br label %loop
loop:
  %i = phi i32 [ 0, %entry ], [ %i.next, %loop ]
  call void @inloop(ptr %p)
  %i.next = add i32 %i, 1
  %done = icmp eq i32 %i.next, 4
  br i1 %done, label %exit, label %loop, !prof !1
exit:
  ret void
}

; Called three times from @kern: 3 x 32 = 96 runs.
; CHECK: define void @helper(ptr %p) {{.*}}!prof ![[H:[0-9]+]]
define void @helper(ptr %p) noinline {
  store i32 0, ptr %p
  ret void
}

; Called once per iteration of a 4-trip loop of @body: 4 x 32 = 128 runs.
; CHECK: define void @inloop(ptr %p) {{.*}}!prof ![[L:[0-9]+]]
define void @inloop(ptr %p) noinline {
  store i32 1, ptr %p
  ret void
}

; Called on a 1:127 branch of @kern: 32 / 128 = 0.25 runs, kept (not rounded
; to 0 runs, which would make a loop in @rarely look cold).
; CHECK: define void @rarely(ptr %p) {{.*}}!prof ![[R:[0-9]+]]
define void @rarely(ptr %p) noinline {
  store i32 2, ptr %p
  ret void
}

; Recursion is not followed: only the call from @kern counts.
; CHECK: define void @rec(i32 %n) {{.*}}!prof ![[K]]
define void @rec(i32 %n) noinline {
entry:
  %z = icmp eq i32 %n, 0
  br i1 %z, label %exit, label %again
again:
  %m = sub i32 %n, 1
  call void @rec(i32 %m)
  br label %exit
exit:
  ret void
}

; Mutual recursion: @kern calls @ping once (32 runs), @ping calls @pong on
; half of its runs (16); @pong's call back to @ping closes the cycle and is
; not followed.
; CHECK: define void @ping(i32 %n) {{.*}}!prof ![[K]]
define void @ping(i32 %n) noinline {
entry:
  %z = icmp eq i32 %n, 0
  br i1 %z, label %exit, label %again, !prof !2
again:
  %m = sub i32 %n, 1
  call void @pong(i32 %m)
  br label %exit
exit:
  ret void
}
; CHECK: define void @pong(i32 %n) {{.*}}!prof ![[P:[0-9]+]]
define void @pong(i32 %n) noinline {
  call void @ping(i32 %n)
  ret void
}

; Calls nested in loops of 4096 iterations: @deep5 runs 32 x 4096^4 = 2^53
; times, 2^63 in 1/1024 runs: the count is clamped to 2^62 (converting a
; larger double to the integer count would be undefined).
define void @deepkern(ptr %p) "vortex-kernel" {
  call void @deep1(ptr %p)
  ret void
}
define void @deep1(ptr %p) noinline {
entry:
  br label %loop
loop:
  %i = phi i32 [ 0, %entry ], [ %i.next, %loop ]
  call void @deep2(ptr %p)
  %i.next = add i32 %i, 1
  %done = icmp eq i32 %i.next, %i
  br i1 %done, label %exit, label %loop, !prof !3
exit:
  ret void
}
define void @deep2(ptr %p) noinline {
entry:
  br label %loop
loop:
  %i = phi i32 [ 0, %entry ], [ %i.next, %loop ]
  call void @deep3(ptr %p)
  %i.next = add i32 %i, 1
  %done = icmp eq i32 %i.next, %i
  br i1 %done, label %exit, label %loop, !prof !3
exit:
  ret void
}
define void @deep3(ptr %p) noinline {
entry:
  br label %loop
loop:
  %i = phi i32 [ 0, %entry ], [ %i.next, %loop ]
  call void @deep4(ptr %p)
  %i.next = add i32 %i, 1
  %done = icmp eq i32 %i.next, %i
  br i1 %done, label %exit, label %loop, !prof !3
exit:
  ret void
}
define void @deep4(ptr %p) noinline {
entry:
  br label %loop
loop:
  %i = phi i32 [ 0, %entry ], [ %i.next, %loop ]
  call void @deep5(ptr %p)
  %i.next = add i32 %i, 1
  %done = icmp eq i32 %i.next, %i
  br i1 %done, label %exit, label %loop, !prof !3
exit:
  ret void
}
; CHECK: define void @deep5(ptr %p) {{.*}}!prof ![[MAX:[0-9]+]]
define void @deep5(ptr %p) noinline {
  store i32 8, ptr %p
  ret void
}

; No root reaches @main (the startup code calls it): it keeps no count.
; CHECK: define i32 @main(i32 %id) {{(#[0-9]+ )?\{$}}
define i32 @main(i32 %id) {
  call void @spawn(ptr @body, ptr null)
  call void @spawn(ptr @both, ptr null)
  call void @spawn(ptr @launch_args, ptr null)
  %slot = getelementptr [2 x ptr], ptr @table, i32 0, i32 %id
  %kernel = load ptr, ptr %slot
  call void %kernel(ptr null)
  ret i32 0
}

; Kernels dispatched through a table of function pointers (dogfood's
; sc_tests): their addresses escape, so they are launch roots.
@table = internal constant [2 x ptr] [ptr @tab0, ptr @tab1]
; CHECK: define internal void @tab0(ptr %p) {{.*}}!prof ![[K]]
define internal void @tab0(ptr %p) {
  store i32 3, ptr %p
  ret void
}
; CHECK: define internal void @tab1(ptr %p) {{.*}}!prof ![[K]]
define internal void @tab1(ptr %p) {
  store i32 4, ptr %p
  ret void
}

; A callback stored in the argument struct a launch passes: a root.
@launch_args = internal global { ptr, ptr } { ptr @viastruct, ptr null }
; CHECK: define internal void @viastruct(ptr %p) {{.*}}!prof ![[K]]
define internal void @viastruct(ptr %p) {
  store i32 5, ptr %p
  ret void
}

; A root that a root also calls directly: 32 + 32.
; CHECK: define void @both(ptr %p) {{.*}}!prof ![[B:[0-9]+]]
define void @both(ptr %p) noinline {
  store i32 6, ptr %p
  ret void
}
define void @callsboth(ptr %p) "vortex-kernel" {
  call void @both(ptr %p)
  ret void
}

; A constructor: llvm.global_ctors is one of the module's own lists, not an
; escape (the startup code runs it once), and no root calls it.
@llvm.global_ctors = appending global [1 x { i32, ptr, ptr }] [{ i32, ptr, ptr } { i32 65535, ptr @ctor, ptr null }]
; CHECK: define internal void @ctor() {{(#[0-9]+ )?\{$}}
define internal void @ctor() {
  store i32 7, ptr null
  ret void
}

; CHECK-DAG: ![[K]] = !{!"synthetic_function_entry_count", i64 32768}
; CHECK-DAG: ![[P]] = !{!"synthetic_function_entry_count", i64 16384}
; CHECK-DAG: ![[B]] = !{!"synthetic_function_entry_count", i64 65536}
; CHECK-DAG: ![[H]] = !{!"synthetic_function_entry_count", i64 98304}
; CHECK-DAG: ![[L]] = !{!"synthetic_function_entry_count", i64 131072}
; CHECK-DAG: ![[R]] = !{!"synthetic_function_entry_count", i64 256}
; CHECK-DAG: ![[MAX]] = !{!"synthetic_function_entry_count", i64 4611686018427387904}

; Off (no option, or -O0): no entry counts.
; OFF-NOT: synthetic_function_entry_count

!0 = !{!"branch_weights", i32 1, i32 127}
!1 = !{!"branch_weights", i32 1, i32 3}
!2 = !{!"branch_weights", i32 1, i32 1}
!3 = !{!"branch_weights", i32 1, i32 4095}
