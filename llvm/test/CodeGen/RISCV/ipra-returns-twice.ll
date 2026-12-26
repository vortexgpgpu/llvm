; RUN: llc -mtriple=riscv32 -mattr=+m -enable-ipra < %s | FileCheck %s
; RUN: llc -mtriple=riscv64 -mattr=+m -enable-ipra < %s | FileCheck %s

; With interprocedural register allocation a caller learns which registers a
; callee defined in the module clobbers. A function that returns twice (setjmp)
; returns a second time from a later longjmp, with only the callee-saved
; registers restored, so its own clobbers say nothing about that return: a
; value live across the call must stay in a callee-saved register (or the
; stack), as with the calling convention's mask. A plain callee with the same
; body leaves the caller free to keep the value in an argument register.

define internal i32 @rt(ptr %buf) returns_twice noinline norecurse nounwind {
  store i32 0, ptr %buf
  ret i32 0
}

define internal i32 @plain(ptr %buf) noinline norecurse nounwind {
  store i32 0, ptr %buf
  ret i32 0
}

; CHECK-LABEL: caller_rt:
; CHECK:         mul s0, a1, a1
; CHECK-NEXT:    call rt
; CHECK-NEXT:    add{{w?}} a0, s0, a0
define i32 @caller_rt(ptr %buf, i32 %x) nounwind {
  %v = mul i32 %x, %x
  %r = call i32 @rt(ptr %buf) returns_twice
  %s = add i32 %v, %r
  ret i32 %s
}

; CHECK-LABEL: caller_plain:
; CHECK:         mul{{w?}} a1, a1, a1
; CHECK-NEXT:    call plain
; CHECK-NEXT:    add{{w?}} a0, a1, a0
define i32 @caller_plain(ptr %buf, i32 %x) nounwind {
  %v = mul i32 %x, %x
  %r = call i32 @plain(ptr %buf)
  %s = add i32 %v, %r
  ret i32 %s
}
