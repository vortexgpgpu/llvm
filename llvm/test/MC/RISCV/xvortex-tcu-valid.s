# RUN: llvm-mc %s -triple=riscv32 -mattr=+zfinx,+xvortextcu -show-encoding \
# RUN:     | FileCheck -check-prefixes=CHECK-ASM,CHECK-ASM-AND-OBJ %s
# RUN: llvm-mc -filetype=obj -triple=riscv32 -mattr=+zfinx,+xvortextcu < %s \
# RUN:     | llvm-objdump --mattr=+zfinx,+xvortextcu -M no-aliases \
# RUN:         --no-print-imm-hex -d - \
# RUN:     | FileCheck --check-prefixes=CHECK-OBJ,CHECK-ASM-AND-OBJ %s

# CHECK-ASM-AND-OBJ: vx_tcu_ld 16, (a0), 8
# CHECK-ASM: encoding: [0x0b,0x28,0x85,0x04]
vx_tcu_ld 16, (a0), 8

# vx_wmma: the fields name the C/D, A and B groups in their windows. Without
# the window state the disassembler shows window 1.
# CHECK-ASM-AND-OBJ: vx_wmma x32, x42, x56, 2, 0
# CHECK-ASM: encoding: [0x0b,0x00,0x85,0x85]
vx_wmma x32, x42, x56, 2, 0

# CHECK-ASM-AND-OBJ: vx_wmma x36, x34, x60, 9, 1
# CHECK-ASM: encoding: [0x0b,0x02,0xc1,0xd3]
vx_wmma x36, x34, x60, 9, 1

# A window-0 C/D and B.
# CHECK-ASM: vx_wmma s0, x42, a2, 2, 0
# CHECK-ASM: encoding: [0x0b,0x04,0xc5,0x84]
# CHECK-OBJ: vx_wmma x40, x42, x44, 2, 0
vx_wmma x8, x42, x12, 2, 0

# vx_wgmma: rd names the accumulator group (aligned to its size: 8, 16 or 32
# registers), the input format and the flags follow (bit 0 sparse, in funct7;
# bits 2:1 size; bit 3 A in shared memory).
# CHECK-ASM-AND-OBJ: vx_wgmma x32, 1, 12
# CHECK-ASM: encoding: [0x0b,0x10,0xc0,0x82]
vx_wgmma x32, 1, 12

# CHECK-ASM-AND-OBJ: vx_wgmma x48, 16, 3
# CHECK-ASM: encoding: [0x0b,0x18,0x20,0xe0]
vx_wgmma x48, 16, 3

# custom-0 WGMMA and UMMA control instructions.

# CHECK-ASM-AND-OBJ: vx_wg_commit a2, a3
# CHECK-ASM: encoding: [0x0b,0x30,0xd6,0x04]
vx_wg_commit a2, a3

# CHECK-ASM-AND-OBJ: vx_wg_wait a2, a3
# CHECK-ASM: encoding: [0x0b,0x40,0xd6,0x04]
vx_wg_wait a2, a3

# CHECK-ASM-AND-OBJ: vx_tmem_alloc a0, a1
# CHECK-ASM: encoding: [0x0b,0xe5,0x05,0x0a]
vx_tmem_alloc a0, a1

# CHECK-ASM-AND-OBJ: vx_tmem_dealloc a0, a1
# CHECK-ASM: encoding: [0x0b,0x70,0xb5,0x0a]
vx_tmem_dealloc a0, a1

# CHECK-ASM-AND-OBJ: vx_tc_mma a3, a1, a2
# CHECK-ASM: encoding: [0x8b,0xc6,0xc5,0x0c]
vx_tc_mma a3, a1, a2

# CHECK-ASM-AND-OBJ: vx_tc_commit a0, a1
# CHECK-ASM: encoding: [0x0b,0x10,0xb5,0x0c]
vx_tc_commit a0, a1

# CHECK-ASM-AND-OBJ: vx_tc_cp a0, a1
# CHECK-ASM: encoding: [0x0b,0x20,0xb5,0x0c]
vx_tc_cp a0, a1

# TMEM transfers: rd names the first register of an aligned group of n (8, 16
# or 32) registers, in its window; rs2 holds n - 1. Without the window state
# the disassembler shows a window-0 register, and field 0, which names x0 only
# in window 0, as x32.
# CHECK-ASM: vx_tmem_ld x48, a0, 8
# CHECK-ASM: encoding: [0x0b,0x08,0x75,0x0a]
# CHECK-OBJ: vx_tmem_ld a6, a0, 8
vx_tmem_ld x48, a0, 8

# CHECK-ASM-AND-OBJ: vx_tmem_ld.f x32, t6, 16
# CHECK-ASM: encoding: [0x0b,0xc0,0xff,0x0a]
vx_tmem_ld.f x32, t6, 16

# CHECK-ASM: vx_tmem_st x64, a1, 32
# CHECK-ASM: encoding: [0x0b,0x90,0xf5,0x0b]
# CHECK-OBJ: vx_tmem_st x32, a1, 32
vx_tmem_st x64, a1, 32

# CHECK-ASM-AND-OBJ: vx_tmem_st.f s0, a2, 8
# CHECK-ASM: encoding: [0x0b,0x54,0x76,0x0a]
vx_tmem_st.f s0, a2, 8
