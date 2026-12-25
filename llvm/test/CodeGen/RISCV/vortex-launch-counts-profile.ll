; RUN: llc -mtriple=riscv32 -mattr=+xvortex -riscv-vortex-max-regs=64 \
; RUN:   -riscv-vortex-launch-calls=32 -stop-after=riscv-vortex-launch-counts < %s | FileCheck %s

; A module with profile data keeps it: -riscv-vortex-launch-calls adds no
; synthetic count, neither to the profiled kernel nor to its callee without a
; profile count. A profile counts runs of the profiled program, not runs per
; launch, so the two estimates must not meet in one module.

; CHECK: define void @kern(ptr %p) {{.*}}!prof ![[P:[0-9]+]]
define void @kern(ptr %p) "vortex-kernel" !prof !0 {
  call void @helper(ptr %p)
  ret void
}

; CHECK: define void @helper(ptr %p) {{(#[0-9]+ )?\{$}}
define void @helper(ptr %p) noinline {
  store i32 0, ptr %p
  ret void
}

; CHECK: ![[P]] = !{!"function_entry_count", i64 7}
; CHECK-NOT: synthetic_function_entry_count

!0 = !{!"function_entry_count", i64 7}
