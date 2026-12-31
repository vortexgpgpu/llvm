# RUN: llvm-mc %s -triple=riscv64 -mattr=+zdinx,+xvortextcu -show-encoding \
# RUN:     | FileCheck -check-prefixes=CHECK-ASM,CHECK-ASM-AND-OBJ %s
# RUN: llvm-mc -filetype=obj -triple=riscv64 -mattr=+zdinx,+xvortextcu < %s \
# RUN:     | llvm-objdump --mattr=+zdinx,+xvortextcu -M no-aliases \
# RUN:         --no-print-imm-hex -d - \
# RUN:     | FileCheck --check-prefixes=CHECK-OBJ,CHECK-ASM-AND-OBJ %s

# XLEN 64 packs two fragment words per register, so the TCU groups have half
# the registers: C/D and B are quads at 0 mod 4, A a quad at 2 mod 4 above
# x31, a WGMMA accumulator an aligned quad or more. These bases include those
# of the unpacked groups. Without the window state the disassembler shows
# window 1.

# A packed C/D at a quad no octet starts at, and at the last quad of a window.
# CHECK-ASM-AND-OBJ: vx_wmma x36, x34, x40, 1, 0
# CHECK-ASM: encoding: [0x0b,0x02,0x81,0x82]
vx_wmma x36, x34, x40, 1, 0

# CHECK-ASM-AND-OBJ: vx_wmma x60, x34, x40, 1, 0
# CHECK-ASM: encoding: [0x0b,0x0e,0x81,0x82]
vx_wmma x60, x34, x40, 1, 0

# A window-0 C/D (t3 = x28) and A at 32W+26.
# CHECK-ASM: vx_wmma t3, x58, x44, 3, 1
# CHECK-ASM: encoding: [0x0b,0x0e,0xcd,0xc6]
# CHECK-OBJ: vx_wmma x60, x58, x44, 3, 1
vx_wmma t3, x58, x44, 3, 1

# A in another window at 32W+26 (x90), B at the last quad of its window.
# CHECK-ASM: vx_wmma x64, x90, x124, 0, 0
# CHECK-ASM: encoding: [0x0b,0x00,0xcd,0x81]
# CHECK-OBJ: vx_wmma x32, x58, x60, 0, 0
vx_wmma x64, x90, x124, 0, 0

# The bases of the unpacked groups stay valid.
# CHECK-ASM-AND-OBJ: vx_wmma x32, x42, x56, 2, 0
# CHECK-ASM: encoding: [0x0b,0x00,0x85,0x85]
vx_wmma x32, x42, x56, 2, 0

# A WGMMA accumulator at a quad (the SS4 and RS4P forms): no octet starts at
# x36 or at t3 (x28).
# CHECK-ASM-AND-OBJ: vx_wgmma x36, 1, 0
# CHECK-ASM: encoding: [0x0b,0x12,0x00,0x82]
vx_wgmma x36, 1, 0

# CHECK-ASM: vx_wgmma t3, 1, 8
# CHECK-ASM: encoding: [0x0b,0x1e,0x80,0x82]
# CHECK-OBJ: vx_wgmma x60, 1, 8
vx_wgmma t3, 1, 8

# CHECK-ASM-AND-OBJ: vx_wgmma x32, 1, 12
# CHECK-ASM: encoding: [0x0b,0x10,0xc0,0x82]
vx_wgmma x32, 1, 12
