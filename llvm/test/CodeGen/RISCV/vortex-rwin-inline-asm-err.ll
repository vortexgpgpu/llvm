; RUN: not llc -mtriple=riscv32 -mattr=+xvortex -riscv-vortex-max-regs=64 \
; RUN:   < %s -o /dev/null 2>&1 | FileCheck %s --check-prefix=TEXT
; RUN: not llc -mtriple=riscv32 -mattr=+xvortex < %s -o /dev/null 2>&1 \
; RUN:   | FileCheck %s --check-prefix=RESERVED
; RUN: not llc -mtriple=riscv32 -riscv-vortex-max-regs=64 < %s -o /dev/null 2>&1 \
; RUN:   | FileCheck %s --check-prefix=RESERVED

; Inline asm is assembled with the register windows zero, so its text cannot
; name x32 and up: "addi x40, ..." would be "addi x8, ...".
; TEXT: error: inline asm text names x40, which only a register window reaches

; Without windows (or without XVortex) x32 and up do not exist.
; RESERVED: error: couldn't allocate output register for constraint '{x40}'
define i32 @text(i32 %a) {
  %v = call i32 asm sideeffect "addi $0, $1, 1", "={x40},{x40}"(i32 %a)
  ret i32 %v
}
