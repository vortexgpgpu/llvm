; The other register-window defaults and the scheduler's critical-first
; pick are off in these RUN lines.
; DEFINE: %{rwin-off} = -riscv-vortex-rwin-reorder-latency=0 \
; DEFINE:   -riscv-vortex-rwin-parity-tiebreak=0 \
; DEFINE:   -riscv-vortex-window-sched-gate=0 \
; DEFINE:   -riscv-vortex-sched-critical-first=0
; RUN: llc -mtriple=riscv32 -mattr=+m,+zfinx,+zicond,+xvortex -O3 \
; RUN:   %{rwin-off} -riscv-vortex-rwin-recolor-phase=0 \
; RUN:   -riscv-vortex-rwin-recolor-tie=0 \
; RUN:   -riscv-vortex-max-regs=64 -riscv-vortex-rwin-recolor < %s \
; RUN:   | grep -E "vx_(rwin|rpfx)" | count 63
; RUN: llc -mtriple=riscv32 -mattr=+m,+zfinx,+zicond,+xvortex -O3 \
; RUN:   %{rwin-off} -riscv-vortex-rwin-recolor-tie=0 \
; RUN:   -riscv-vortex-max-regs=64 -riscv-vortex-rwin-recolor \
; RUN:   -riscv-vortex-rwin-recolor-phase < %s \
; RUN:   | grep -E "vx_(rwin|rpfx)" | count 37
; RUN: llc -mtriple=riscv32 -mattr=+m,+zfinx,+zicond,+xvortex -O3 \
; RUN:   %{rwin-off} -riscv-vortex-rwin-recolor-tie=0 \
; RUN:   -riscv-vortex-max-regs=64 -riscv-vortex-rwin-recolor \
; RUN:   -riscv-vortex-rwin-recolor-phase < %s | FileCheck %s
; RUN: llc -mtriple=riscv32 -mattr=+m,+zfinx,+zicond,+xvortex -O3 \
; RUN:   %{rwin-off} \
; RUN:   -riscv-vortex-max-regs=64 -riscv-vortex-rwin-recolor \
; RUN:   -riscv-vortex-rwin-recolor-phase -riscv-vortex-rwin-recolor-tie < %s \
; RUN:   | grep -E "vx_(rwin|rpfx)" | count 43
;
; Debug values change nothing: debugify puts one after every instruction.
; RUN: llc -mtriple=riscv32 -mattr=+m,+zfinx,+zicond,+xvortex -O3 \
; RUN:   %{rwin-off} \
; RUN:   -riscv-vortex-max-regs=64 -riscv-vortex-rwin-recolor \
; RUN:   -riscv-vortex-rwin-recolor-phase \
; RUN:   -riscv-vortex-rwin-recolor-tie -filetype=obj < %s -o %t.o
; RUN: llvm-objdump -d --no-show-raw-insn %t.o > %t.nodbg
; RUN: opt -passes=debugify < %s | llc -mtriple=riscv32 \
; RUN:   %{rwin-off} \
; RUN:   -mattr=+m,+zfinx,+zicond,+xvortex -O3 -riscv-vortex-max-regs=64 \
; RUN:   -riscv-vortex-rwin-recolor \
; RUN:   -riscv-vortex-rwin-recolor-phase -riscv-vortex-rwin-recolor-tie \
; RUN:   -filetype=obj -o %t.o
; RUN: llvm-objdump -d --no-show-raw-insn %t.o > %t.dbg
; RUN: diff %t.nodbg %t.dbg

; Four stages of an odd-even transposition network on 12 keys. The allocator
; is blind to windows and puts each new key in the first free register, so
; neighbouring compare-exchanges name registers of both windows in one field.
; The recoloring's moves, each priced alone, leave 63 window writes: no single
; move out of the mix saves one. The phase assignment
; (-riscv-vortex-rwin-recolor-phase) moves every value to the window its
; neighbours use in the same field, all at once, and the rounds run again: 37
; writes. The recoloring keeps the allocator's spill decisions: none here.
; The tie votes (-riscv-vortex-rwin-recolor-tie) also count the windows of
; the values each key is computed from and computes; in a compare-exchange
; network those pull the keys across the phases' windows: 43 writes, still
; fewer than the rounds alone, so the result is kept.

; CHECK-LABEL: sortnet:
; CHECK-NOT: (sp)
; CHECK: ret

define void @sortnet(ptr noalias %k) {
entry:
  %0 = load i32, ptr %k, align 4
  %arrayidx1 = getelementptr inbounds nuw i8, ptr %k, i32 4
  %1 = load i32, ptr %arrayidx1, align 4
  %arrayidx2 = getelementptr inbounds nuw i8, ptr %k, i32 8
  %2 = load i32, ptr %arrayidx2, align 4
  %arrayidx3 = getelementptr inbounds nuw i8, ptr %k, i32 12
  %3 = load i32, ptr %arrayidx3, align 4
  %arrayidx4 = getelementptr inbounds nuw i8, ptr %k, i32 16
  %4 = load i32, ptr %arrayidx4, align 4
  %arrayidx5 = getelementptr inbounds nuw i8, ptr %k, i32 20
  %5 = load i32, ptr %arrayidx5, align 4
  %arrayidx6 = getelementptr inbounds nuw i8, ptr %k, i32 24
  %6 = load i32, ptr %arrayidx6, align 4
  %arrayidx7 = getelementptr inbounds nuw i8, ptr %k, i32 28
  %7 = load i32, ptr %arrayidx7, align 4
  %arrayidx8 = getelementptr inbounds nuw i8, ptr %k, i32 32
  %8 = load i32, ptr %arrayidx8, align 4
  %arrayidx9 = getelementptr inbounds nuw i8, ptr %k, i32 36
  %9 = load i32, ptr %arrayidx9, align 4
  %arrayidx10 = getelementptr inbounds nuw i8, ptr %k, i32 40
  %10 = load i32, ptr %arrayidx10, align 4
  %arrayidx11 = getelementptr inbounds nuw i8, ptr %k, i32 44
  %11 = load i32, ptr %arrayidx11, align 4
  %cond = tail call i32 @llvm.smin.i32(i32 %0, i32 %1)
  %cond16 = tail call i32 @llvm.smax.i32(i32 %0, i32 %1)
  %cond22 = tail call i32 @llvm.smin.i32(i32 %2, i32 %3)
  %cond28 = tail call i32 @llvm.smax.i32(i32 %2, i32 %3)
  %cond34 = tail call i32 @llvm.smin.i32(i32 %4, i32 %5)
  %cond40 = tail call i32 @llvm.smax.i32(i32 %4, i32 %5)
  %cond46 = tail call i32 @llvm.smin.i32(i32 %6, i32 %7)
  %cond52 = tail call i32 @llvm.smax.i32(i32 %6, i32 %7)
  %cond58 = tail call i32 @llvm.smin.i32(i32 %8, i32 %9)
  %cond64 = tail call i32 @llvm.smax.i32(i32 %8, i32 %9)
  %cond70 = tail call i32 @llvm.smin.i32(i32 %10, i32 %11)
  %cond76 = tail call i32 @llvm.smax.i32(i32 %10, i32 %11)
  %cond82 = tail call i32 @llvm.smin.i32(i32 %cond16, i32 %cond22)
  %cond88 = tail call i32 @llvm.smax.i32(i32 %cond16, i32 %cond22)
  %cond94 = tail call i32 @llvm.smin.i32(i32 %cond28, i32 %cond34)
  %cond100 = tail call i32 @llvm.smax.i32(i32 %cond28, i32 %cond34)
  %cond106 = tail call i32 @llvm.smin.i32(i32 %cond40, i32 %cond46)
  %cond112 = tail call i32 @llvm.smax.i32(i32 %cond40, i32 %cond46)
  %cond118 = tail call i32 @llvm.smin.i32(i32 %cond52, i32 %cond58)
  %cond124 = tail call i32 @llvm.smax.i32(i32 %cond52, i32 %cond58)
  %cond130 = tail call i32 @llvm.smin.i32(i32 %cond64, i32 %cond70)
  %cond136 = tail call i32 @llvm.smax.i32(i32 %cond64, i32 %cond70)
  %cond142 = tail call i32 @llvm.smin.i32(i32 %cond, i32 %cond82)
  %cond148 = tail call i32 @llvm.smax.i32(i32 %cond, i32 %cond82)
  %cond154 = tail call i32 @llvm.smin.i32(i32 %cond88, i32 %cond94)
  %cond160 = tail call i32 @llvm.smax.i32(i32 %cond88, i32 %cond94)
  %cond166 = tail call i32 @llvm.smin.i32(i32 %cond100, i32 %cond106)
  %cond172 = tail call i32 @llvm.smax.i32(i32 %cond100, i32 %cond106)
  %cond178 = tail call i32 @llvm.smin.i32(i32 %cond112, i32 %cond118)
  %cond184 = tail call i32 @llvm.smax.i32(i32 %cond112, i32 %cond118)
  %cond190 = tail call i32 @llvm.smin.i32(i32 %cond124, i32 %cond130)
  %cond196 = tail call i32 @llvm.smax.i32(i32 %cond124, i32 %cond130)
  %cond202 = tail call i32 @llvm.smin.i32(i32 %cond136, i32 %cond76)
  %cond208 = tail call i32 @llvm.smax.i32(i32 %cond136, i32 %cond76)
  %cond214 = tail call i32 @llvm.smin.i32(i32 %cond148, i32 %cond154)
  %cond220 = tail call i32 @llvm.smax.i32(i32 %cond148, i32 %cond154)
  %cond226 = tail call i32 @llvm.smin.i32(i32 %cond160, i32 %cond166)
  %cond232 = tail call i32 @llvm.smax.i32(i32 %cond160, i32 %cond166)
  %cond238 = tail call i32 @llvm.smin.i32(i32 %cond172, i32 %cond178)
  %cond244 = tail call i32 @llvm.smax.i32(i32 %cond172, i32 %cond178)
  %cond250 = tail call i32 @llvm.smin.i32(i32 %cond184, i32 %cond190)
  %cond256 = tail call i32 @llvm.smax.i32(i32 %cond184, i32 %cond190)
  %cond262 = tail call i32 @llvm.smin.i32(i32 %cond196, i32 %cond202)
  %cond268 = tail call i32 @llvm.smax.i32(i32 %cond196, i32 %cond202)
  store i32 %cond142, ptr %k, align 4
  store i32 %cond214, ptr %arrayidx1, align 4
  store i32 %cond220, ptr %arrayidx2, align 4
  store i32 %cond226, ptr %arrayidx3, align 4
  store i32 %cond232, ptr %arrayidx4, align 4
  store i32 %cond238, ptr %arrayidx5, align 4
  store i32 %cond244, ptr %arrayidx6, align 4
  store i32 %cond250, ptr %arrayidx7, align 4
  store i32 %cond256, ptr %arrayidx8, align 4
  store i32 %cond262, ptr %arrayidx9, align 4
  store i32 %cond268, ptr %arrayidx10, align 4
  store i32 %cond208, ptr %arrayidx11, align 4
  ret void
}

declare i32 @llvm.smin.i32(i32, i32)

declare i32 @llvm.smax.i32(i32, i32)
