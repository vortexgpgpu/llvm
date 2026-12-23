# RUN: llvm-mc %s -triple=riscv32 -mattr=+zfinx,+xvortextfu -show-encoding \
# RUN:     | FileCheck -check-prefixes=CHECK-ASM,CHECK-ASM-AND-OBJ %s
# RUN: llvm-mc %s -triple=riscv64 -mattr=+zdinx,+xvortextfu -show-encoding \
# RUN:     | FileCheck -check-prefixes=CHECK-ASM,CHECK-ASM-AND-OBJ %s
# RUN: llvm-mc -filetype=obj -triple=riscv32 -mattr=+zfinx,+xvortextfu < %s \
# RUN:     | llvm-objdump --mattr=+zfinx,+xvortextfu -M no-aliases -d - \
# RUN:     | FileCheck --check-prefix=CHECK-ASM-AND-OBJ %s
# RUN: llvm-mc -filetype=obj -triple=riscv64 -mattr=+zdinx,+xvortextfu < %s \
# RUN:     | llvm-objdump --mattr=+zdinx,+xvortextfu -M no-aliases -d - \
# RUN:     | FileCheck --check-prefix=CHECK-ASM-AND-OBJ %s
# RUN: not llvm-mc -triple=riscv32 -mattr=+zfinx,+xvortex < %s 2>&1 \
# RUN:     | FileCheck --check-prefix=CHECK-NOTFU %s
# RUN: not llvm-mc -triple=riscv32 -mattr=+zfinx,+xvortextfu -defsym=FREG=1 < %s 2>&1 \
# RUN:     | FileCheck --check-prefix=CHECK-FREG %s

# With Zfinx the TFU reads and writes x registers: the same encodings as with
# F, where the register fields name f registers.

# CHECK-ASM-AND-OBJ: vx_rcp.s a0, a1
# CHECK-ASM: encoding: [0x5b,0x85,0x05,0x00]
# CHECK-NOTFU: :[[@LINE+1]]:1: error: instruction requires the following: 'XVortexTFU' (Vortex Transcendental Function Unit)
vx_rcp.s a0, a1

# CHECK-ASM-AND-OBJ: vx_rsqrt.s zero, ra
# CHECK-ASM: encoding: [0x5b,0x80,0x10,0x00]
vx_rsqrt.s x0, x1

# CHECK-ASM-AND-OBJ: vx_ex2.s a0, a0
# CHECK-ASM: encoding: [0x5b,0x05,0x25,0x00]
vx_ex2.s a0, a0

# CHECK-ASM-AND-OBJ: vx_lg2.s t6, t5
# CHECK-ASM: encoding: [0xdb,0x0f,0x3f,0x00]
vx_lg2.s x31, x30

# CHECK-ASM-AND-OBJ: vx_sinpi.s s0, a5
# CHECK-ASM: encoding: [0x5b,0x84,0x47,0x00]
vx_sinpi.s s0, a5

# CHECK-ASM-AND-OBJ: vx_cospi.s a2, a3
# CHECK-ASM: encoding: [0x5b,0x86,0x56,0x00]
vx_cospi.s a2, a3

# CHECK-ASM-AND-OBJ: vx_tanh.s sp, s11
# CHECK-ASM: encoding: [0x5b,0x81,0x6d,0x00]
vx_tanh.s x2, x27

.ifdef FREG
# Without F there are no f registers: f operands select the F form.
vx_rcp.s fa0, fa1
# CHECK-FREG: :[[@LINE-1]]:1: error: instruction requires the following: 'F' (Single-Precision Floating-Point)
.endif
