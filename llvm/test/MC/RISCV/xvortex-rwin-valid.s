# RUN: llvm-mc %s -triple=riscv32 -mattr=+xvortex -show-encoding \
# RUN:   | FileCheck -check-prefixes=CHECK-ASM %s
# RUN: llvm-mc -filetype=obj -triple=riscv32 -mattr=+xvortex < %s \
# RUN:   | llvm-objdump -M no-aliases --mattr=+xvortex -d - \
# RUN:   | FileCheck -check-prefixes=CHECK-OBJ %s
# RUN: llvm-mc %s -triple=riscv32 -mattr=+xvortex,+c -show-encoding \
# RUN:   | FileCheck -check-prefixes=CHECK-C %s

# vx_rwin (custom-2, funct7 1) and vx_rpfx (funct7 2): the rd, rs1 and rs2
# windows in the low bits of their fields, rs3's in funct3.
# CHECK-ASM: vx_rwin 1, 2, 3, 4
# CHECK-ASM-SAME: encoding: [0xdb,0x40,0x31,0x02]
# CHECK-OBJ: vx_rwin 0x1, 0x2, 0x3, 0x4
vx_rwin 1, 2, 3, 4
# CHECK-ASM: vx_rpfx 7, 0, 1, 2
# CHECK-ASM-SAME: encoding: [0xdb,0x23,0x10,0x04]
# CHECK-OBJ: vx_rpfx 0x7, 0x0, 0x1, 0x2
vx_rpfx 7, 0, 1, 2
# CHECK-ASM: vx_rwin 0, 0, 0, 0
# CHECK-ASM-SAME: encoding: [0x5b,0x00,0x00,0x02]
vx_rwin 0, 0, 0, 0

# x32 and up are Vortex window registers: a 5-bit field holds the low bits.
# CHECK-ASM: add x40, x41, x42
# CHECK-ASM-SAME: encoding: [0x33,0x84,0xa4,0x00]
add x40, x41, x42

# They are compressed only where the expansion gives back the same registers
# (xvortex-rwin-compress.s): c.mv t0, x0 would be c.jr t0.
# CHECK-C: mv t0, x32
# CHECK-C-SAME: encoding: [0x93,0x02,0x00,0x00]
mv t0, x32
# CHECK-C: add x40, x40, x41
# CHECK-C-SAME: encoding: [0x26,0x94]
add x40, x40, x41
# CHECK-C: mv t0, t1
# CHECK-C-SAME: encoding: [0x9a,0x82]
mv t0, t1
