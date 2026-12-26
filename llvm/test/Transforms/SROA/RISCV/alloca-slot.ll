; RUN: opt -mtriple=riscv32 -mattr=+xvortex -riscv-vortex-max-regs=256 \
; RUN:   -passes=sroa -S < %s | FileCheck %s
; RUN: opt -mtriple=riscv32 -mattr=+xvortex -riscv-vortex-max-regs=64 \
; RUN:   -passes=sroa -S < %s | FileCheck %s --check-prefix=OFF
; With at least two Vortex register windows above window zero, SROA annotates each value it stores into a promoted slice of an
; aggregate alloca with !alloca.slot {aggregate number, slice byte offset}. A
; value stored into two slices keeps the first slice SROA rewrites (here %b's,
; which SROA splits before %a's); a scalar alloca is not annotated. Off with 64
; registers.

define i32 @array(i32 %x, i32 %y) {
; CHECK-LABEL: @array(
; CHECK:         [[S:%.*]] = add i32 %x, %y, !alloca.slot [[SB1:![0-9]+]]
; CHECK:         [[M:%.*]] = mul i32 %x, %y, !alloca.slot [[SA1:![0-9]+]]
; CHECK:         [[T:%.*]] = xor i32 %x, %y, !alloca.slot [[SB0:![0-9]+]]
; CHECK:         [[U:%.*]] = sub i32 %x, %y{{$}}
; OFF-NOT: alloca.slot
  %a = alloca [4 x i32]
  %b = alloca [2 x i32]
  %c = alloca i32
  %a1 = getelementptr [4 x i32], ptr %a, i32 0, i32 1
  %b1 = getelementptr [2 x i32], ptr %b, i32 0, i32 1
  %s = add i32 %x, %y
  store i32 %s, ptr %a
  %m = mul i32 %x, %y
  store i32 %m, ptr %a1
  ; %s is also stored into %b: it keeps the slice of %b.
  store i32 %s, ptr %b1
  %t = xor i32 %x, %y
  store i32 %t, ptr %b
  %u = sub i32 %x, %y
  store i32 %u, ptr %c
  %l0 = load i32, ptr %a
  %l1 = load i32, ptr %a1
  %l2 = load i32, ptr %b
  %l3 = load i32, ptr %b1
  %l4 = load i32, ptr %c
  %r0 = add i32 %l0, %l1
  %r1 = add i32 %l2, %l3
  %r2 = add i32 %r0, %r1
  %r = add i32 %r2, %l4
  ret i32 %r
}
; CHECK-DAG: [[SB1]] = !{i32 [[GB:[0-9]+]], i32 4}
; CHECK-DAG: [[SB0]] = !{i32 [[GB]], i32 0}
; CHECK-DAG: [[SA1]] = !{i32 [[GA:[0-9]+]], i32 4}
