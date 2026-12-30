# REQUIRES: riscv
# RUN: rm -rf %t && split-file %s %t && cd %t
# RUN: llvm-mc -filetype=obj -triple=riscv32 -mattr=+xvortex w1.s -o w1.o
# RUN: llvm-mc -filetype=obj -triple=riscv32 -mattr=+xvortex \
# RUN:   -riscv-vortex-max-regs=256 w2.s -o w2.o
# RUN: llvm-mc -filetype=obj -triple=riscv32 -mattr=+xvortex plain.s -o plain.o
# RUN: llvm-mc -filetype=obj -triple=riscv32 -mattr=+xvortex \
# RUN:   -riscv-add-build-attributes plain.s -o plain-attr.o
# RUN: llvm-mc -filetype=obj -triple=riscv32 stale.s -o stale.o
# RUN: llvm-mc -filetype=obj -triple=riscv32 data.s -o data.o
# RUN: llvm-mc -filetype=obj -triple=riscv32 -mattr=+c gc.s -o gc.o

## One note, with the most registers any input names and is built for.
# RUN: ld.lld -e 0 w1.o w2.o -o w12
# RUN: llvm-readelf -S w12 | FileCheck %s --check-prefix=ONE
# RUN: llvm-readobj -x .note.vortex w12 | FileCheck %s --check-prefix=W12
# ONE-COUNT-1: .note.vortex
# ONE-NOT:     .note.vortex
# W12: 0x00000010 65780000 02000000 60000000 00010000

## A note that undercounts (an old assembler, or a hand-written one) is
## corrected from the window writes in the linked code.
# RUN: ld.lld -e 0 stale.o -o stale
# RUN: llvm-readobj -x .note.vortex stale | FileCheck %s --check-prefix=STALE
# STALE: 0x00000010 65780000 01000000 a0000000 a0000000

## Window writes in data: at a halfword offset counted, at an odd byte offset
## (never fetched as an instruction) not. Any XVortex input (by its
## attributes) turns the check on.
# RUN: ld.lld -e 0 plain-attr.o data.o -o data
# RUN: llvm-readobj -x .note.vortex data | FileCheck %s --check-prefix=DATA
# DATA: 0x00000010 65780000 01000000 80000000 80000000

## Without XVortex inputs the code is not Vortex code: no note.
# RUN: ld.lld -e 0 data.o -o novortex
# RUN: llvm-readelf -S novortex | FileCheck %s --check-prefix=NONOTE
# RUN: ld.lld -e 0 plain.o -o plain
# RUN: llvm-readelf -S plain | FileCheck %s --check-prefix=NONOTE
# NONOTE-NOT: .note.vortex

## Code removed by --gc-sections does not count; the 16-bit instructions
## before a window write are decoded as such.
# RUN: ld.lld -e _start w1.o gc.o --gc-sections -o gc
# RUN: llvm-readobj -x .note.vortex gc | FileCheck %s --check-prefix=GC
# RUN: ld.lld -e _start w1.o gc.o -o nogc
# RUN: llvm-readobj -x .note.vortex nogc | FileCheck %s --check-prefix=NOGC
# GC:   0x00000010 65780000 02000000 60000000 60000000
# NOGC: 0x00000010 65780000 02000000 e0000000 e0000000

## "Named" comes from the linked code alone, after --gc-sections: a removed
## function's windows do not count, although its object's note names them.
## "Built for" stays the most any input note records.
# RUN: llvm-mc -filetype=obj -triple=riscv32 -mattr=+xvortex gcnote.s -o gcnote.o
# RUN: llvm-readobj -x .note.vortex gcnote.o | FileCheck %s --check-prefix=GCNOTE-O
# RUN: ld.lld -e _start gcnote.o --gc-sections -o gcnote
# RUN: llvm-readobj -x .note.vortex gcnote | FileCheck %s --check-prefix=GCNOTE
# RUN: ld.lld -e _start gcnote.o -o gcnote-all
# RUN: llvm-readobj -x .note.vortex gcnote-all | FileCheck %s --check-prefix=GCNOTE-ALL
# GCNOTE-O:   0x00000010 65780000 02000000 00010000 00010000
# GCNOTE:     0x00000010 65780000 02000000 40000000 00010000
# GCNOTE-ALL: 0x00000010 65780000 02000000 00010000 00010000

## A field the linker fills is counted after relocation. The assembler counts
## a custom-2 word with a fixup as the highest window; the linked word decides
## "named": %lo(target) = 0x20 makes `.insn i 0x5b, 3, x7, x7` a vx_rwin to
## window 7 and `.insn i 0x5b, 0, x1, x0` one to window 1; 0 makes neither a
## window write.
# RUN: llvm-mc -filetype=obj -triple=riscv32 -mattr=+xvortex reloc7.s -o reloc7.o
# RUN: llvm-mc -filetype=obj -triple=riscv32 -mattr=+xvortex reloc1.s -o reloc1.o
# RUN: llvm-readobj -x .note.vortex reloc7.o | FileCheck %s --check-prefix=RELOC-O
# RUN: ld.lld -e _start --defsym=target=0x80000020 reloc7.o -o reloc7
# RUN: llvm-objdump -d --mattr=+xvortex reloc7 | FileCheck %s --check-prefix=RELOC7-D
# RUN: llvm-readobj -x .note.vortex reloc7 | FileCheck %s --check-prefix=RELOC7
# RUN: ld.lld -e _start --defsym=target=0x80000020 reloc1.o -o reloc1
# RUN: llvm-readobj -x .note.vortex reloc1 | FileCheck %s --check-prefix=RELOC1
# RUN: ld.lld -e _start --defsym=target=0x80000000 reloc7.o -o reloc0
# RUN: llvm-readobj -x .note.vortex reloc0 | FileCheck %s --check-prefix=RELOC0
# RELOC-O:  0x00000010 65780000 01000000 00010000 00010000
# RELOC7-D: vx_rwin 0x7, 0x7, 0x0, 0x3
# RELOC7:   0x00000010 65780000 01000000 00010000 00010000
# RELOC1:   0x00000010 65780000 01000000 40000000 00010000
# RELOC0:   0x00000010 65780000 01000000 20000000 00010000

## A relocatable link keeps the notes as they are.
# RUN: ld.lld -r w1.o w2.o -o w12.o
# RUN: llvm-readobj -x .note.vortex w12.o | FileCheck %s --check-prefix=REL
# REL:      0x00000010 65780000 02000000 40000000 40000000
# REL-NEXT: 0x00000020 07000000 0c000000 01000000 566f7274
# REL-NEXT: 0x00000030 65780000 02000000 60000000 00010000

## Version 2 notes (exact counts) merge by the most any kept section needs,
## at least 32: x39 named makes 40, x40 41. The output note is version 2.
# RUN: llvm-mc -filetype=obj -triple=riscv32 -mattr=+xvortex x39.s -o x39.o
# RUN: llvm-mc -filetype=obj -triple=riscv32 -mattr=+xvortex x40.s -o x40.o
# RUN: ld.lld -e 0 x39.o -o x39
# RUN: llvm-readobj -x .note.vortex x39 | FileCheck %s --check-prefix=X39
# RUN: ld.lld -e 0 x39.o x40.o -o x3940
# RUN: llvm-readobj -x .note.vortex x3940 | FileCheck %s --check-prefix=X40
# X39: 0x00000010 65780000 02000000 28000000 28000000
# X40: 0x00000010 65780000 02000000 29000000 29000000

## With a version 1 input the count is the most of either, never low.
# RUN: ld.lld -e 0 stale.o x40.o -o mixed
# RUN: llvm-readobj -x .note.vortex mixed | FileCheck %s --check-prefix=MIXED
# RUN: ld.lld -e 0 w1.o x40.o -o mixed2
# RUN: llvm-readobj -x .note.vortex mixed2 | FileCheck %s --check-prefix=MIXED2
# MIXED:  0x00000010 65780000 02000000 a0000000 a0000000
# MIXED2: 0x00000010 65780000 02000000 40000000 40000000

## A window write not from the compiler (`.insn`, as from inline asm) counts
## its whole window in the object's note, and the linker keeps it.
# RUN: llvm-mc -filetype=obj -triple=riscv32 -mattr=+xvortex insn.s -o insn.o
# RUN: ld.lld -e 0 insn.o -o insn
# RUN: llvm-readobj -x .note.vortex insn | FileCheck %s --check-prefix=INSN
# INSN: 0x00000010 65780000 02000000 60000000 60000000

## Each code section has its own note (SHF_LINK_ORDER): a section removed by
## --gc-sections takes its count with it ("built for" still counts every input
## note, as above).
# RUN: llvm-mc -filetype=obj -triple=riscv32 -mattr=+xvortex gcexact.s -o gcexact.o
# RUN: ld.lld -e _start gcexact.o --gc-sections -o gcexact
# RUN: llvm-readobj -x .note.vortex gcexact | FileCheck %s --check-prefix=GCEXACT
# RUN: ld.lld -e _start gcexact.o -o gcexact-all
# RUN: llvm-readobj -x .note.vortex gcexact-all | FileCheck %s --check-prefix=GCEXACT-ALL
# GCEXACT:     0x00000010 65780000 02000000 29000000 65000000
# GCEXACT-ALL: 0x00000010 65780000 02000000 65000000 65000000

## A version 2 note that undercounts the windows the linked code writes (a
## hand-written one) is overruled by the scan, 32 per window; one not linked
## to a section counts for every section of its file.
# RUN: llvm-mc -filetype=obj -triple=riscv32 stale2.s -o stale2.o
# RUN: ld.lld -e 0 stale2.o -o stale2
# RUN: llvm-readobj -x .note.vortex stale2 | FileCheck %s --check-prefix=STALE2
# RUN: llvm-mc -filetype=obj -triple=riscv32 unlinked.s -o unlinked.o
# RUN: ld.lld -e 0 unlinked.o -o unlinked
# RUN: llvm-readobj -x .note.vortex unlinked | FileCheck %s --check-prefix=UNLINKED
# STALE2:   0x00000010 65780000 02000000 60000000 60000000
# UNLINKED: 0x00000010 65780000 02000000 2c000000 2c000000

#--- x39.s
  .text
  addi x39, x0, 1

#--- x40.s
  .text
  addi x40, x0, 1

#--- insn.s
  .text
  .insn r 0x5b, 0, 1, x2, x0, x0
  addi x66, x0, 1

#--- gcexact.s
  .section .text.used,"ax",@progbits
  .globl _start
_start:
  addi x40, x0, 1
  ret
  .section .text.dead,"ax",@progbits
dead:
  addi x100, x0, 1
  ret

#--- stale2.s
## Window 2 as .insn without XVortex, and a version 2 note that says 33.
  .text
  .insn r 0x5b, 0, 1, x2, x0, x0
  .section .note.vortex,"",@note
  .p2align 2
  .word 7, 12, 1
  .asciz "Vortex"
  .p2align 2
  .word 2, 33, 33

#--- unlinked.s
## Window 1 as .insn without XVortex, and an unlinked version 2 note of 44:
## the window is within the count's, so the count stands.
  .text
  .insn r 0x5b, 0, 1, x1, x0, x0
  .section .note.vortex,"",@note
  .p2align 2
  .word 7, 12, 1
  .asciz "Vortex"
  .p2align 2
  .word 2, 44, 44

#--- w1.s
  .text
  vx_rwin 1, 0, 0, 0
  addi x40, x0, 1
  vx_rwin 0, 0, 0, 0

#--- w2.s
  .text
  vx_rpfx 2, 0, 0, 0
  addi x64, x0, 1

#--- plain.s
  .text
  add a0, a1, a2

#--- stale.s
## Window 4 as .insn without XVortex, and a note that says 32.
  .text
  .insn r 0x5b, 0, 1, x4, x0, x0
  .section .note.vortex,"",@note
  .p2align 2
  .word 7, 12, 1
  .asciz "Vortex"
  .p2align 2
  .word 1, 32, 32

#--- data.s
  .text
  nop
  .word 0x020001db  # vx_rwin 3, 0, 0, 0
  .byte 0x13
  .word 0x020003db  # vx_rwin 7, 0, 0, 0
  .byte 0x13

#--- gc.s
  .section .text._start,"ax",@progbits
  .globl _start
_start:
  c.nop
  .insn r 0x5b, 0, 1, x0, x2, x0
  ret
  .section .text.dead,"ax",@progbits
dead:
  .insn r 0x5b, 0, 2, x6, x0, x0

#--- gcnote.s
  .section .text.used,"ax",@progbits
  .globl _start
_start:
  vx_rwin 1, 0, 0, 0
  vx_rwin 0, 0, 0, 0
  ret
  .section .text.dead,"ax",@progbits
  .globl dead
dead:
  vx_rwin 7, 0, 0, 0
  vx_rwin 0, 0, 0, 0
  ret

#--- reloc7.s
  .text
  .globl _start
_start:
  .insn i 0x5b, 3, x7, x7, %lo(target)
  ret

#--- reloc1.s
  .text
  .globl _start
_start:
  .insn i 0x5b, 0, x1, x0, %lo(target)
  ret
