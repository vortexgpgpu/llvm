# RUN: rm -rf %t && split-file %s %t
# RUN: llvm-mc -triple=riscv32 -mattr=+xvortex -filetype=obj %t/regs.s -o %t/regs.o
# RUN: llvm-readobj -x .note.vortex %t/regs.o | FileCheck %s --check-prefix=W1
# RUN: llvm-mc -triple=riscv32 -mattr=+xvortex -riscv-vortex-max-regs=256 \
# RUN:   -filetype=obj %t/regs.s -o %t/regs256.o
# RUN: llvm-readobj -x .note.vortex %t/regs256.o | FileCheck %s --check-prefix=W1-256
# RUN: llvm-mc -triple=riscv64 -mattr=+xvortex -filetype=obj %t/regs.s -o %t/regs64.o
# RUN: llvm-readobj -x .note.vortex %t/regs64.o | FileCheck %s --check-prefix=W1
# RUN: llvm-mc -triple=riscv32 -mattr=+xvortex -filetype=obj %t/insn.s -o %t/insn.o
# RUN: llvm-readobj -x .note.vortex %t/insn.o | FileCheck %s --check-prefix=W5
# RUN: llvm-mc -triple=riscv32 -mattr=+xvortex -filetype=obj %t/word.s -o %t/word.o
# RUN: llvm-readobj -x .note.vortex %t/word.o | FileCheck %s --check-prefix=W2
# RUN: llvm-mc -triple=riscv32 -mattr=+xvortex -filetype=obj %t/bytes.s -o %t/bytes.o
# RUN: llvm-readobj -x .note.vortex %t/bytes.o | FileCheck %s --check-prefix=W2
# RUN: llvm-mc -triple=riscv32 -mattr=+xvortex -filetype=obj %t/align.s -o %t/align.o
# RUN: llvm-readobj -x .note.vortex %t/align.o | FileCheck %s --check-prefix=W2
# RUN: llvm-mc -triple=riscv32 -mattr=+xvortex -filetype=obj %t/reloc.s -o %t/reloc.o
# RUN: llvm-readobj -x .note.vortex %t/reloc.o | FileCheck %s --check-prefix=W7
# RUN: llvm-mc -triple=riscv32 -mattr=+xvortex -filetype=obj %t/rodata.s -o %t/rodata.o
# RUN: llvm-readelf -S %t/rodata.o | FileCheck %s --check-prefix=NONOTE
# RUN: llvm-mc -triple=riscv32 -mattr=+xvortex -filetype=obj %t/plain.s -o %t/plain.o
# RUN: llvm-readelf -S %t/plain.o | FileCheck %s --check-prefix=NONOTE
# RUN: llvm-mc -triple=riscv32 -filetype=obj %t/word.s -o %t/novortex.o
# RUN: llvm-readelf -S %t/novortex.o | FileCheck %s --check-prefix=NONOTE
# RUN: llvm-mc -triple=riscv32 -mattr=+xvortex -filetype=obj %t/fixup.s -o %t/fixup.o
# RUN: llvm-readobj -x .note.vortex %t/fixup.o | FileCheck %s --check-prefix=W7
# RUN: llvm-mc -triple=riscv32 -mattr=+xvortex -filetype=obj %t/fixup-other.s \
# RUN:   -o %t/fixup-other.o
# RUN: llvm-readobj -x .note.vortex %t/fixup-other.o | FileCheck %s --check-prefix=W1
# RUN: llvm-mc -triple=riscv32 -mattr=+xvortex -filetype=obj %t/maxregs.s -o %t/maxregs.o
# RUN: llvm-readobj -x .note.vortex %t/maxregs.o | FileCheck %s --check-prefix=W1-128
# RUN: llvm-mc -triple=riscv32 -mattr=+xvortex -riscv-vortex-max-regs=256 \
# RUN:   -filetype=obj %t/maxregs.s -o %t/maxregs256.o
# RUN: llvm-readobj -x .note.vortex %t/maxregs256.o | FileCheck %s --check-prefix=W1-256
# RUN: llvm-mc -triple=riscv32 -mattr=+xvortex %t/maxregs.s \
# RUN:   | FileCheck %s --check-prefix=MAXREGS-ASM
# RUN: not llvm-mc -triple=riscv32 -mattr=+xvortex %t/maxregs-bad.s 2>&1 \
# RUN:   | FileCheck %s --check-prefix=MAXREGS-BAD

# The assembler writes the .note.vortex note of an assembly source from what
# it assembles: the highest window any window write (vx_rwin, vx_rpfx, also
# as `.insn`) sets, or any register above x31 names, as 32 registers per
# window; and the registers built for (-riscv-vortex-max-regs, at least the
# registers named). Data in an executable section is scanned at every byte
# offset for a window write, and a value the linker fills in counts as the
# highest window, as does a custom-2 instruction with a field the linker fills
(the linker counts the linked word). `.vortex_max_regs`, which the compiler
writes into its assembly, records the registers built for. An object without
XVortex code has no note.

#                  "ex\0\0" version  named    built for
# W1:     0x00000010 65780000 01000000 40000000 40000000
# W1-256: 0x00000010 65780000 01000000 40000000 00010000
# W1-128: 0x00000010 65780000 01000000 40000000 80000000
# W2:     0x00000010 65780000 01000000 60000000 60000000
# W5:     0x00000010 65780000 01000000 c0000000 c0000000
# W7:     0x00000010 65780000 01000000 00010000 00010000

# NONOTE-NOT: .note.vortex

# MAXREGS-ASM: .vortex_max_regs 128
# MAXREGS-BAD: error: expected 32, 64, 128 or 256

#--- regs.s
  .text
  vx_rwin 1, 0, 0, 0
  addi x40, x0, 1
  vx_rwin 0, 0, 0, 0

#--- insn.s
# vx_rpfx with window 5 in the rs1 field, and the raw word of vx_rwin 4.
  .text
  .insn r 0x5b, 0, 2, x0, x5, x0
  add a0, a1, a2
  .insn 0x0200025b

#--- word.s
# vx_rwin 2, 0, 0, 0 as data.
  .text
  nop
  .word 0x0200015b
  nop

#--- bytes.s
# The same word in pieces, at an odd offset.
  .text
  nop
  .byte 0x13
  .byte 0x5b
  .byte 0x01
  .2byte 0x0200
  nop

#--- align.s
# The word completed by alignment padding.
  .text
  nop
  .byte 0x5b, 0x01, 0x00
  .balign 8, 0x02
  nop

#--- reloc.s
  .text
  nop
  .word foo

#--- rodata.s
  .text
  nop
  .section .rodata,"a",@progbits
  .word 0x0200015b

#--- plain.s
  .text
  add a0, a1, a2

#--- fixup.s
# A custom-2 word whose immediate (funct7 and rs2) the linker fills.
  .text
  .insn i 0x5b, 0, x1, x0, %lo(foo)

#--- fixup-other.s
# A fixup outside custom-2 does not count.
  .text
  vx_rwin 1, 0, 0, 0
  addi a0, a0, %lo(foo)

#--- maxregs.s
  .vortex_max_regs 128
  .text
  vx_rwin 1, 0, 0, 0

#--- maxregs-bad.s
  .vortex_max_regs 96
