; RUN: llc -mtriple=riscv32 -mattr=+m,+a,+zfinx,+zicond,+xvortex -O3 \
; RUN:   -code-model=medium -riscv-vortex-max-regs=64 \
; RUN:   -riscv-vortex-sched-revert-all < %s > %t.revert.s
; RUN: llc -mtriple=riscv32 -mattr=+m,+a,+zfinx,+zicond,+xvortex -O3 \
; RUN:   -code-model=medium -riscv-vortex-max-regs=64 \
; RUN:   -enable-misched=false < %s > %t.unscheduled.s
; RUN: diff %t.revert.s %t.unscheduled.s

; A region whose schedule is not kept leaves no trace: with every region put
; back in its original order (-riscv-vortex-sched-revert-all), the code is the
; code of the function never scheduled. Putting an instruction back by taking
; it out of its block and inserting it again would move its operands within
; the registers' use lists; the greedy allocator sums the spill weight of a
; live range over its use list in floating point, and here that order alone
; gives the copies around the 64-bit multiplies other registers.


define void @kernel_main(i32 %0, i1 %1, i1 %2, float %3, float %4, i1 %5, i1 %6, i64 %7) {
  switch i32 %0, label %51 [
    i32 0, label %9
    i32 1, label %47
  ]

9:                                                ; preds = %14, %8
  br label %10

10:                                               ; preds = %10, %9
  br i1 %1, label %11, label %10

11:                                               ; preds = %10
  br i1 %2, label %12, label %14

12:                                               ; preds = %11
  %13 = tail call i32 @llvm.riscv.vx.uniform.i32.i32(i32 0)
  br i1 %6, label %15, label %46

14:                                               ; preds = %46, %11
  br label %9

15:                                               ; preds = %12
  %16 = fadd float %3, 1.000000e+00
  br i1 %5, label %17, label %46

17:                                               ; preds = %15
  %18 = fadd float %3, 0.000000e+00
  %19 = fcmp ogt float %18, 0.000000e+00
  br i1 %19, label %20, label %21

20:                                               ; preds = %17
  br label %21

21:                                               ; preds = %20, %17
  %22 = phi i1 [ true, %20 ], [ false, %17 ]
  br i1 %22, label %23, label %46

23:                                               ; preds = %21
  %24 = fmul float %16, 0.000000e+00
  br i1 %2, label %25, label %46

25:                                               ; preds = %23
  %26 = fptosi float %24 to i64
  %27 = fptosi float %4 to i64
  br i1 %1, label %28, label %46

28:                                               ; preds = %25
  %29 = fmul float %3, 0.000000e+00
  br i1 %2, label %30, label %46

30:                                               ; preds = %28
  %31 = fptosi float %3 to i64
  %32 = fptosi float %29 to i64
  %33 = sub i64 0, %32
  %34 = sub i64 0, %31
  %35 = mul i64 %32, %7
  %36 = mul i64 %7, %26
  %37 = mul i64 %31, %27
  %38 = or i64 %36, %37
  %39 = mul i64 %33, %26
  %40 = mul i64 %34, %27
  %41 = add i64 %39, %40
  %42 = add i64 %41, %35
  %43 = icmp eq i64 %42, 0
  br i1 %43, label %46, label %44

44:                                               ; preds = %44, %30
  %45 = icmp ugt i64 %38, 0
  br i1 %45, label %44, label %46

46:                                               ; preds = %44, %30, %28, %25, %23, %21, %15, %12
  br label %14

47:                                               ; preds = %8
  %48 = or i32 1, %0
  %49 = mul i32 %48, %0
  %50 = mul i32 %49, 0
  ret void

51:                                               ; preds = %8
  ret void
}

; Function Attrs: nounwind memory(none)
declare i32 @llvm.riscv.vx.uniform.i32.i32(i32) #0

attributes #0 = { nounwind memory(none) }
