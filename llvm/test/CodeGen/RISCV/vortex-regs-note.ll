; RUN: rm -rf %t && split-file %s %t
; RUN: llc -mtriple=riscv32 -mattr=+xvortex -riscv-vortex-max-regs=64 \
; RUN:   -start-before=riscv-vortex-reg-window %t/regs.mir -o - \
; RUN:   | FileCheck %s --check-prefix=ASM
; RUN: llc -mtriple=riscv32 -mattr=+xvortex -riscv-vortex-max-regs=64 \
; RUN:   -start-before=riscv-vortex-reg-window %t/regs.mir -filetype=obj \
; RUN:   -o %t/regs.o
; RUN: llvm-readobj -x .note.vortex %t/regs.o | FileCheck %s --check-prefix=REGS
; RUN: llc -mtriple=riscv32 -mattr=+xvortex -riscv-vortex-max-regs=256 \
; RUN:   %t/asm.ll -filetype=obj -o %t/asm.o
; RUN: llvm-readobj -x .note.vortex %t/asm.o | FileCheck %s --check-prefix=INLINE
; RUN: llc -mtriple=riscv32 -mattr=+xvortex -riscv-vortex-max-regs=64 \
; RUN:   %t/plain.ll -filetype=obj -o %t/plain64.o
; RUN: llvm-readobj -x .note.vortex %t/plain64.o \
; RUN:   | FileCheck %s --check-prefix=PLAIN64
; RUN: llc -mtriple=riscv32 -mattr=+xvortex %t/plain.ll -filetype=obj \
; RUN:   -o %t/plain32.o
; RUN: llvm-readelf -S %t/plain32.o | FileCheck %s --check-prefix=NONOTE
; RUN: llc -mtriple=riscv64 -mattr=+xvortex -riscv-vortex-max-regs=64 \
; RUN:   %t/plain.ll -filetype=obj -o %t/plain-rv64.o
; RUN: llvm-readobj -x .note.vortex %t/plain-rv64.o \
; RUN:   | FileCheck %s --check-prefix=PLAIN64

; The .note.vortex note records the registers per thread the code names
; (32 per window it reaches, through its registers, its window writes and the
; window writes of its inline asm) and the register count it was built for,
; so that the loader can refuse code a device cannot run. Code that names
; only x0..x31 and was built for 32 registers has none.

; ASM:      .section .note.vortex,"",@note
; ASM-NEXT: .p2align 2, 0x0
; ASM-NEXT: .word 7
; ASM-NEXT: .word 12
; ASM-NEXT: .word 1
; ASM-NEXT: .asciz "Vortex"
; ASM-NEXT: .p2align 2, 0x0
; ASM-NEXT: .word 1
; ASM-NEXT: .word 64
; ASM-NEXT: .word 64

;                namesz   descsz   type     "Vort"
; REGS:    0x00000000 07000000 0c000000 01000000 566f7274
;                "ex\0\0" version  named    built for
; REGS-NEXT: 0x00000010 65780000 01000000 40000000 40000000

; INLINE:  0x00000010 65780000 01000000 80000000 00010000

; PLAIN64: 0x00000010 65780000 01000000 20000000 40000000

; NONOTE-NOT: .note.vortex

;--- regs.mir
--- |
  define void @f() { ret void }
...
---
name: f
tracksRegLiveness: true
body: |
  bb.0:
    liveins: $x10, $x41
    $x40 = ADD $x41, $x10
    $x10 = ADD $x40, $x10
    PseudoRET implicit $x10
...

;--- asm.ll
define void @g() {
  call void asm sideeffect "vx_rwin 3, 0, 0, 0\0Avx_rwin 0, 0, 0, 0", ""()
  ret void
}

;--- plain.ll
define i32 @h(i32 %a, i32 %b) {
  %c = add i32 %a, %b
  ret i32 %c
}
