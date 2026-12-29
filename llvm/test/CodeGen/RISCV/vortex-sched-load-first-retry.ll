; RUN: llc -mtriple=riscv32 -mattr=+m,+zfinx,+xvortex -mcpu=vortex-rv32 \
; RUN:   -riscv-vortex-max-regs=64 -verify-machineinstrs < %s \
; RUN:   | FileCheck %s
; RUN: llc -mtriple=riscv32 -mattr=+m,+zfinx,+xvortex -mcpu=vortex-rv32 \
; RUN:   -riscv-vortex-max-regs=64 -riscv-vortex-window-sched-gate=0 \
; RUN:   -verify-machineinstrs < %s | FileCheck %s --check-prefix=PAIR
; RUN: llc -mtriple=riscv32 -mattr=+m,+zfinx,+xvortex -mcpu=vortex-rv32 \
; RUN:   -riscv-vortex-max-regs=64 -riscv-vortex-window-sched-gate=0 \
; RUN:   -riscv-vortex-sched-load-first=0 -verify-machineinstrs < %s \
; RUN:   | FileCheck %s --check-prefix=PAIR-OFF
; RUN: %if asserts %{ llc -mtriple=riscv32 -mattr=+m,+zfinx,+xvortex \
; RUN:   -mcpu=vortex-rv32 -riscv-vortex-max-regs=64 \
; RUN:   -debug-only=riscv-vortex-window-sched,riscv-vortex-load-first \
; RUN:   -o /dev/null < %s 2>&1 | FileCheck %s --check-prefix=DEBUG %}
; RUN: %if asserts %{ llc -mtriple=riscv32 -mattr=+m,+zfinx,+xvortex \
; RUN:   -mcpu=vortex-rv32 -riscv-vortex-max-regs=64 \
; RUN:   -riscv-vortex-sched-load-first=0 \
; RUN:   -debug-only=riscv-vortex-window-sched,riscv-vortex-load-first \
; RUN:   -o /dev/null < %s 2>&1 | FileCheck %s --check-prefix=OFF %}

; In level order a ready load goes before a ready reader of another load,
; while the integer registers are under three quarters full. That widens the
; live set as critical-first does, so when a region's schedule is rejected
; and the region is scheduled again to keep the pressure down, the rule is
; off in that schedule, with critical-first.
;
; @exps: 28 exp-like chains (load, scale, round, Horner polynomial, scale by
; the rounded value, store at the end). Critical-first and the reader rule
; shape the first schedule (DEBUG); it is over the 64-register limit, and the
; region is scheduled again with neither: the reader rule decides nothing
; there, and that schedule is kept (with the rule off, OFF, the same two
; schedules are made). The kept schedule issues the loads of all 28 chains
; ahead of the first multiply-add and spills nothing; the original order
; would put the first chain's multiply-adds right after its one load.
;
; @pair: three chains, each a load from in[i] read by a multiply alone and a
; load from a computed address that the chain's second multiply reads. The
; region needs no windows, so level order is forced (gate off). With the rule
; the first computed-address load issues before the reader of in[2]; without
; it (PAIR-OFF) the three readers go first.

; DEBUG:      Vortex load first before a reader of a load
; DEBUG:      Vortex schedule of %bb.0 (258 instrs): over the limit, scheduled again without critical-first
; DEBUG-NOT:  before a reader of a load
; DEBUG:      Vortex schedule without critical-first of %bb.0 (258 instrs){{$}}

; OFF-NOT:    Vortex load first
; OFF:        Vortex schedule of %bb.0 (258 instrs): over the limit, scheduled again without critical-first
; OFF-NOT:    Vortex load first
; OFF:        Vortex schedule without critical-first of %bb.0 (258 instrs){{$}}

; CHECK-LABEL: exps:
; CHECK:       addi sp, sp, -32{{$}}
; CHECK:       sw s5, 8(sp)
; CHECK-NOT:   (sp)
; CHECK-NOT:   fmadd.s
; CHECK:       lw {{[a-z0-9]+}}, 108(a0)
; CHECK-NOT:   (sp)
; CHECK:       fmadd.s
; CHECK-NOT:   (sp)
; CHECK:       lw s0, 28(sp)

; PAIR-LABEL:  pair:
; PAIR:        lw [[X2:[a-z0-9]+]], 8(a0)
; PAIR-NOT:    fmul.s {{[a-z0-9]+}}, [[X2]],
; PAIR:        lw {{[a-z0-9]+}}, 0(a1)
; PAIR:        fmul.s {{[a-z0-9]+}}, [[X2]],

; PAIR-OFF-LABEL: pair:
; PAIR-OFF:       lw [[X2:[a-z0-9]+]], 8(a0)
; PAIR-OFF-NOT:   lw
; PAIR-OFF:       fmul.s {{[a-z0-9]+}}, [[X2]],
; PAIR-OFF:       lw {{[a-z0-9]+}}, 0(a1)

define void @exps(ptr %in, ptr %out, float %c0, float %c1, float %c2, float %c3) {
  %p0 = getelementptr float, ptr %in, i32 0
  %x0 = load float, ptr %p0
  %s0 = fmul float %x0, %c0
  %n0 = fptosi float %s0 to i32
  %nf0 = sitofp i32 %n0 to float
  %r0 = fsub float %s0, %nf0
  %h0a = call float @llvm.fmuladd.f32(float %c3, float %r0, float %c2)
  %h0b = call float @llvm.fmuladd.f32(float %h0a, float %r0, float %c1)
  %e0 = fmul float %h0b, %nf0
  %p1 = getelementptr float, ptr %in, i32 1
  %x1 = load float, ptr %p1
  %s1 = fmul float %x1, %c0
  %n1 = fptosi float %s1 to i32
  %nf1 = sitofp i32 %n1 to float
  %r1 = fsub float %s1, %nf1
  %h1a = call float @llvm.fmuladd.f32(float %c3, float %r1, float %c2)
  %h1b = call float @llvm.fmuladd.f32(float %h1a, float %r1, float %c1)
  %e1 = fmul float %h1b, %nf1
  %p2 = getelementptr float, ptr %in, i32 2
  %x2 = load float, ptr %p2
  %s2 = fmul float %x2, %c0
  %n2 = fptosi float %s2 to i32
  %nf2 = sitofp i32 %n2 to float
  %r2 = fsub float %s2, %nf2
  %h2a = call float @llvm.fmuladd.f32(float %c3, float %r2, float %c2)
  %h2b = call float @llvm.fmuladd.f32(float %h2a, float %r2, float %c1)
  %e2 = fmul float %h2b, %nf2
  %p3 = getelementptr float, ptr %in, i32 3
  %x3 = load float, ptr %p3
  %s3 = fmul float %x3, %c0
  %n3 = fptosi float %s3 to i32
  %nf3 = sitofp i32 %n3 to float
  %r3 = fsub float %s3, %nf3
  %h3a = call float @llvm.fmuladd.f32(float %c3, float %r3, float %c2)
  %h3b = call float @llvm.fmuladd.f32(float %h3a, float %r3, float %c1)
  %e3 = fmul float %h3b, %nf3
  %p4 = getelementptr float, ptr %in, i32 4
  %x4 = load float, ptr %p4
  %s4 = fmul float %x4, %c0
  %n4 = fptosi float %s4 to i32
  %nf4 = sitofp i32 %n4 to float
  %r4 = fsub float %s4, %nf4
  %h4a = call float @llvm.fmuladd.f32(float %c3, float %r4, float %c2)
  %h4b = call float @llvm.fmuladd.f32(float %h4a, float %r4, float %c1)
  %e4 = fmul float %h4b, %nf4
  %p5 = getelementptr float, ptr %in, i32 5
  %x5 = load float, ptr %p5
  %s5 = fmul float %x5, %c0
  %n5 = fptosi float %s5 to i32
  %nf5 = sitofp i32 %n5 to float
  %r5 = fsub float %s5, %nf5
  %h5a = call float @llvm.fmuladd.f32(float %c3, float %r5, float %c2)
  %h5b = call float @llvm.fmuladd.f32(float %h5a, float %r5, float %c1)
  %e5 = fmul float %h5b, %nf5
  %p6 = getelementptr float, ptr %in, i32 6
  %x6 = load float, ptr %p6
  %s6 = fmul float %x6, %c0
  %n6 = fptosi float %s6 to i32
  %nf6 = sitofp i32 %n6 to float
  %r6 = fsub float %s6, %nf6
  %h6a = call float @llvm.fmuladd.f32(float %c3, float %r6, float %c2)
  %h6b = call float @llvm.fmuladd.f32(float %h6a, float %r6, float %c1)
  %e6 = fmul float %h6b, %nf6
  %p7 = getelementptr float, ptr %in, i32 7
  %x7 = load float, ptr %p7
  %s7 = fmul float %x7, %c0
  %n7 = fptosi float %s7 to i32
  %nf7 = sitofp i32 %n7 to float
  %r7 = fsub float %s7, %nf7
  %h7a = call float @llvm.fmuladd.f32(float %c3, float %r7, float %c2)
  %h7b = call float @llvm.fmuladd.f32(float %h7a, float %r7, float %c1)
  %e7 = fmul float %h7b, %nf7
  %p8 = getelementptr float, ptr %in, i32 8
  %x8 = load float, ptr %p8
  %s8 = fmul float %x8, %c0
  %n8 = fptosi float %s8 to i32
  %nf8 = sitofp i32 %n8 to float
  %r8 = fsub float %s8, %nf8
  %h8a = call float @llvm.fmuladd.f32(float %c3, float %r8, float %c2)
  %h8b = call float @llvm.fmuladd.f32(float %h8a, float %r8, float %c1)
  %e8 = fmul float %h8b, %nf8
  %p9 = getelementptr float, ptr %in, i32 9
  %x9 = load float, ptr %p9
  %s9 = fmul float %x9, %c0
  %n9 = fptosi float %s9 to i32
  %nf9 = sitofp i32 %n9 to float
  %r9 = fsub float %s9, %nf9
  %h9a = call float @llvm.fmuladd.f32(float %c3, float %r9, float %c2)
  %h9b = call float @llvm.fmuladd.f32(float %h9a, float %r9, float %c1)
  %e9 = fmul float %h9b, %nf9
  %p10 = getelementptr float, ptr %in, i32 10
  %x10 = load float, ptr %p10
  %s10 = fmul float %x10, %c0
  %n10 = fptosi float %s10 to i32
  %nf10 = sitofp i32 %n10 to float
  %r10 = fsub float %s10, %nf10
  %h10a = call float @llvm.fmuladd.f32(float %c3, float %r10, float %c2)
  %h10b = call float @llvm.fmuladd.f32(float %h10a, float %r10, float %c1)
  %e10 = fmul float %h10b, %nf10
  %p11 = getelementptr float, ptr %in, i32 11
  %x11 = load float, ptr %p11
  %s11 = fmul float %x11, %c0
  %n11 = fptosi float %s11 to i32
  %nf11 = sitofp i32 %n11 to float
  %r11 = fsub float %s11, %nf11
  %h11a = call float @llvm.fmuladd.f32(float %c3, float %r11, float %c2)
  %h11b = call float @llvm.fmuladd.f32(float %h11a, float %r11, float %c1)
  %e11 = fmul float %h11b, %nf11
  %p12 = getelementptr float, ptr %in, i32 12
  %x12 = load float, ptr %p12
  %s12 = fmul float %x12, %c0
  %n12 = fptosi float %s12 to i32
  %nf12 = sitofp i32 %n12 to float
  %r12 = fsub float %s12, %nf12
  %h12a = call float @llvm.fmuladd.f32(float %c3, float %r12, float %c2)
  %h12b = call float @llvm.fmuladd.f32(float %h12a, float %r12, float %c1)
  %e12 = fmul float %h12b, %nf12
  %p13 = getelementptr float, ptr %in, i32 13
  %x13 = load float, ptr %p13
  %s13 = fmul float %x13, %c0
  %n13 = fptosi float %s13 to i32
  %nf13 = sitofp i32 %n13 to float
  %r13 = fsub float %s13, %nf13
  %h13a = call float @llvm.fmuladd.f32(float %c3, float %r13, float %c2)
  %h13b = call float @llvm.fmuladd.f32(float %h13a, float %r13, float %c1)
  %e13 = fmul float %h13b, %nf13
  %p14 = getelementptr float, ptr %in, i32 14
  %x14 = load float, ptr %p14
  %s14 = fmul float %x14, %c0
  %n14 = fptosi float %s14 to i32
  %nf14 = sitofp i32 %n14 to float
  %r14 = fsub float %s14, %nf14
  %h14a = call float @llvm.fmuladd.f32(float %c3, float %r14, float %c2)
  %h14b = call float @llvm.fmuladd.f32(float %h14a, float %r14, float %c1)
  %e14 = fmul float %h14b, %nf14
  %p15 = getelementptr float, ptr %in, i32 15
  %x15 = load float, ptr %p15
  %s15 = fmul float %x15, %c0
  %n15 = fptosi float %s15 to i32
  %nf15 = sitofp i32 %n15 to float
  %r15 = fsub float %s15, %nf15
  %h15a = call float @llvm.fmuladd.f32(float %c3, float %r15, float %c2)
  %h15b = call float @llvm.fmuladd.f32(float %h15a, float %r15, float %c1)
  %e15 = fmul float %h15b, %nf15
  %p16 = getelementptr float, ptr %in, i32 16
  %x16 = load float, ptr %p16
  %s16 = fmul float %x16, %c0
  %n16 = fptosi float %s16 to i32
  %nf16 = sitofp i32 %n16 to float
  %r16 = fsub float %s16, %nf16
  %h16a = call float @llvm.fmuladd.f32(float %c3, float %r16, float %c2)
  %h16b = call float @llvm.fmuladd.f32(float %h16a, float %r16, float %c1)
  %e16 = fmul float %h16b, %nf16
  %p17 = getelementptr float, ptr %in, i32 17
  %x17 = load float, ptr %p17
  %s17 = fmul float %x17, %c0
  %n17 = fptosi float %s17 to i32
  %nf17 = sitofp i32 %n17 to float
  %r17 = fsub float %s17, %nf17
  %h17a = call float @llvm.fmuladd.f32(float %c3, float %r17, float %c2)
  %h17b = call float @llvm.fmuladd.f32(float %h17a, float %r17, float %c1)
  %e17 = fmul float %h17b, %nf17
  %p18 = getelementptr float, ptr %in, i32 18
  %x18 = load float, ptr %p18
  %s18 = fmul float %x18, %c0
  %n18 = fptosi float %s18 to i32
  %nf18 = sitofp i32 %n18 to float
  %r18 = fsub float %s18, %nf18
  %h18a = call float @llvm.fmuladd.f32(float %c3, float %r18, float %c2)
  %h18b = call float @llvm.fmuladd.f32(float %h18a, float %r18, float %c1)
  %e18 = fmul float %h18b, %nf18
  %p19 = getelementptr float, ptr %in, i32 19
  %x19 = load float, ptr %p19
  %s19 = fmul float %x19, %c0
  %n19 = fptosi float %s19 to i32
  %nf19 = sitofp i32 %n19 to float
  %r19 = fsub float %s19, %nf19
  %h19a = call float @llvm.fmuladd.f32(float %c3, float %r19, float %c2)
  %h19b = call float @llvm.fmuladd.f32(float %h19a, float %r19, float %c1)
  %e19 = fmul float %h19b, %nf19
  %p20 = getelementptr float, ptr %in, i32 20
  %x20 = load float, ptr %p20
  %s20 = fmul float %x20, %c0
  %n20 = fptosi float %s20 to i32
  %nf20 = sitofp i32 %n20 to float
  %r20 = fsub float %s20, %nf20
  %h20a = call float @llvm.fmuladd.f32(float %c3, float %r20, float %c2)
  %h20b = call float @llvm.fmuladd.f32(float %h20a, float %r20, float %c1)
  %e20 = fmul float %h20b, %nf20
  %p21 = getelementptr float, ptr %in, i32 21
  %x21 = load float, ptr %p21
  %s21 = fmul float %x21, %c0
  %n21 = fptosi float %s21 to i32
  %nf21 = sitofp i32 %n21 to float
  %r21 = fsub float %s21, %nf21
  %h21a = call float @llvm.fmuladd.f32(float %c3, float %r21, float %c2)
  %h21b = call float @llvm.fmuladd.f32(float %h21a, float %r21, float %c1)
  %e21 = fmul float %h21b, %nf21
  %p22 = getelementptr float, ptr %in, i32 22
  %x22 = load float, ptr %p22
  %s22 = fmul float %x22, %c0
  %n22 = fptosi float %s22 to i32
  %nf22 = sitofp i32 %n22 to float
  %r22 = fsub float %s22, %nf22
  %h22a = call float @llvm.fmuladd.f32(float %c3, float %r22, float %c2)
  %h22b = call float @llvm.fmuladd.f32(float %h22a, float %r22, float %c1)
  %e22 = fmul float %h22b, %nf22
  %p23 = getelementptr float, ptr %in, i32 23
  %x23 = load float, ptr %p23
  %s23 = fmul float %x23, %c0
  %n23 = fptosi float %s23 to i32
  %nf23 = sitofp i32 %n23 to float
  %r23 = fsub float %s23, %nf23
  %h23a = call float @llvm.fmuladd.f32(float %c3, float %r23, float %c2)
  %h23b = call float @llvm.fmuladd.f32(float %h23a, float %r23, float %c1)
  %e23 = fmul float %h23b, %nf23
  %p24 = getelementptr float, ptr %in, i32 24
  %x24 = load float, ptr %p24
  %s24 = fmul float %x24, %c0
  %n24 = fptosi float %s24 to i32
  %nf24 = sitofp i32 %n24 to float
  %r24 = fsub float %s24, %nf24
  %h24a = call float @llvm.fmuladd.f32(float %c3, float %r24, float %c2)
  %h24b = call float @llvm.fmuladd.f32(float %h24a, float %r24, float %c1)
  %e24 = fmul float %h24b, %nf24
  %p25 = getelementptr float, ptr %in, i32 25
  %x25 = load float, ptr %p25
  %s25 = fmul float %x25, %c0
  %n25 = fptosi float %s25 to i32
  %nf25 = sitofp i32 %n25 to float
  %r25 = fsub float %s25, %nf25
  %h25a = call float @llvm.fmuladd.f32(float %c3, float %r25, float %c2)
  %h25b = call float @llvm.fmuladd.f32(float %h25a, float %r25, float %c1)
  %e25 = fmul float %h25b, %nf25
  %p26 = getelementptr float, ptr %in, i32 26
  %x26 = load float, ptr %p26
  %s26 = fmul float %x26, %c0
  %n26 = fptosi float %s26 to i32
  %nf26 = sitofp i32 %n26 to float
  %r26 = fsub float %s26, %nf26
  %h26a = call float @llvm.fmuladd.f32(float %c3, float %r26, float %c2)
  %h26b = call float @llvm.fmuladd.f32(float %h26a, float %r26, float %c1)
  %e26 = fmul float %h26b, %nf26
  %p27 = getelementptr float, ptr %in, i32 27
  %x27 = load float, ptr %p27
  %s27 = fmul float %x27, %c0
  %n27 = fptosi float %s27 to i32
  %nf27 = sitofp i32 %n27 to float
  %r27 = fsub float %s27, %nf27
  %h27a = call float @llvm.fmuladd.f32(float %c3, float %r27, float %c2)
  %h27b = call float @llvm.fmuladd.f32(float %h27a, float %r27, float %c1)
  %e27 = fmul float %h27b, %nf27
  %q0 = getelementptr float, ptr %out, i32 0
  store float %e0, ptr %q0
  %q1 = getelementptr float, ptr %out, i32 1
  store float %e1, ptr %q1
  %q2 = getelementptr float, ptr %out, i32 2
  store float %e2, ptr %q2
  %q3 = getelementptr float, ptr %out, i32 3
  store float %e3, ptr %q3
  %q4 = getelementptr float, ptr %out, i32 4
  store float %e4, ptr %q4
  %q5 = getelementptr float, ptr %out, i32 5
  store float %e5, ptr %q5
  %q6 = getelementptr float, ptr %out, i32 6
  store float %e6, ptr %q6
  %q7 = getelementptr float, ptr %out, i32 7
  store float %e7, ptr %q7
  %q8 = getelementptr float, ptr %out, i32 8
  store float %e8, ptr %q8
  %q9 = getelementptr float, ptr %out, i32 9
  store float %e9, ptr %q9
  %q10 = getelementptr float, ptr %out, i32 10
  store float %e10, ptr %q10
  %q11 = getelementptr float, ptr %out, i32 11
  store float %e11, ptr %q11
  %q12 = getelementptr float, ptr %out, i32 12
  store float %e12, ptr %q12
  %q13 = getelementptr float, ptr %out, i32 13
  store float %e13, ptr %q13
  %q14 = getelementptr float, ptr %out, i32 14
  store float %e14, ptr %q14
  %q15 = getelementptr float, ptr %out, i32 15
  store float %e15, ptr %q15
  %q16 = getelementptr float, ptr %out, i32 16
  store float %e16, ptr %q16
  %q17 = getelementptr float, ptr %out, i32 17
  store float %e17, ptr %q17
  %q18 = getelementptr float, ptr %out, i32 18
  store float %e18, ptr %q18
  %q19 = getelementptr float, ptr %out, i32 19
  store float %e19, ptr %q19
  %q20 = getelementptr float, ptr %out, i32 20
  store float %e20, ptr %q20
  %q21 = getelementptr float, ptr %out, i32 21
  store float %e21, ptr %q21
  %q22 = getelementptr float, ptr %out, i32 22
  store float %e22, ptr %q22
  %q23 = getelementptr float, ptr %out, i32 23
  store float %e23, ptr %q23
  %q24 = getelementptr float, ptr %out, i32 24
  store float %e24, ptr %q24
  %q25 = getelementptr float, ptr %out, i32 25
  store float %e25, ptr %q25
  %q26 = getelementptr float, ptr %out, i32 26
  store float %e26, ptr %q26
  %q27 = getelementptr float, ptr %out, i32 27
  store float %e27, ptr %q27
  ret void
}

define void @pair(ptr %in, ptr %tw, ptr %out, i32 %k, float %c) {
  %x0 = load float, ptr %in
  %y0 = fmul float %x0, %c
  %m0 = shl i32 %k, 1
  %a0 = add i32 %m0, %k
  %q0 = getelementptr i8, ptr %tw, i32 %a0
  %w0 = load float, ptr %q0
  %s0 = fmul float %y0, %w0
  %p1 = getelementptr float, ptr %in, i32 1
  %x1 = load float, ptr %p1
  %y1 = fmul float %x1, %c
  %m1 = shl i32 %k, 2
  %a1 = add i32 %m1, %k
  %q1 = getelementptr i8, ptr %tw, i32 %a1
  %w1 = load float, ptr %q1
  %s1 = fmul float %y1, %w1
  %p2 = getelementptr float, ptr %in, i32 2
  %x2 = load float, ptr %p2
  %y2 = fmul float %x2, %c
  %m2 = shl i32 %k, 3
  %a2 = add i32 %m2, %k
  %q2 = getelementptr i8, ptr %tw, i32 %a2
  %w2 = load float, ptr %q2
  %s2 = fmul float %y2, %w2
  store float %s0, ptr %out
  %o1 = getelementptr float, ptr %out, i32 1
  store float %s1, ptr %o1
  %o2 = getelementptr float, ptr %out, i32 2
  store float %s2, ptr %o2
  ret void
}

declare float @llvm.fmuladd.f32(float, float, float)
