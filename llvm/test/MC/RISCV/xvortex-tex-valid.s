# RUN: llvm-mc %s -triple=riscv32 -mattr=+xvortex -show-encoding \
# RUN:     | FileCheck -check-prefixes=CHECK-ASM,CHECK-ASM-AND-OBJ %s
# RUN: llvm-mc %s -triple=riscv64 -mattr=+xvortex -show-encoding \
# RUN:     | FileCheck -check-prefixes=CHECK-ASM,CHECK-ASM-AND-OBJ %s
# RUN: llvm-mc -filetype=obj -triple=riscv32 -mattr=+xvortex < %s \
# RUN:     | llvm-objdump --mattr=+xvortex -d - \
# RUN:     | FileCheck --check-prefixes=CHECK-ASM-AND-OBJ,CHECK-OBJ %s
# RUN: llvm-mc -filetype=obj -triple=riscv64 -mattr=+xvortex < %s \
# RUN:     | llvm-objdump --mattr=+xvortex -d - \
# RUN:     | FileCheck --check-prefixes=CHECK-ASM-AND-OBJ,CHECK-OBJ %s
# RUN: llvm-mc -filetype=obj -triple=riscv64 -mattr=+xvortex < %s \
# RUN:     | llvm-objdump -d - \
# RUN:     | FileCheck --check-prefix=CHECK-UNKNOWN %s
# RUN: not llvm-mc -triple=riscv64 < %s 2>&1 \
# RUN:     | FileCheck --check-prefix=CHECK-NOEXT %s

# vx_tex: custom-1 (0x2b), R4-type, funct3 5; funct2 names TEX stage 0 (.s0),
# stage 1 (.s1) or the warp's descriptor (.d). rd <- texel(rs1 = u, rs2 = v,
# rs3 = lod word). Each encoding equals ".insn r4 43, 5, funct2, ...".

# CHECK-ASM-AND-OBJ: vx_tex.s0 a0, a1, a2, a3
# CHECK-ASM: encoding: [0x2b,0xd5,0xc5,0x68]
# CHECK-UNKNOWN: 68c5d52b <unknown>
# CHECK-NOEXT: instruction requires the following: 'XVortex'
vx_tex.s0 a0, a1, a2, a3

# CHECK-ASM-AND-OBJ: vx_tex.s1 a0, a1, a2, a3
# CHECK-ASM: encoding: [0x2b,0xd5,0xc5,0x6a]
# CHECK-UNKNOWN: 6ac5d52b <unknown>
vx_tex.s1 a0, a1, a2, a3

# CHECK-ASM-AND-OBJ: vx_tex.d t1, s0, t6, s11
# CHECK-ASM: encoding: [0x2b,0x53,0xf4,0xdd]
# CHECK-UNKNOWN: ddf4532b <unknown>
vx_tex.d t1, s0, t6, s11

# The same encodings through .insn: the disassembler names them.
# CHECK-OBJ: vx_tex.d a0, a1, a2, a3
.insn r4 43, 5, 2, a0, a1, a2, a3
