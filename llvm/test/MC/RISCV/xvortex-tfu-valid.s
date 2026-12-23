# RUN: llvm-mc %s -triple=riscv32 -mattr=+f,+xvortextfu -show-encoding \
# RUN:     | FileCheck -check-prefixes=CHECK-ASM,CHECK-ASM-AND-OBJ %s
# RUN: llvm-mc %s -triple=riscv64 -mattr=+d,+xvortextfu -show-encoding \
# RUN:     | FileCheck -check-prefixes=CHECK-ASM,CHECK-ASM-AND-OBJ %s
# RUN: llvm-mc -filetype=obj -triple=riscv32 -mattr=+f,+xvortextfu < %s \
# RUN:     | llvm-objdump --mattr=+f,+xvortextfu -d - \
# RUN:     | FileCheck --check-prefix=CHECK-ASM-AND-OBJ %s
# RUN: llvm-mc -filetype=obj -triple=riscv64 -mattr=+d,+xvortextfu < %s \
# RUN:     | llvm-objdump --mattr=+d,+xvortextfu -d - \
# RUN:     | FileCheck --check-prefix=CHECK-ASM-AND-OBJ %s
# RUN: llvm-mc -filetype=obj -triple=riscv32 -mattr=+f,+xvortextfu < %s \
# RUN:     | llvm-objdump --mattr=+f,+xvortex -d - \
# RUN:     | FileCheck --check-prefix=CHECK-UNKNOWN %s

# custom-2, R-type, funct7 0, funct3 0: fd <- fn(fs1), with the function in
# the rs2 field. xvortextfu defines fn 0 to 6.

# CHECK-ASM-AND-OBJ: vx_rcp.s fa0, fa1
# CHECK-ASM: encoding: [0x5b,0x85,0x05,0x00]
# CHECK-UNKNOWN: 0005855b <unknown>
vx_rcp.s fa0, fa1

# CHECK-ASM-AND-OBJ: vx_rsqrt.s ft0, ft1
# CHECK-ASM: encoding: [0x5b,0x80,0x10,0x00]
# CHECK-UNKNOWN: 0010805b <unknown>
vx_rsqrt.s f0, f1

# CHECK-ASM-AND-OBJ: vx_ex2.s fa0, fa0
# CHECK-ASM: encoding: [0x5b,0x05,0x25,0x00]
# CHECK-UNKNOWN: 0025055b <unknown>
vx_ex2.s fa0, fa0

# CHECK-ASM-AND-OBJ: vx_lg2.s ft11, ft10
# CHECK-ASM: encoding: [0xdb,0x0f,0x3f,0x00]
# CHECK-UNKNOWN: 003f0fdb <unknown>
vx_lg2.s f31, f30

# CHECK-ASM-AND-OBJ: vx_sinpi.s fs0, fa5
# CHECK-ASM: encoding: [0x5b,0x84,0x47,0x00]
# CHECK-UNKNOWN: 0047845b <unknown>
vx_sinpi.s fs0, fa5

# CHECK-ASM-AND-OBJ: vx_cospi.s fa2, fa3
# CHECK-ASM: encoding: [0x5b,0x86,0x56,0x00]
# CHECK-UNKNOWN: 0056865b <unknown>
vx_cospi.s fa2, fa3

# CHECK-ASM-AND-OBJ: vx_tanh.s ft2, fs11
# CHECK-ASM: encoding: [0x5b,0x81,0x6d,0x00]
# CHECK-UNKNOWN: 006d815b <unknown>
vx_tanh.s ft2, fs11
