; RUN: opt < %s -passes=unify-loop-exits -S | FileCheck %s

; The pass handles only functions whose terminators are branches, returns and
; unreachable (the legacy pass asserts it). A function with an invoke is left
; alone, even when its loops are simple: the two exits of %loop stay.

declare void @g()
declare i32 @__gxx_personality_v0(...)

define i32 @two_exits(i1 %c1, i1 %c2) personality ptr @__gxx_personality_v0 {
; CHECK-LABEL: @two_exits(
; CHECK-NOT:     loop.exit
; CHECK:       A:
; CHECK-NEXT:    br i1 %c1, label %B, label %X
; CHECK:       B:
; CHECK-NEXT:    br i1 %c2, label %A, label %Y
; CHECK-NOT:     loop.exit
entry:
  invoke void @g() to label %A unwind label %lpad

A:
  br i1 %c1, label %B, label %X

B:
  br i1 %c2, label %A, label %Y

X:
  ret i32 1

Y:
  ret i32 2

lpad:
  %lp = landingpad { ptr, i32 } cleanup
  resume { ptr, i32 } %lp
}
