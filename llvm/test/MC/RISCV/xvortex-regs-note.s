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
# RUN: llvm-mc -triple=riscv32 -mattr=+xvortex -filetype=obj %t/maxregs40.s \
# RUN:   -o %t/maxregs40.o
# RUN: llvm-readobj -x .note.vortex %t/maxregs40.o | FileCheck %s --check-prefix=M40
# RUN: llvm-mc -triple=riscv32 -mattr=+xvortex -riscv-vortex-max-regs=44 \
# RUN:   -filetype=obj %t/plain.s -o %t/plain44.o
# RUN: llvm-readobj -x .note.vortex %t/plain44.o | FileCheck %s --check-prefix=M44
# RUN: not llvm-mc -triple=riscv32 -mattr=+xvortex -riscv-vortex-max-regs=42 \
# RUN:   -filetype=obj %t/plain.s -o /dev/null 2>&1 \
# RUN:   | FileCheck %s --check-prefix=OPT-BAD
# RUN: llvm-mc -triple=riscv32 -mattr=+xvortex -filetype=obj %t/named.s -o %t/named.o
# RUN: llvm-readobj -x .note.vortex %t/named.o | FileCheck %s --check-prefix=NAMED
# RUN: llvm-mc -triple=riscv32 -mattr=+xvortex,+zfinx,+xvortextcu -filetype=obj \
# RUN:   %t/tmem.s -o %t/tmem.o
# RUN: llvm-readobj -x .note.vortex %t/tmem.o | FileCheck %s --check-prefix=TMEM
# RUN: llvm-mc -triple=riscv32 -mattr=+xvortex,+zfinx,+xvortextcu -filetype=obj \
# RUN:   %t/wgmma.s -o %t/wgmma.o
# RUN: llvm-readobj -x .note.vortex %t/wgmma.o | FileCheck %s --check-prefix=WGMMA
# RUN: llvm-mc -triple=riscv32 -mattr=+xvortex,+zfinx,+xvortextcu -filetype=obj \
# RUN:   %t/wgmma-rs.s -o %t/wgmma-rs.o
# RUN: llvm-readobj -x .note.vortex %t/wgmma-rs.o | FileCheck %s --check-prefix=WGMMA-RS
# RUN: llvm-mc -triple=riscv32 -mattr=+xvortex -filetype=obj %t/sections.s \
# RUN:   -o %t/sections.o
# RUN: llvm-readelf -S -g %t/sections.o | FileCheck %s --check-prefix=SECTIONS
# RUN: llvm-readobj -x 6 -x 7 -x 8 %t/sections.o | FileCheck %s --check-prefix=SECTIONS-X

# The assembler writes the .note.vortex note (version 2) of an assembly
# source from what it assembles: the registers named, the highest register
# any instruction names plus one (at least 32), and 32 registers per window
# for the highest window any window write (vx_rwin, vx_rpfx, also as `.insn`)
# sets, as the assembler cannot see which registers of the window the code
# reaches; and the registers built for (-riscv-vortex-max-regs or
# .vortex_max_regs, a multiple of 4 from 32 to 256, at least the registers
# named). A tensor-core group operation names its group by its first
# register: a TMEM transfer counts its n registers, a WGMMA the whole window
# of its accumulator and x56..x59 for an A fragment in registers. Each
# executable section with XVortex code has its own note, linked to it
# (SHF_LINK_ORDER) and in its group, so that the linker counts only the code
# it keeps. Data in an executable section is scanned at every byte
# offset for a window write, and a value the linker fills in counts as the
# highest window, as does a custom-2 instruction with a field the linker fills
(the linker counts the linked word). `.vortex_max_regs`, which the compiler
writes into its assembly, records the registers built for. An object without
XVortex code has no note.

#                  "ex\0\0" version  named    built for
# W1:     0x00000010 65780000 02000000 40000000 40000000
# W1-256: 0x00000010 65780000 02000000 40000000 00010000
# W1-128: 0x00000010 65780000 02000000 40000000 80000000
# W2:     0x00000010 65780000 02000000 60000000 60000000
# W5:     0x00000010 65780000 02000000 c0000000 c0000000
# A section with a value the linker fills (that may be a window write) has a
# version 1 note: the linker counts its linked windows.
# W7:     0x00000010 65780000 01000000 00010000 00010000

# NONOTE-NOT: .note.vortex

# MAXREGS-ASM: .vortex_max_regs 128
# MAXREGS-BAD: error: expected a multiple of 4 from 32 to 256
# MAXREGS-BAD: error: expected a multiple of 4 from 32 to 256
# MAXREGS-BAD: error: expected a multiple of 4 from 32 to 256
# OPT-BAD: -riscv-vortex-max-regs must be a multiple of 4 from 32 to 256

# M40:      0x00000010 65780000 02000000 40000000 40000000
# M44:      0x00000010 65780000 02000000 20000000 2c000000
# x40 named without a window write: 41.
# NAMED:    0x00000010 65780000 02000000 29000000 29000000
# vx_tmem_ld x48, a0, 8 reaches x48..x55, vx_tmem_st x64, a0, 16 x64..x79.
# TMEM:     0x00000010 65780000 02000000 50000000 50000000
# vx_wgmma x64, 1, 12: 32 registers (flags bits 2:1 = 2), A in shared
# memory: x64..x95. vx_wgmma x40, 1, 14: the reserved size code counts 32,
# x40..x71.
# WGMMA:    0x00000010 65780000 02000000 60000000 60000000
# vx_wgmma x32, 1, 3: 16 registers, x32..x47, and A in registers, x56..x59.
# WGMMA-RS: 0x00000010 65780000 02000000 3c000000 3c000000

# SECTIONS:      [ 2] .text             PROGBITS
# SECTIONS-NEXT: [ 3] .text.a           PROGBITS
# SECTIONS-NEXT: [ 4] .group            GROUP
# SECTIONS-NEXT: [ 5] .text.f           PROGBITS {{.*}} AXG
# SECTIONS-NEXT: [ 6] .note.vortex      NOTE     {{.*}}   L  2
# SECTIONS-NEXT: [ 7] .note.vortex      NOTE     {{.*}}   L  3
# SECTIONS-NEXT: [ 8] .note.vortex      NOTE     {{.*}}  LG  5
# SECTIONS:      COMDAT group section [ 4] `.group' [f] contains 2 sections:
# SECTIONS-NEXT:    [Index]    Name
# SECTIONS-NEXT:    [ 5]   .text.f
# SECTIONS-NEXT:    [ 8]   .note.vortex
# SECTIONS-X: 0x00000010 65780000 02000000 21000000 21000000
# SECTIONS-X: 0x00000010 65780000 02000000 40000000 40000000
# SECTIONS-X: 0x00000010 65780000 02000000 60000000 60000000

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
  .vortex_max_regs 42
  .vortex_max_regs 28
  .vortex_max_regs 260

#--- maxregs40.s
  .vortex_max_regs 40
  .text
  vx_rwin 1, 0, 0, 0

#--- named.s
  .text
  addi x40, x0, 1

#--- tmem.s
  .text
  vx_tmem_ld x48, a0, 8
  vx_tmem_st x64, a0, 16

#--- wgmma.s
  .text
  vx_wgmma x64, 1, 12
  vx_wgmma x40, 1, 14

#--- wgmma-rs.s
  .text
  vx_wgmma x32, 1, 3

#--- sections.s
## One note per code section: x32 named in .text, window 1 in .text.a,
## window 2 in the COMDAT .text.f.
  .text
  addi x32, x0, 1
  .section .text.a,"ax",@progbits
  vx_rwin 1, 0, 0, 0
  .section .text.f,"axG",@progbits,f,comdat
  vx_rwin 2, 0, 0, 0
