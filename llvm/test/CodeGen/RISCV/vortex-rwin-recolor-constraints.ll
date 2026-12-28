; REQUIRES: asserts
; The other register-window defaults and the scheduler's critical-first
; pick are off in these RUN lines.
; DEFINE: %{rwin-off} = -riscv-vortex-rwin-reorder-latency=0 \
; DEFINE:   -riscv-vortex-rwin-parity-tiebreak=0 \
; DEFINE:   -riscv-vortex-window-sched-gate=0 \
; DEFINE:   -riscv-vortex-sched-critical-first=0
; RUN: llc -mtriple=riscv32 -mattr=+m,+zfinx,+xvortex -O3 \
; RUN:   %{rwin-off} -riscv-vortex-rwin-recolor=0 \
; RUN:   -riscv-vortex-max-regs=64 < %s | FileCheck %s
; RUN: llc -mtriple=riscv32 -mattr=+m,+zfinx,+xvortex -O3 \
; RUN:   %{rwin-off} \
; RUN:   -riscv-vortex-max-regs=64 -riscv-vortex-rwin-recolor < %s \
; RUN:   | FileCheck %s
; RUN: llc -mtriple=riscv32 -mattr=+m,+zfinx,+xvortex -O3 \
; RUN:   %{rwin-off} \
; RUN:   -riscv-vortex-max-regs=64 -riscv-vortex-rwin-recolor \
; RUN:   -riscv-vortex-rwin-recolor-phase \
; RUN:   -riscv-vortex-rwin-recolor-tie < %s | FileCheck %s
; RUN: llc -mtriple=riscv32 -mattr=+m,+zfinx,+xvortex -O3 \
; RUN:   %{rwin-off} -riscv-vortex-rwin-recolor=0 \
; RUN:   -riscv-vortex-max-regs=64 -stats < %s -o /dev/null 2>&1 \
; RUN:   | FileCheck %s --check-prefix=BASE
; RUN: llc -mtriple=riscv32 -mattr=+m,+zfinx,+xvortex -O3 \
; RUN:   %{rwin-off} \
; RUN:   -riscv-vortex-max-regs=64 -riscv-vortex-rwin-recolor -stats < %s \
; RUN:   -o /dev/null 2>&1 | FileCheck %s --check-prefix=RECOLOR

; The loop of vortex-rwin-recolor.ll, with a loop invariant and a loop
; temporary also read by inline asm, whose operands the window placement
; cannot give windows (their class keeps them in x1..x31). The recoloring
; moves other values between windows (32 -> 24 window writes) but neither
; inline-asm operand: each move keeps a value in its register class. The
; phase sweeps (with the tie votes) use the same moves.

; CHECK-LABEL: kern:
; CHECK:         vx_split_n a3, a4
; CHECK:         # keep s0 t5

; BASE:     32 riscv-vortex-reg-window     - Number of vx_rwin instructions inserted
; BASE-NOT: riscv-vortex-window-recolor
; RECOLOR:  24 riscv-vortex-reg-window     - Number of vx_rwin instructions inserted
; RECOLOR:  4 riscv-vortex-window-recolor - Number of virtual registers moved to another window

define void @kern(ptr noalias %a, ptr noalias readonly %w, i32 %n) {
entry:
  %0 = load float, ptr %w, align 4
  %arrayidx1 = getelementptr inbounds nuw i8, ptr %w, i32 4
  %1 = load float, ptr %arrayidx1, align 4
  %arrayidx2 = getelementptr inbounds nuw i8, ptr %w, i32 8
  %2 = load float, ptr %arrayidx2, align 4
  %arrayidx3 = getelementptr inbounds nuw i8, ptr %w, i32 12
  %3 = load float, ptr %arrayidx3, align 4
  %arrayidx4 = getelementptr inbounds nuw i8, ptr %w, i32 16
  %4 = load float, ptr %arrayidx4, align 4
  %arrayidx5 = getelementptr inbounds nuw i8, ptr %w, i32 20
  %5 = load float, ptr %arrayidx5, align 4
  %arrayidx6 = getelementptr inbounds nuw i8, ptr %w, i32 24
  %6 = load float, ptr %arrayidx6, align 4
  %arrayidx7 = getelementptr inbounds nuw i8, ptr %w, i32 28
  %7 = load float, ptr %arrayidx7, align 4
  %arrayidx8 = getelementptr inbounds nuw i8, ptr %w, i32 32
  %8 = load float, ptr %arrayidx8, align 4
  %arrayidx9 = getelementptr inbounds nuw i8, ptr %w, i32 36
  %9 = load float, ptr %arrayidx9, align 4
  %arrayidx10 = getelementptr inbounds nuw i8, ptr %w, i32 40
  %10 = load float, ptr %arrayidx10, align 4
  %arrayidx11 = getelementptr inbounds nuw i8, ptr %w, i32 44
  %11 = load float, ptr %arrayidx11, align 4
  %arrayidx12 = getelementptr inbounds nuw i8, ptr %w, i32 48
  %12 = load float, ptr %arrayidx12, align 4
  %arrayidx13 = getelementptr inbounds nuw i8, ptr %w, i32 52
  %13 = load float, ptr %arrayidx13, align 4
  %arrayidx14 = getelementptr inbounds nuw i8, ptr %w, i32 56
  %14 = load float, ptr %arrayidx14, align 4
  %arrayidx15 = getelementptr inbounds nuw i8, ptr %w, i32 60
  %15 = load float, ptr %arrayidx15, align 4
  %arrayidx16 = getelementptr inbounds nuw i8, ptr %w, i32 64
  %16 = load float, ptr %arrayidx16, align 4
  %arrayidx17 = getelementptr inbounds nuw i8, ptr %w, i32 68
  %17 = load float, ptr %arrayidx17, align 4
  %arrayidx18 = getelementptr inbounds nuw i8, ptr %w, i32 72
  %18 = load float, ptr %arrayidx18, align 4
  %arrayidx19 = getelementptr inbounds nuw i8, ptr %w, i32 76
  %19 = load float, ptr %arrayidx19, align 4
  %arrayidx20 = getelementptr inbounds nuw i8, ptr %w, i32 80
  %20 = load float, ptr %arrayidx20, align 4
  %arrayidx21 = getelementptr inbounds nuw i8, ptr %w, i32 84
  %21 = load float, ptr %arrayidx21, align 4
  %arrayidx22 = getelementptr inbounds nuw i8, ptr %w, i32 88
  %22 = load float, ptr %arrayidx22, align 4
  %arrayidx23 = getelementptr inbounds nuw i8, ptr %w, i32 92
  %23 = load float, ptr %arrayidx23, align 4
  %cmp132 = icmp sgt i32 %n, 0
  br i1 %cmp132, label %for.body, label %for.cond.cleanup

for.cond.cleanup:                                 ; preds = %for.body, %entry
  ret void

for.body:                                         ; preds = %entry, %for.body
  %i.0133 = phi i32 [ %inc, %for.body ], [ 0, %entry ]
  %add.ptr.idx = mul nuw nsw i32 %i.0133, 48
  %add.ptr = getelementptr inbounds nuw i8, ptr %a, i32 %add.ptr.idx
  %24 = load float, ptr %add.ptr, align 4
  %arrayidx25 = getelementptr inbounds nuw i8, ptr %add.ptr, i32 4
  %25 = load float, ptr %arrayidx25, align 4
  %arrayidx26 = getelementptr inbounds nuw i8, ptr %add.ptr, i32 8
  %26 = load float, ptr %arrayidx26, align 4
  %arrayidx27 = getelementptr inbounds nuw i8, ptr %add.ptr, i32 12
  %27 = load float, ptr %arrayidx27, align 4
  %arrayidx28 = getelementptr inbounds nuw i8, ptr %add.ptr, i32 16
  %28 = load float, ptr %arrayidx28, align 4
  %arrayidx29 = getelementptr inbounds nuw i8, ptr %add.ptr, i32 20
  %29 = load float, ptr %arrayidx29, align 4
  %arrayidx30 = getelementptr inbounds nuw i8, ptr %add.ptr, i32 24
  %30 = load float, ptr %arrayidx30, align 4
  %arrayidx31 = getelementptr inbounds nuw i8, ptr %add.ptr, i32 28
  %31 = load float, ptr %arrayidx31, align 4
  %arrayidx32 = getelementptr inbounds nuw i8, ptr %add.ptr, i32 32
  %32 = load float, ptr %arrayidx32, align 4
  %arrayidx33 = getelementptr inbounds nuw i8, ptr %add.ptr, i32 36
  %33 = load float, ptr %arrayidx33, align 4
  %arrayidx34 = getelementptr inbounds nuw i8, ptr %add.ptr, i32 40
  %34 = load float, ptr %arrayidx34, align 4
  %arrayidx35 = getelementptr inbounds nuw i8, ptr %add.ptr, i32 44
  %35 = load float, ptr %arrayidx35, align 4
  %mul37 = fmul float %1, %25
  %36 = tail call float @llvm.fmuladd.f32(float %24, float %0, float %mul37)
  store float %36, ptr %add.ptr, align 4
  %mul40 = fmul float %3, %26
  %37 = tail call float @llvm.fmuladd.f32(float %25, float %2, float %mul40)
  store float %37, ptr %arrayidx25, align 4
  %mul43 = fmul float %5, %27
  %38 = tail call float @llvm.fmuladd.f32(float %26, float %4, float %mul43)
  store float %38, ptr %arrayidx26, align 4
  %mul46 = fmul float %7, %28
  %39 = tail call float @llvm.fmuladd.f32(float %27, float %6, float %mul46)
  store float %39, ptr %arrayidx27, align 4
  %mul49 = fmul float %9, %29
  %40 = tail call float @llvm.fmuladd.f32(float %28, float %8, float %mul49)
  store float %40, ptr %arrayidx28, align 4
  %mul52 = fmul float %11, %30
  %41 = tail call float @llvm.fmuladd.f32(float %29, float %10, float %mul52)
  store float %41, ptr %arrayidx29, align 4
  %mul55 = fmul float %13, %31
  %42 = tail call float @llvm.fmuladd.f32(float %30, float %12, float %mul55)
  store float %42, ptr %arrayidx30, align 4
  %mul58 = fmul float %15, %32
  %43 = tail call float @llvm.fmuladd.f32(float %31, float %14, float %mul58)
  store float %43, ptr %arrayidx31, align 4
  %mul61 = fmul float %17, %33
  %44 = tail call float @llvm.fmuladd.f32(float %32, float %16, float %mul61)
  store float %44, ptr %arrayidx32, align 4
  %mul64 = fmul float %19, %34
  %45 = tail call float @llvm.fmuladd.f32(float %33, float %18, float %mul64)
  store float %45, ptr %arrayidx33, align 4
  %mul67 = fmul float %21, %35
  %46 = tail call float @llvm.fmuladd.f32(float %34, float %20, float %mul67)
  store float %46, ptr %arrayidx34, align 4
  %mul70 = fmul float %23, %24
  %47 = tail call float @llvm.fmuladd.f32(float %35, float %22, float %mul70)
  store float %47, ptr %arrayidx35, align 4
  call void asm sideeffect "# keep $0 $1", "r,r"(float %13, float %35)
  %inc = add nuw nsw i32 %i.0133, 1
  %exitcond.not = icmp eq i32 %inc, %n
  br i1 %exitcond.not, label %for.cond.cleanup, label %for.body
}

declare float @llvm.fmuladd.f32(float, float, float)
