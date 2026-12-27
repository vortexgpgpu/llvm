; RUN: llc -mtriple=riscv32 -mattr=+m,+xvortex -mcpu=vortex-rv32 \
; RUN:   -verify-machineinstrs < %s | FileCheck %s --check-prefix=REVERT
; RUN: llc -mtriple=riscv32 -mattr=+m,+xvortex -mcpu=vortex-rv32 \
; RUN:   -verify-machineinstrs -riscv-vortex-sched-revert=false < %s \
; RUN:   | FileCheck %s --check-prefix=KEEP
; With debug information the same order is kept.
; RUN: opt -passes=debugify -S < %s -o %t.dbg.ll
; RUN: llc -mtriple=riscv32 -mattr=+m,+xvortex -mcpu=vortex-rv32 \
; RUN:   -verify-machineinstrs < %t.dbg.ll | FileCheck %s --check-prefix=REVERT

; With the Vortex model the scheduler starts the loads of this unrolled dot
; product far ahead of their 24-cycle use, which needs more registers than
; x0..x31 hold: the allocator would save callee-saved registers and spill.
; The pressure check sees the schedule exceed the allocatable limit where the
; original order does not, and keeps the original order.

; REVERT-LABEL: dot:
; REVERT-NOT:   (sp)
; REVERT:       ret

; KEEP-LABEL: dot:
; KEEP:         sw s0, {{[0-9]+}}(sp)

define i32 @dot(ptr %a, ptr %b) {
  %pa0 = getelementptr i32, ptr %a, i32 0
  %pb0 = getelementptr i32, ptr %b, i32 0
  %x0 = load i32, ptr %pa0
  %y0 = load i32, ptr %pb0
  %m0 = mul i32 %x0, %y0
  %s0 = add i32 0, %m0
  %pa1 = getelementptr i32, ptr %a, i32 1
  %pb1 = getelementptr i32, ptr %b, i32 1
  %x1 = load i32, ptr %pa1
  %y1 = load i32, ptr %pb1
  %m1 = mul i32 %x1, %y1
  %s1 = add i32 %s0, %m1
  %pa2 = getelementptr i32, ptr %a, i32 2
  %pb2 = getelementptr i32, ptr %b, i32 2
  %x2 = load i32, ptr %pa2
  %y2 = load i32, ptr %pb2
  %m2 = mul i32 %x2, %y2
  %s2 = add i32 %s1, %m2
  %pa3 = getelementptr i32, ptr %a, i32 3
  %pb3 = getelementptr i32, ptr %b, i32 3
  %x3 = load i32, ptr %pa3
  %y3 = load i32, ptr %pb3
  %m3 = mul i32 %x3, %y3
  %s3 = add i32 %s2, %m3
  %pa4 = getelementptr i32, ptr %a, i32 4
  %pb4 = getelementptr i32, ptr %b, i32 4
  %x4 = load i32, ptr %pa4
  %y4 = load i32, ptr %pb4
  %m4 = mul i32 %x4, %y4
  %s4 = add i32 %s3, %m4
  %pa5 = getelementptr i32, ptr %a, i32 5
  %pb5 = getelementptr i32, ptr %b, i32 5
  %x5 = load i32, ptr %pa5
  %y5 = load i32, ptr %pb5
  %m5 = mul i32 %x5, %y5
  %s5 = add i32 %s4, %m5
  %pa6 = getelementptr i32, ptr %a, i32 6
  %pb6 = getelementptr i32, ptr %b, i32 6
  %x6 = load i32, ptr %pa6
  %y6 = load i32, ptr %pb6
  %m6 = mul i32 %x6, %y6
  %s6 = add i32 %s5, %m6
  %pa7 = getelementptr i32, ptr %a, i32 7
  %pb7 = getelementptr i32, ptr %b, i32 7
  %x7 = load i32, ptr %pa7
  %y7 = load i32, ptr %pb7
  %m7 = mul i32 %x7, %y7
  %s7 = add i32 %s6, %m7
  %pa8 = getelementptr i32, ptr %a, i32 8
  %pb8 = getelementptr i32, ptr %b, i32 8
  %x8 = load i32, ptr %pa8
  %y8 = load i32, ptr %pb8
  %m8 = mul i32 %x8, %y8
  %s8 = add i32 %s7, %m8
  %pa9 = getelementptr i32, ptr %a, i32 9
  %pb9 = getelementptr i32, ptr %b, i32 9
  %x9 = load i32, ptr %pa9
  %y9 = load i32, ptr %pb9
  %m9 = mul i32 %x9, %y9
  %s9 = add i32 %s8, %m9
  %pa10 = getelementptr i32, ptr %a, i32 10
  %pb10 = getelementptr i32, ptr %b, i32 10
  %x10 = load i32, ptr %pa10
  %y10 = load i32, ptr %pb10
  %m10 = mul i32 %x10, %y10
  %s10 = add i32 %s9, %m10
  %pa11 = getelementptr i32, ptr %a, i32 11
  %pb11 = getelementptr i32, ptr %b, i32 11
  %x11 = load i32, ptr %pa11
  %y11 = load i32, ptr %pb11
  %m11 = mul i32 %x11, %y11
  %s11 = add i32 %s10, %m11
  %pa12 = getelementptr i32, ptr %a, i32 12
  %pb12 = getelementptr i32, ptr %b, i32 12
  %x12 = load i32, ptr %pa12
  %y12 = load i32, ptr %pb12
  %m12 = mul i32 %x12, %y12
  %s12 = add i32 %s11, %m12
  %pa13 = getelementptr i32, ptr %a, i32 13
  %pb13 = getelementptr i32, ptr %b, i32 13
  %x13 = load i32, ptr %pa13
  %y13 = load i32, ptr %pb13
  %m13 = mul i32 %x13, %y13
  %s13 = add i32 %s12, %m13
  %pa14 = getelementptr i32, ptr %a, i32 14
  %pb14 = getelementptr i32, ptr %b, i32 14
  %x14 = load i32, ptr %pa14
  %y14 = load i32, ptr %pb14
  %m14 = mul i32 %x14, %y14
  %s14 = add i32 %s13, %m14
  %pa15 = getelementptr i32, ptr %a, i32 15
  %pb15 = getelementptr i32, ptr %b, i32 15
  %x15 = load i32, ptr %pa15
  %y15 = load i32, ptr %pb15
  %m15 = mul i32 %x15, %y15
  %s15 = add i32 %s14, %m15
  ret i32 %s15
}
