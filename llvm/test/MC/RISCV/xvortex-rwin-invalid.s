# RUN: not llvm-mc -triple=riscv32 < %s 2>&1 | FileCheck %s --check-prefix=NOVX
# RUN: not llvm-mc -triple=riscv32 -mattr=+xvortex < %s 2>&1 \
# RUN:   | FileCheck %s --check-prefix=VX

# Without XVortex there are no window writes and only 32 x registers.
# NOVX: :[[@LINE+1]]:1: error: instruction requires the following: 'XVortex' (Vortex ISA Extension){{$}}
vx_rwin 1, 0, 0, 0
# NOVX: :[[@LINE+1]]:1: error: instruction requires the following: 'XVortex' (Vortex ISA Extension){{$}}
vx_rpfx 1, 0, 0, 0
# NOVX: :[[@LINE+1]]:5: error: invalid operand for instruction
add x40, x41, x42
# NOVX: :[[@LINE+1]]:5: error: invalid operand for instruction
add x255, s0, s0

# A window is 3 bits.
# VX: :[[@LINE+1]]:9: error: immediate must be an integer in the range [0, 7]
vx_rwin 8, 0, 0, 0
# VX: :[[@LINE+1]]:12: error: immediate must be an integer in the range [0, 7]
vx_rpfx 0, 9, 0, 0
# VX: :[[@LINE+1]]:5: error: invalid operand for instruction
add x256, s0, s0
