# RUN: llvm-mc -triple=riscv32 -mattr=+zfinx,+xvortexldstwide -show-encoding %s \
# RUN:     | FileCheck --check-prefixes=CHECK-ASM,CHECK-ASM-AND-OBJ %s
# RUN: llvm-mc -triple=riscv32 -mattr=+zfinx,+xvortexldstwide -filetype=obj %s \
# RUN:     | llvm-objdump -d --mattr=+zfinx,+xvortexldstwide -M no-aliases \
# RUN:     --no-print-imm-hex - \
# RUN:     | FileCheck --check-prefix=CHECK-ASM-AND-OBJ %s
# RUN: not llvm-mc -triple=riscv32 -mattr=+zfinx,+xvortexldstwide \
# RUN:     --defsym=INVALID=1 %s 2>&1 | FileCheck --check-prefix=CHECK-ERR %s

# Zfinx forms of the wide accesses: the group is x registers from fd/fs2, an
# even register (.d) or a multiple of 4 (.q). The encodings are the F forms'.

# CHECK-ASM-AND-OBJ: vx_flw.d a2, 8(a0)
# CHECK-ASM: encoding: [0x7b,0x36,0x85,0x00]
vx_flw.d a2, 8(a0)
# CHECK-ASM-AND-OBJ: vx_flw.q t3, -16(sp)
# CHECK-ASM: encoding: [0x7b,0x4e,0x01,0xff]
vx_flw.q t3, -16(sp)
# CHECK-ASM-AND-OBJ: vx_fsw.d s0, 16(a1)
# CHECK-ASM: encoding: [0x7b,0xd8,0x85,0x00]
vx_fsw.d s0, 16(a1)
# CHECK-ASM-AND-OBJ: vx_fsw.q a2, 2032(a0)
# CHECK-ASM: encoding: [0x7b,0x68,0xc5,0x7e]
vx_fsw.q a2, 2032(a0)

.ifdef INVALID
vx_flw.d a1, 8(a0)
# CHECK-ERR: :[[@LINE-1]]:10: error: invalid operand for instruction
vx_flw.q a1, 0(a0)
# CHECK-ERR: :[[@LINE-1]]:10: error: invalid operand for instruction
vx_fsw.q a2, 8(a0)
# CHECK-ERR: :[[@LINE-1]]:14: error: immediate must be a multiple of 16 bytes in the range [-2048, 2032]
.endif
