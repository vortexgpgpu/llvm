; RUN: llc -O3 -mtriple=riscv32 -mattr=+xvortex -riscv-vortex-max-regs=64 \
; RUN:   -enable-ipra -verify-machineinstrs -stop-after=riscv-vortex-reg-window,1 \
; RUN:   %s -o - \
; RUN:   | FileCheck %s
; RUN: llc -O3 -mtriple=riscv32 -mattr=+xvortex -riscv-vortex-max-regs=64 \
; RUN:   -enable-ipra -debug-pass=Structure %s -o /dev/null 2>&1 \
; RUN:   | FileCheck %s --check-prefix=PASSES

; With register windows, interprocedural register allocation and the machine
; outliner in the pipeline, the register usage is collected once: a call's
; register mask points into the collected usage of its callee, so collecting
; it again would free the mask of every call already rewritten. The mask of
; the call to @g is still @g's (it clobbers a1 alone) after the last pass.

; CHECK-LABEL: name: f
; CHECK: PseudoCALL target-flags(riscv-call) @g, CustomRegMask(
; CHECK-SAME: $x9,$x10,$x12,

; PASSES: Register Usage Information Collector Pass
; PASSES-NOT: Register Usage Information Collector Pass
; PASSES: Machine Outliner
; PASSES: RISC-V Vortex register window placement
; PASSES: Branch relaxation pass
; PASSES-NOT: Register Usage Information Collector Pass
; PASSES: RISC-V Vortex register window placement

define void @g(ptr %p) noinline {
  %v = load volatile i32, ptr %p
  %w = add i32 %v, 1
  store volatile i32 %w, ptr %p
  ret void
}

define void @f(ptr %p, ptr %q) {
entry:
  br label %loop
loop:
  %i = phi i32 [0, %entry], [%n, %loop]
  %a = load i32, ptr %q
  call void @g(ptr %p)
  %b = load i32, ptr %q
  %c = add i32 %a, %b
  store i32 %c, ptr %p
  %n = add i32 %i, 1
  %e = icmp ult i32 %n, 100
  br i1 %e, label %loop, label %exit
exit:
  ret void
}
