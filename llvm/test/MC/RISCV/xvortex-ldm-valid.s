# RUN: llvm-mc %s -triple=riscv32 -mattr=+xvortex -show-encoding \
# RUN:     | FileCheck -check-prefixes=CHECK-ASM,CHECK-ASM-AND-OBJ %s
# RUN: llvm-mc -filetype=obj -triple=riscv32 -mattr=+xvortex < %s \
# RUN:     | llvm-objdump --mattr=+xvortex --no-print-imm-hex -d - \
# RUN:     | FileCheck --check-prefix=CHECK-ASM-AND-OBJ %s

# custom-3: vx_ldm (I-type, funct3 0), vx_stm (S-type, funct3 2). The
# immediate is the fragment shape (bits 2..0) ORed with a byte offset.

# CHECK-ASM-AND-OBJ: vx_ldm a0, 0(t3)
# CHECK-ASM: encoding: [0x7b,0x05,0x0e,0x00]
vx_ldm a0, 0(t3)
# CHECK-ASM-AND-OBJ: vx_ldm s0, 36(a2)
# CHECK-ASM: encoding: [0x7b,0x04,0x46,0x02]
vx_ldm s0, 36(a2)
# CHECK-ASM-AND-OBJ: vx_ldm zero, -2043(t3)
# CHECK-ASM: encoding: [0x7b,0x00,0x5e,0x80]
vx_ldm zero, -2043(t3)
# CHECK-ASM-AND-OBJ: vx_stm a0, 0(a2)
# CHECK-ASM: encoding: [0x7b,0x20,0xa6,0x00]
vx_stm a0, 0(a2)
# CHECK-ASM-AND-OBJ: vx_stm s8, 2044(t3)
# CHECK-ASM: encoding: [0x7b,0x2e,0x8e,0x7f]
vx_stm s8, 2044(t3)
