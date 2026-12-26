; RUN: not opt -S -passes=verify < %s 2>&1 | FileCheck %s

define void @f(i32 %x) {
  %ok = add i32 %x, 1, !alloca.slot !0
  ; CHECK: !alloca.slot must have two integer operands
  ; CHECK-NEXT: %one = add i32 %x, 2
  %one = add i32 %x, 2, !alloca.slot !1
  ; CHECK: !alloca.slot must have two integer operands
  ; CHECK-NEXT: %str = add i32 %x, 3
  %str = add i32 %x, 3, !alloca.slot !2
  ret void
}

!0 = !{i32 0, i32 4}
!1 = !{i32 0}
!2 = !{!"a", i32 4}
