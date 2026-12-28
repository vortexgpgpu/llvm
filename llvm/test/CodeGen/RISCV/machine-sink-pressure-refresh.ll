; RUN: llc -mtriple=riscv32 -mattr=+f -target-abi=ilp32f -O2 -verify-machineinstrs \
; RUN:   -stop-after=machine-sink < %s | FileCheck %s

; Eight loop-carried FMA chains, two FMAs per iteration, all operands loaded
; in the loop body. MachineSink moves FMAs from the body into the latch, which
; post-dominates it in the same loop. Each sunk FMA makes its loaded operands
; live into the latch, so the latch's register pressure must be measured again
; after every sink: once it reaches the FPR limit, the rest of the FMAs stay in
; the body instead of all 16 piling into the latch.

; CHECK-LABEL: bb.1.loop:
; CHECK-COUNT-2: FMADD_S
; CHECK-NOT: FMADD_S
; CHECK-LABEL: bb.3.latch:
; CHECK-COUNT-14: FMADD_S
; CHECK-NOT: FMADD_S

declare float @llvm.fmuladd.f32(float, float, float)
declare void @g()

define void @chains(ptr %a, ptr %out, i32 %n, i1 %c) {
entry:
  br label %loop
loop:
  %i = phi i32 [ 0, %entry ], [ %i.next, %latch ]
  %acc0 = phi float [ 0.0, %entry ], [ %s0, %latch ]
  %acc1 = phi float [ 0.0, %entry ], [ %s1, %latch ]
  %acc2 = phi float [ 0.0, %entry ], [ %s2, %latch ]
  %acc3 = phi float [ 0.0, %entry ], [ %s3, %latch ]
  %acc4 = phi float [ 0.0, %entry ], [ %s4, %latch ]
  %acc5 = phi float [ 0.0, %entry ], [ %s5, %latch ]
  %acc6 = phi float [ 0.0, %entry ], [ %s6, %latch ]
  %acc7 = phi float [ 0.0, %entry ], [ %s7, %latch ]
  %base = getelementptr float, ptr %a, i32 %i
  %p0 = getelementptr float, ptr %base, i32 0
  %l0 = load volatile float, ptr %p0
  %p1 = getelementptr float, ptr %base, i32 1
  %l1 = load volatile float, ptr %p1
  %p2 = getelementptr float, ptr %base, i32 2
  %l2 = load volatile float, ptr %p2
  %p3 = getelementptr float, ptr %base, i32 3
  %l3 = load volatile float, ptr %p3
  %p4 = getelementptr float, ptr %base, i32 4
  %l4 = load volatile float, ptr %p4
  %p5 = getelementptr float, ptr %base, i32 5
  %l5 = load volatile float, ptr %p5
  %p6 = getelementptr float, ptr %base, i32 6
  %l6 = load volatile float, ptr %p6
  %p7 = getelementptr float, ptr %base, i32 7
  %l7 = load volatile float, ptr %p7
  %p8 = getelementptr float, ptr %base, i32 8
  %l8 = load volatile float, ptr %p8
  %p9 = getelementptr float, ptr %base, i32 9
  %l9 = load volatile float, ptr %p9
  %p10 = getelementptr float, ptr %base, i32 10
  %l10 = load volatile float, ptr %p10
  %p11 = getelementptr float, ptr %base, i32 11
  %l11 = load volatile float, ptr %p11
  %p12 = getelementptr float, ptr %base, i32 12
  %l12 = load volatile float, ptr %p12
  %p13 = getelementptr float, ptr %base, i32 13
  %l13 = load volatile float, ptr %p13
  %p14 = getelementptr float, ptr %base, i32 14
  %l14 = load volatile float, ptr %p14
  %p15 = getelementptr float, ptr %base, i32 15
  %l15 = load volatile float, ptr %p15
  %p16 = getelementptr float, ptr %base, i32 16
  %l16 = load volatile float, ptr %p16
  %p17 = getelementptr float, ptr %base, i32 17
  %l17 = load volatile float, ptr %p17
  %p18 = getelementptr float, ptr %base, i32 18
  %l18 = load volatile float, ptr %p18
  %p19 = getelementptr float, ptr %base, i32 19
  %l19 = load volatile float, ptr %p19
  %p20 = getelementptr float, ptr %base, i32 20
  %l20 = load volatile float, ptr %p20
  %p21 = getelementptr float, ptr %base, i32 21
  %l21 = load volatile float, ptr %p21
  %p22 = getelementptr float, ptr %base, i32 22
  %l22 = load volatile float, ptr %p22
  %p23 = getelementptr float, ptr %base, i32 23
  %l23 = load volatile float, ptr %p23
  %p24 = getelementptr float, ptr %base, i32 24
  %l24 = load volatile float, ptr %p24
  %p25 = getelementptr float, ptr %base, i32 25
  %l25 = load volatile float, ptr %p25
  %p26 = getelementptr float, ptr %base, i32 26
  %l26 = load volatile float, ptr %p26
  %p27 = getelementptr float, ptr %base, i32 27
  %l27 = load volatile float, ptr %p27
  %p28 = getelementptr float, ptr %base, i32 28
  %l28 = load volatile float, ptr %p28
  %p29 = getelementptr float, ptr %base, i32 29
  %l29 = load volatile float, ptr %p29
  %p30 = getelementptr float, ptr %base, i32 30
  %l30 = load volatile float, ptr %p30
  %p31 = getelementptr float, ptr %base, i32 31
  %l31 = load volatile float, ptr %p31
  %t0 = call float @llvm.fmuladd.f32(float %l0, float %l1, float %acc0)
  %s0 = call float @llvm.fmuladd.f32(float %l2, float %l3, float %t0)
  %t1 = call float @llvm.fmuladd.f32(float %l4, float %l5, float %acc1)
  %s1 = call float @llvm.fmuladd.f32(float %l6, float %l7, float %t1)
  %t2 = call float @llvm.fmuladd.f32(float %l8, float %l9, float %acc2)
  %s2 = call float @llvm.fmuladd.f32(float %l10, float %l11, float %t2)
  %t3 = call float @llvm.fmuladd.f32(float %l12, float %l13, float %acc3)
  %s3 = call float @llvm.fmuladd.f32(float %l14, float %l15, float %t3)
  %t4 = call float @llvm.fmuladd.f32(float %l16, float %l17, float %acc4)
  %s4 = call float @llvm.fmuladd.f32(float %l18, float %l19, float %t4)
  %t5 = call float @llvm.fmuladd.f32(float %l20, float %l21, float %acc5)
  %s5 = call float @llvm.fmuladd.f32(float %l22, float %l23, float %t5)
  %t6 = call float @llvm.fmuladd.f32(float %l24, float %l25, float %acc6)
  %s6 = call float @llvm.fmuladd.f32(float %l26, float %l27, float %t6)
  %t7 = call float @llvm.fmuladd.f32(float %l28, float %l29, float %acc7)
  %s7 = call float @llvm.fmuladd.f32(float %l30, float %l31, float %t7)
  br i1 %c, label %then, label %latch
then:
  call void @g()
  br label %latch
latch:
  %i.next = add i32 %i, 1
  %done = icmp eq i32 %i.next, %n
  br i1 %done, label %exit, label %loop
exit:
  %o0 = getelementptr float, ptr %out, i32 0
  store float %s0, ptr %o0
  %o1 = getelementptr float, ptr %out, i32 1
  store float %s1, ptr %o1
  %o2 = getelementptr float, ptr %out, i32 2
  store float %s2, ptr %o2
  %o3 = getelementptr float, ptr %out, i32 3
  store float %s3, ptr %o3
  %o4 = getelementptr float, ptr %out, i32 4
  store float %s4, ptr %o4
  %o5 = getelementptr float, ptr %out, i32 5
  store float %s5, ptr %o5
  %o6 = getelementptr float, ptr %out, i32 6
  store float %s6, ptr %o6
  %o7 = getelementptr float, ptr %out, i32 7
  store float %s7, ptr %o7
  ret void
}
