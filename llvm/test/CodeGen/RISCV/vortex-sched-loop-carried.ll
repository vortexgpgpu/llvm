; A single-block loop's live-out value is read in the next iteration of the
; block, no earlier than its reader's depth there. The exit edge of the
; accumulator FMA in @dot is hidden behind the loads of the next iteration, so
; the independent integer ops fill the load latency ahead of the FMA instead
; of following it. In @poly the next FMA reads the accumulator at the top of
; the block: its latency is real, and the integer ops still follow the FMA.
; RUN: llc -mtriple=riscv32 -mattr=+m,+zfinx,+xvortex -riscv-vortex-max-regs=64 \
; RUN:   -vortex-branch-divergence=0 < %s | FileCheck %s --check-prefixes=CHECK,CARRIED
; RUN: llc -mtriple=riscv32 -mattr=+m,+zfinx,+xvortex -riscv-vortex-max-regs=64 \
; RUN:   -vortex-branch-divergence=0 -riscv-vortex-sched-loop-carried-latency=false < %s \
; RUN:   | FileCheck %s --check-prefixes=CHECK,EXIT

define float @dot(ptr %a, ptr %b, ptr %e, i32 %stride) {
; CHECK-LABEL: dot:
; CHECK:       .LBB0_1: # %loop
; CHECK-NEXT:  # =>This Inner Loop Header: Depth=1
; CHECK-NEXT:    lw [[X:[a-z0-9]+]], 0(
; CHECK-NEXT:    lw [[Y:[a-z0-9]+]], 0(
; CARRIED-NEXT:  addi
; CARRIED-NEXT:  add
; CARRIED-NEXT:  fmadd.s a0, [[X]], [[Y]], a0
; EXIT-NEXT:     fmadd.s a0, [[X]], [[Y]], a0
; EXIT-NEXT:     addi
; EXIT-NEXT:     add
; CHECK-NEXT:    bne
entry:
  br label %loop
loop:
  %pa = phi ptr [ %a, %entry ], [ %pa.next, %loop ]
  %pb = phi ptr [ %b, %entry ], [ %pb.next, %loop ]
  %acc = phi float [ 0.0, %entry ], [ %acc.next, %loop ]
  %x = load float, ptr %pa, align 4
  %y = load float, ptr %pb, align 4
  %acc.next = call float @llvm.fma.f32(float %x, float %y, float %acc)
  %pa.next = getelementptr inbounds float, ptr %pa, i32 %stride
  %pb.next = getelementptr inbounds float, ptr %pb, i32 1
  %done = icmp eq ptr %pb.next, %e
  br i1 %done, label %exit, label %loop
exit:
  ret float %acc.next
}

define float @poly(ptr %a, ptr %e, float %c, float %d) {
; CHECK-LABEL: poly:
; CHECK:       .LBB1_1: # %loop
; CHECK-NEXT:  # =>This Inner Loop Header: Depth=1
; CHECK-NEXT:    fmadd.s
; CHECK-NEXT:    addi
; CHECK-NEXT:    bne
entry:
  br label %loop
loop:
  %p = phi ptr [ %a, %entry ], [ %p.next, %loop ]
  %acc = phi float [ 0.0, %entry ], [ %acc.next, %loop ]
  %acc.next = call float @llvm.fma.f32(float %acc, float %c, float %d)
  %p.next = getelementptr inbounds float, ptr %p, i32 1
  %done = icmp eq ptr %p.next, %e
  br i1 %done, label %exit, label %loop
exit:
  ret float %acc.next
}

declare float @llvm.fma.f32(float, float, float)
