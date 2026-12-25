; RUN: llc -mtriple=riscv32 -mattr=+xvortex -riscv-vortex-max-regs=64 \
; RUN:   -enable-ipra -print-regusage %s -o /dev/null 2>&1 | FileCheck %s
; RUN: llc -mtriple=riscv32 -mattr=+xvortex,+c -riscv-vortex-max-regs=64 \
; RUN:   -enable-ipra -print-regusage %s -o /dev/null 2>&1 | FileCheck %s

; Interprocedural register allocation collects the registers a function
; clobbers before the window placement, whose writes can still push a jump
; out of reach: the branch relaxation after it then jumps through any free
; register of x0..x31 it scavenges. In a function large enough for that
; (one with a branch relaxation scratch slot) every such register is reported
; clobbered up front; a small one keeps its precise clobbers.

; CHECK: far Clobbered Registers:
; CHECK-SAME: $x5 $x6 $x7 $x8 $x9 $x10 $x11 $x12 $x13 $x14 $x15 $x16 $x17 $x18 $x19 $x20 $x21 $x22 $x23 $x24 $x25 $x26 $x27 $x28 $x29 $x30 $x31
; CHECK: near Clobbered Registers:
; CHECK-NOT: $x12 

define internal void @far(i32 %a, i32 %b) noinline {
  %c = icmp eq i32 %a, %b
  br i1 %c, label %skip, label %body
body:
  call void asm sideeffect ".space 1048000", ""()
  br label %skip
skip:
  ret void
}

define internal void @near(i32 %a, i32 %b) noinline {
  %c = icmp eq i32 %a, %b
  br i1 %c, label %skip, label %body
body:
  call void asm sideeffect ".space 1000", ""()
  br label %skip
skip:
  ret void
}

define void @caller(i32 %a, i32 %b) {
  call void @far(i32 %a, i32 %b)
  call void @near(i32 %a, i32 %b)
  ret void
}
