# RUN: llvm-mc %s -triple=riscv32 -mattr=+xvortex,+c -filetype=obj \
# RUN:   | llvm-objdump -d -M no-aliases --mattr=+xvortex,+c - \
# RUN:   | FileCheck %s
# RUN: llvm-mc %s -triple=riscv64 -mattr=+xvortex,+c -filetype=obj \
# RUN:   | llvm-objdump -d -M no-aliases --mattr=+xvortex,+c - \
# RUN:   | FileCheck %s

# The hardware expands a compressed instruction from its 16 bits and applies
# the register windows to the fields of the expansion. An instruction that
# names a window register is compressed only when that expansion is the
# instruction itself, each register in its own field, and the low 5 bits of
# each register still select that compressed instruction. The disassembler
# shows the window-zero registers of the encoding (s0 for x40, s1 for x41).

# Compressed:
# CHECK:      9426 c.add s0, s1
add x40, x40, x41
# CHECK-NEXT: 0405 c.addi s0, 0x1
addi x40, x40, 1
# CHECK-NEXT: 6405 c.lui s0, 0x1
lui x40, 1
# CHECK-NEXT: 4402 c.lwsp s0, 0x0(sp)
lw x40, 0(sp)
# CHECK-NEXT: 8402 c.jr s0
jr x40
# c.mv expands to `add rd, x0, rs2`.
# CHECK-NEXT: 842e c.mv s0, a1
add x40, x0, a1

# Not compressed:
# c.mv from `mv` (`addi rd, rs, 0`) would expand to `add rd, x0, rs`: rs
# would move from the rs1 field to rs2, under another window.
# CHECK-NEXT: 00058413 addi s0, a1, 0x0
mv x40, a1
# CHECK-NEXT: 00048413 addi s0, s1, 0x0
mv x40, x41
# x32 is field 0: `c.mv t0, x0` is `c.jr t0`.
# CHECK-NEXT: 00000293 addi t0, zero, 0x0
mv t0, x32
# CHECK-NEXT: 00058433 add s0, a1, zero
add x40, a1, x0
# The compressor would commute it to `c.add a2, x53`, which expands to
# `add a2, a2, x53`: a2 would take the rs1 window of x53, and x53 the rs2
# window of a2.
# CHECK-NEXT: 00ca8633 add a2, s5, a2
add a2, x53, a2
# Field 0: `c.addi x0` is a hint, `c.lwsp x0` reserved.
# CHECK-NEXT: 00100013 addi zero, zero, 0x1
addi x32, x32, 1
# CHECK-NEXT: 00012003 lw zero, 0x0(sp)
lw x64, 0(sp)
# Field 2: `c.lui x2` is `c.addi16sp`.
# CHECK-NEXT: 00001137 lui sp, 0x1
lui x34, 1
# The 3-bit forms take x8..x15 only.
# CHECK-NEXT: 0004a403 lw s0, 0x0(s1)
lw x40, 0(x41)
# A symbol operand keeps the 32-bit form, as the size estimate assumes.
# CHECK-NEXT: 00040413 addi s0, s0, 0x0
addi x40, x40, %lo(sym)
