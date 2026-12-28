; REQUIRES: asserts
; RUN: llc -mtriple=riscv32 -mattr=+m,+xvortex -mcpu=vortex-rv32 \
; RUN:   -verify-machineinstrs -debug-only=riscv-vortex-window-sched \
; RUN:   -o /dev/null < %s 2>&1 | FileCheck %s --check-prefix=REVERT
; RUN: llc -mtriple=riscv32 -mattr=+m,+xvortex -mcpu=vortex-rv32 \
; RUN:   -verify-machineinstrs -debug-only=riscv-vortex-window-sched \
; RUN:   -riscv-vortex-sched-revert=false -o /dev/null < %s 2>&1 \
; RUN:   | FileCheck %s --check-prefix=KEEP --allow-empty
; RUN: llc -mtriple=riscv32 -mattr=+m,+xvortex -mcpu=vortex-rv32 < %s \
; RUN:   | FileCheck %s --check-prefix=REVERT-ASM
; RUN: llc -mtriple=riscv32 -mattr=+m,+xvortex -mcpu=vortex-rv32 \
; RUN:   -riscv-vortex-sched-revert=false < %s \
; RUN:   | FileCheck %s --check-prefix=KEEP-ASM
; With debug information the same order is kept.
; RUN: opt -passes=debugify -S < %s -o %t.dbg.ll
; RUN: llc -mtriple=riscv32 -mattr=+m,+xvortex -mcpu=vortex-rv32 < %t.dbg.ll \
; RUN:   | FileCheck %s --check-prefix=REVERT-ASM

; 28 independent chains (a load, two multiplies) summed into one value. The
; original order already needs more registers than x0..x31 hold; the Vortex
; model's schedule starts the loads and multiplies of several chains ahead of
; their latency and needs more still. The pressure check sees the schedule
; raise the excess over the allocatable limit and keeps the original order.

; REVERT: Vortex schedule of %bb.0 ({{[0-9]+}} instrs): over the limit, original order kept
; KEEP-NOT: original order kept

; The code differs too: the scheduled order spills more (a 64-byte frame for
; the callee-saved registers and spills in the original order, 80 bytes in
; the scheduled one).

; REVERT-ASM-LABEL: chains:
; REVERT-ASM:       addi sp, sp, -64
; KEEP-ASM-LABEL:   chains:
; KEEP-ASM:         addi sp, sp, -80

define i32 @chains(ptr %a, i32 %k) {
  %p0 = getelementptr i32, ptr %a, i32 0
  %v0.0 = load i32, ptr %p0
  %v0.1 = mul i32 %v0.0, %k
  %v0.2 = mul i32 %v0.1, %k
  %p1 = getelementptr i32, ptr %a, i32 1
  %v1.0 = load i32, ptr %p1
  %v1.1 = mul i32 %v1.0, %k
  %v1.2 = mul i32 %v1.1, %k
  %p2 = getelementptr i32, ptr %a, i32 2
  %v2.0 = load i32, ptr %p2
  %v2.1 = mul i32 %v2.0, %k
  %v2.2 = mul i32 %v2.1, %k
  %p3 = getelementptr i32, ptr %a, i32 3
  %v3.0 = load i32, ptr %p3
  %v3.1 = mul i32 %v3.0, %k
  %v3.2 = mul i32 %v3.1, %k
  %p4 = getelementptr i32, ptr %a, i32 4
  %v4.0 = load i32, ptr %p4
  %v4.1 = mul i32 %v4.0, %k
  %v4.2 = mul i32 %v4.1, %k
  %p5 = getelementptr i32, ptr %a, i32 5
  %v5.0 = load i32, ptr %p5
  %v5.1 = mul i32 %v5.0, %k
  %v5.2 = mul i32 %v5.1, %k
  %p6 = getelementptr i32, ptr %a, i32 6
  %v6.0 = load i32, ptr %p6
  %v6.1 = mul i32 %v6.0, %k
  %v6.2 = mul i32 %v6.1, %k
  %p7 = getelementptr i32, ptr %a, i32 7
  %v7.0 = load i32, ptr %p7
  %v7.1 = mul i32 %v7.0, %k
  %v7.2 = mul i32 %v7.1, %k
  %p8 = getelementptr i32, ptr %a, i32 8
  %v8.0 = load i32, ptr %p8
  %v8.1 = mul i32 %v8.0, %k
  %v8.2 = mul i32 %v8.1, %k
  %p9 = getelementptr i32, ptr %a, i32 9
  %v9.0 = load i32, ptr %p9
  %v9.1 = mul i32 %v9.0, %k
  %v9.2 = mul i32 %v9.1, %k
  %p10 = getelementptr i32, ptr %a, i32 10
  %v10.0 = load i32, ptr %p10
  %v10.1 = mul i32 %v10.0, %k
  %v10.2 = mul i32 %v10.1, %k
  %p11 = getelementptr i32, ptr %a, i32 11
  %v11.0 = load i32, ptr %p11
  %v11.1 = mul i32 %v11.0, %k
  %v11.2 = mul i32 %v11.1, %k
  %p12 = getelementptr i32, ptr %a, i32 12
  %v12.0 = load i32, ptr %p12
  %v12.1 = mul i32 %v12.0, %k
  %v12.2 = mul i32 %v12.1, %k
  %p13 = getelementptr i32, ptr %a, i32 13
  %v13.0 = load i32, ptr %p13
  %v13.1 = mul i32 %v13.0, %k
  %v13.2 = mul i32 %v13.1, %k
  %p14 = getelementptr i32, ptr %a, i32 14
  %v14.0 = load i32, ptr %p14
  %v14.1 = mul i32 %v14.0, %k
  %v14.2 = mul i32 %v14.1, %k
  %p15 = getelementptr i32, ptr %a, i32 15
  %v15.0 = load i32, ptr %p15
  %v15.1 = mul i32 %v15.0, %k
  %v15.2 = mul i32 %v15.1, %k
  %p16 = getelementptr i32, ptr %a, i32 16
  %v16.0 = load i32, ptr %p16
  %v16.1 = mul i32 %v16.0, %k
  %v16.2 = mul i32 %v16.1, %k
  %p17 = getelementptr i32, ptr %a, i32 17
  %v17.0 = load i32, ptr %p17
  %v17.1 = mul i32 %v17.0, %k
  %v17.2 = mul i32 %v17.1, %k
  %p18 = getelementptr i32, ptr %a, i32 18
  %v18.0 = load i32, ptr %p18
  %v18.1 = mul i32 %v18.0, %k
  %v18.2 = mul i32 %v18.1, %k
  %p19 = getelementptr i32, ptr %a, i32 19
  %v19.0 = load i32, ptr %p19
  %v19.1 = mul i32 %v19.0, %k
  %v19.2 = mul i32 %v19.1, %k
  %p20 = getelementptr i32, ptr %a, i32 20
  %v20.0 = load i32, ptr %p20
  %v20.1 = mul i32 %v20.0, %k
  %v20.2 = mul i32 %v20.1, %k
  %p21 = getelementptr i32, ptr %a, i32 21
  %v21.0 = load i32, ptr %p21
  %v21.1 = mul i32 %v21.0, %k
  %v21.2 = mul i32 %v21.1, %k
  %p22 = getelementptr i32, ptr %a, i32 22
  %v22.0 = load i32, ptr %p22
  %v22.1 = mul i32 %v22.0, %k
  %v22.2 = mul i32 %v22.1, %k
  %p23 = getelementptr i32, ptr %a, i32 23
  %v23.0 = load i32, ptr %p23
  %v23.1 = mul i32 %v23.0, %k
  %v23.2 = mul i32 %v23.1, %k
  %p24 = getelementptr i32, ptr %a, i32 24
  %v24.0 = load i32, ptr %p24
  %v24.1 = mul i32 %v24.0, %k
  %v24.2 = mul i32 %v24.1, %k
  %p25 = getelementptr i32, ptr %a, i32 25
  %v25.0 = load i32, ptr %p25
  %v25.1 = mul i32 %v25.0, %k
  %v25.2 = mul i32 %v25.1, %k
  %p26 = getelementptr i32, ptr %a, i32 26
  %v26.0 = load i32, ptr %p26
  %v26.1 = mul i32 %v26.0, %k
  %v26.2 = mul i32 %v26.1, %k
  %p27 = getelementptr i32, ptr %a, i32 27
  %v27.0 = load i32, ptr %p27
  %v27.1 = mul i32 %v27.0, %k
  %v27.2 = mul i32 %v27.1, %k
  %s1 = add i32 %v0.2, %v1.2
  %s2 = add i32 %s1, %v2.2
  %s3 = add i32 %s2, %v3.2
  %s4 = add i32 %s3, %v4.2
  %s5 = add i32 %s4, %v5.2
  %s6 = add i32 %s5, %v6.2
  %s7 = add i32 %s6, %v7.2
  %s8 = add i32 %s7, %v8.2
  %s9 = add i32 %s8, %v9.2
  %s10 = add i32 %s9, %v10.2
  %s11 = add i32 %s10, %v11.2
  %s12 = add i32 %s11, %v12.2
  %s13 = add i32 %s12, %v13.2
  %s14 = add i32 %s13, %v14.2
  %s15 = add i32 %s14, %v15.2
  %s16 = add i32 %s15, %v16.2
  %s17 = add i32 %s16, %v17.2
  %s18 = add i32 %s17, %v18.2
  %s19 = add i32 %s18, %v19.2
  %s20 = add i32 %s19, %v20.2
  %s21 = add i32 %s20, %v21.2
  %s22 = add i32 %s21, %v22.2
  %s23 = add i32 %s22, %v23.2
  %s24 = add i32 %s23, %v24.2
  %s25 = add i32 %s24, %v25.2
  %s26 = add i32 %s25, %v26.2
  %s27 = add i32 %s26, %v27.2
  ret i32 %s27
}
