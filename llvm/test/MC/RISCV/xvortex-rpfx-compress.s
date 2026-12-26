# RUN: llvm-mc %s -triple=riscv32 -mattr=+xvortex,+c -filetype=obj \
# RUN:   | llvm-objdump -d -M no-aliases --mattr=+xvortex,+c - \
# RUN:   | FileCheck %s --check-prefixes=CHECK,RV32
# RUN: llvm-mc %s -triple=riscv64 -mattr=+xvortex,+c -filetype=obj \
# RUN:   | llvm-objdump -d -M no-aliases --mattr=+xvortex,+c - \
# RUN:   | FileCheck %s --check-prefixes=CHECK,RV64

# A vx_rpfx windows the fields of the next instruction, and the hardware
# applies the windows to the fields of a compressed instruction's expansion.
# The instruction after a prefix with a nonzero window is therefore compressed
# only as one that names a window register (xvortex-rwin-compress.s): when the
# expansion is the instruction itself, field for field.

# `mv` would compress to c.mv, which expands to `add a0, x0, a2`: a2 would move
# from the rs1 field (window 1) to rs2 (window 0).
# CHECK:      0400805b vx_rpfx 0x0, 0x1, 0x0, 0x0
# CHECK-NEXT: 00060513 addi a0, a2, 0x0
vx_rpfx 0, 1, 0, 0
addi a0, x12, 0

# c.li and c.add expand to the instruction itself: compressed.
# CHECK-NEXT: 040000db vx_rpfx 0x1, 0x0, 0x0, 0x0
# CHECK-NEXT: 4f85     c.li t6, 0x1
vx_rpfx 1, 0, 0, 0
addi t6, x0, 1
# CHECK-NEXT: 0410005b vx_rpfx 0x0, 0x0, 0x1, 0x0
# CHECK-NEXT: 952e     c.add a0, a1
vx_rpfx 0, 0, 1, 0
add a0, a0, a1

# A prefix with every window 0 changes nothing, and an instruction after the
# prefixed one is not prefixed.
# CHECK-NEXT: 0400005b vx_rpfx 0x0, 0x0, 0x0, 0x0
# CHECK-NEXT: 8532     c.mv a0, a2
vx_rpfx 0, 0, 0, 0
addi a0, x12, 0
# CHECK-NEXT: 0400805b vx_rpfx 0x0, 0x1, 0x0, 0x0
# CHECK-NEXT: 00060513 addi a0, a2, 0x0
# CHECK-NEXT: 8532     c.mv a0, a2
vx_rpfx 0, 1, 0, 0
addi a0, x12, 0
addi a0, x12, 0

# A pseudo-instruction: the prefix applies to its first instruction.
# CHECK-NEXT: 0400805b vx_rpfx 0x0, 0x1, 0x0, 0x0
# CHECK-NEXT: 6549     c.lui a0, 0x12
# RV32-NEXT:  34550513 addi a0, a0, 0x345
# RV64-NEXT:  3455051b addiw a0, a0, 0x345
vx_rpfx 0, 1, 0, 0
li a0, 0x12345
