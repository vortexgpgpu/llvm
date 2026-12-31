# RUN: not llvm-mc -triple=riscv64 -mattr=+zdinx,+xvortextcu < %s 2>&1 \
# RUN:     | FileCheck %s --implicit-check-not=error:

# The packed groups of XLEN 64 keep the register banks: C/D and B start at
# 0 mod 4, A at 2 mod 4 above x31; none crosses a window or holds x0.
# CHECK: :[[@LINE+1]]:9: error: invalid operand for instruction
vx_wmma x34, x34, x40, 1, 0
# CHECK: :[[@LINE+1]]:14: error: invalid operand for instruction
vx_wmma x60, x40, x40, 1, 0
# CHECK: :[[@LINE+1]]:19: error: invalid operand for instruction
vx_wmma x60, x34, x42, 1, 0
# CHECK: :[[@LINE+1]]:14: error: invalid operand for instruction
vx_wmma x60, x10, x40, 1, 0
# CHECK: :[[@LINE+1]]:14: error: invalid operand for instruction
vx_wmma x60, x62, x40, 1, 0
# CHECK: :[[@LINE+1]]:9: error: invalid operand for instruction
vx_wmma x0, x34, x40, 1, 0
# CHECK: :[[@LINE+1]]:19: error: invalid operand for instruction
vx_wmma x60, x34, x0, 1, 0

# A vx_wgmma accumulator is an aligned quad or more, never x0's.
# CHECK: :[[@LINE+1]]:10: error: invalid operand for instruction
vx_wgmma x34, 1, 0
# CHECK: :[[@LINE+1]]:10: error: invalid operand for instruction
vx_wgmma x0, 1, 0
