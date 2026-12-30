; RUN: llc -mtriple=riscv32 -mattr=+m,+a,+zfinx,+xvortex -O3 \
; RUN:   -riscv-vortex-max-regs=64 -verify-machineinstrs < %s \
; RUN:   | FileCheck %s --check-prefixes=CHECK,RV32
; RUN: llc -mtriple=riscv64 -mattr=+m,+a,+zdinx,+xvortex -O3 \
; RUN:   -riscv-vortex-max-regs=64 -verify-machineinstrs < %s \
; RUN:   | FileCheck %s --check-prefixes=CHECK,RV64

; Insertion sort: the inner loop is divergent and has two exits, the compare
; exit that leaves j and the j == 0 exit that leaves 0, merged by one phi.
; Each exiting block ends in vx_pred[_n] and its branch, with nothing between
; them: a vx_pred that parks the last threads restores the loop's entry mask
; and falls through to the branch, so an instruction there would run for
; threads that left by the other exit (the phi's copy would give them this
; exit's value). The copies come before the vx_pred. In isort_pressure the
; function also has inline asm, so the vx_preds clobber t5/t6 (warp gathers),
; and fourteen values live across the loop push the allocator toward them.

; CHECK-LABEL: isort:
; CHECK:         vx_pred_n [[C0:[a-z0-9]+]], {{[a-z0-9]+}}
; CHECK-NEXT:    bnez [[C0]],
; CHECK:         vx_pred [[C1:[a-z0-9]+]], {{[a-z0-9]+}}
; CHECK-NEXT:    beqz [[C1]],
; CHECK:         li {{[a-z0-9]+}}, 0
; CHECK:         vx_pred_n [[C2:[a-z0-9]+]], {{[a-z0-9]+}}
; CHECK-NEXT:    beqz [[C2]],
; CHECK-NOT:     vx_pred
; CHECK:         ret

define void @isort(ptr nocapture %s, i32 %n) {
entry:
  %cmp24 = icmp ugt i32 %n, 1
  br i1 %cmp24, label %for.body, label %for.cond.cleanup

for.cond.cleanup:
  ret void

for.body:
  %i.025 = phi i32 [ %inc, %while.end ], [ 1, %entry ]
  %arrayidx = getelementptr inbounds i32, ptr %s, i32 %i.025
  %0 = load i32, ptr %arrayidx, align 4
  br label %land.rhs

land.rhs:
  %j.022 = phi i32 [ %dec, %while.body ], [ %i.025, %for.body ]
  %1 = getelementptr i32, ptr %s, i32 %j.022
  %arrayidx2 = getelementptr i8, ptr %1, i32 -4
  %2 = load i32, ptr %arrayidx2, align 4
  %cmp3 = icmp sgt i32 %2, %0
  br i1 %cmp3, label %while.body, label %while.end

while.body:
  store i32 %2, ptr %1, align 4
  %dec = add i32 %j.022, -1
  %cmp1.not = icmp eq i32 %dec, 0
  br i1 %cmp1.not, label %while.end, label %land.rhs, !llvm.loop !0

while.end:
  %j.0.lcssa.ph = phi i32 [ %j.022, %land.rhs ], [ 0, %while.body ]
  %arrayidx7 = getelementptr inbounds i32, ptr %s, i32 %j.0.lcssa.ph
  store i32 %0, ptr %arrayidx7, align 4
  %inc = add nuw i32 %i.025, 1
  %exitcond.not = icmp eq i32 %inc, %n
  br i1 %exitcond.not, label %for.cond.cleanup, label %for.body, !llvm.loop !0
}

; The values live across the vx_preds stay out of t5/t6; the only thing
; between a vx_pred and its branch is a window switch, warp state.
; CHECK-LABEL: isort_pressure:
; RV32:         vx_pred_n s2, s1
; RV32-NEXT:    vx_rwin 0, 0, 0, 0
; RV32-NEXT:    bnez s2,
; RV32:         vx_pred s3, s2
; RV32-NEXT:    beqz s3,
; RV32:         li x40, 0
; RV32:         vx_pred_n s3, s2
; RV32-NEXT:    beqz s3,
; RV64:         vx_pred_n s2, s1
; RV64-NEXT:    bnez s2,
; RV64:         vx_pred s3, s2
; RV64-NEXT:    vx_rwin 0, 0, 0, 0
; RV64-NEXT:    beqz s3,
; RV64:         li x40, 0
; RV64-NEXT:    vx_pred_n s3, s2
; RV64-NEXT:    beqz s3,
; CHECK-NOT:    {{t5|t6}}
; CHECK:        ret

define void @isort_pressure(ptr nocapture %s, i32 %n) {
entry:
  call void asm sideeffect "", ""()
  %p0 = getelementptr i32, ptr %s, i32 100
  %v0 = load volatile i32, ptr %p0
  %p1 = getelementptr i32, ptr %s, i32 101
  %v1 = load volatile i32, ptr %p1
  %p2 = getelementptr i32, ptr %s, i32 102
  %v2 = load volatile i32, ptr %p2
  %p3 = getelementptr i32, ptr %s, i32 103
  %v3 = load volatile i32, ptr %p3
  %p4 = getelementptr i32, ptr %s, i32 104
  %v4 = load volatile i32, ptr %p4
  %p5 = getelementptr i32, ptr %s, i32 105
  %v5 = load volatile i32, ptr %p5
  %p6 = getelementptr i32, ptr %s, i32 106
  %v6 = load volatile i32, ptr %p6
  %p7 = getelementptr i32, ptr %s, i32 107
  %v7 = load volatile i32, ptr %p7
  %p8 = getelementptr i32, ptr %s, i32 108
  %v8 = load volatile i32, ptr %p8
  %p9 = getelementptr i32, ptr %s, i32 109
  %v9 = load volatile i32, ptr %p9
  %p10 = getelementptr i32, ptr %s, i32 110
  %v10 = load volatile i32, ptr %p10
  %p11 = getelementptr i32, ptr %s, i32 111
  %v11 = load volatile i32, ptr %p11
  %p12 = getelementptr i32, ptr %s, i32 112
  %v12 = load volatile i32, ptr %p12
  %p13 = getelementptr i32, ptr %s, i32 113
  %v13 = load volatile i32, ptr %p13
  %cmp24 = icmp ugt i32 %n, 1
  br i1 %cmp24, label %for.body, label %for.cond.cleanup

for.cond.cleanup:
  store volatile i32 %v0, ptr %p0
  store volatile i32 %v1, ptr %p1
  store volatile i32 %v2, ptr %p2
  store volatile i32 %v3, ptr %p3
  store volatile i32 %v4, ptr %p4
  store volatile i32 %v5, ptr %p5
  store volatile i32 %v6, ptr %p6
  store volatile i32 %v7, ptr %p7
  store volatile i32 %v8, ptr %p8
  store volatile i32 %v9, ptr %p9
  store volatile i32 %v10, ptr %p10
  store volatile i32 %v11, ptr %p11
  store volatile i32 %v12, ptr %p12
  store volatile i32 %v13, ptr %p13
  ret void

for.body:
  %i.025 = phi i32 [ %inc, %while.end ], [ 1, %entry ]
  %arrayidx = getelementptr inbounds i32, ptr %s, i32 %i.025
  %0 = load i32, ptr %arrayidx, align 4
  br label %land.rhs

land.rhs:
  %j.022 = phi i32 [ %dec, %while.body ], [ %i.025, %for.body ]
  %1 = getelementptr i32, ptr %s, i32 %j.022
  %arrayidx2 = getelementptr i8, ptr %1, i32 -4
  %2 = load i32, ptr %arrayidx2, align 4
  %cmp3 = icmp sgt i32 %2, %0
  br i1 %cmp3, label %while.body, label %while.end

while.body:
  store i32 %2, ptr %1, align 4
  %dec = add i32 %j.022, -1
  %cmp1.not = icmp eq i32 %dec, 0
  br i1 %cmp1.not, label %while.end, label %land.rhs, !llvm.loop !0

while.end:
  %j.0.lcssa.ph = phi i32 [ %j.022, %land.rhs ], [ 0, %while.body ]
  %arrayidx7 = getelementptr inbounds i32, ptr %s, i32 %j.0.lcssa.ph
  store i32 %0, ptr %arrayidx7, align 4
  %inc = add nuw i32 %i.025, 1
  %exitcond.not = icmp eq i32 %inc, %n
  br i1 %exitcond.not, label %for.cond.cleanup, label %for.body, !llvm.loop !0
}


; The fused exit is unanalyzable, so block placement leaves its branch as
; ISel made it. Its expansion makes the conditional branch take the likelier
; successor: the inner back edge is one taken beqz per iteration, not a
; not-taken bnez to the outer loop and a j back (reduced from flash_attn).

; CHECK-LABEL: latch_swap:
; CHECK:       .LBB{{[0-9]+}}_1:
; CHECK:       .LBB{{[0-9]+}}_2:
; CHECK:         vx_pred_n [[C:[a-z0-9]+]], {{[a-z0-9]+}}
; CHECK-NEXT:    beqz [[C]], .LBB{{[0-9]+}}_2
; CHECK-NEXT:    j .LBB{{[0-9]+}}_1

define void @latch_swap(i1 %c) {
entry:
  br label %outer

outer:
  br label %inner

inner:
  br i1 %c, label %outer, label %inner
}

!0 = distinct !{!0, !1}
!1 = !{!"llvm.loop.unroll.disable"}
