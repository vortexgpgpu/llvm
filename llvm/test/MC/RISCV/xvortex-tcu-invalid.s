# RUN: not llvm-mc -triple=riscv32 -mattr=+zfinx,+xvortextcu < %s 2>&1 \
# RUN:     | FileCheck %s --implicit-check-not=error:
# RUN: not llvm-mc -triple=riscv32 -mattr=+zfinx,+xvortex < %s 2>&1 \
# RUN:     | FileCheck %s --check-prefix=NOTCU

# NOTCU: :[[@LINE+1]]:1: error: instruction requires the following: 'XVortexTCU' (Vortex Tensor Core Unit){{$}}
vx_wmma x32, x42, x56, 2, 0
# NOTCU: :[[@LINE+1]]:1: error: instruction requires the following: 'XVortexTCU' (Vortex Tensor Core Unit){{$}}
vx_wgmma x32, 1, 12
# NOTCU: :[[@LINE+1]]:1: error: instruction requires the following: 'XVortexTCU' (Vortex Tensor Core Unit){{$}}
vx_tcu_ld 16, (a0), 8
# NOTCU: :[[@LINE+1]]:1: error: instruction requires the following: 'XVortexTCU' (Vortex Tensor Core Unit){{$}}
vx_wg_commit a2, a3
# NOTCU: :[[@LINE+1]]:1: error: instruction requires the following: 'XVortexTCU' (Vortex Tensor Core Unit){{$}}
vx_wg_wait a2, a3
# NOTCU: :[[@LINE+1]]:1: error: instruction requires the following: 'XVortexTCU' (Vortex Tensor Core Unit){{$}}
vx_tmem_alloc a0, a1
# NOTCU: :[[@LINE+1]]:1: error: instruction requires the following: 'XVortexTCU' (Vortex Tensor Core Unit){{$}}
vx_tmem_dealloc a0, a1
# NOTCU: :[[@LINE+1]]:1: error: instruction requires the following: 'XVortexTCU' (Vortex Tensor Core Unit){{$}}
vx_tc_mma a3, a1, a2
# NOTCU: :[[@LINE+1]]:1: error: instruction requires the following: 'XVortexTCU' (Vortex Tensor Core Unit){{$}}
vx_tc_commit a0, a1
# NOTCU: :[[@LINE+1]]:1: error: instruction requires the following: 'XVortexTCU' (Vortex Tensor Core Unit){{$}}
vx_tc_cp a0, a1
# NOTCU: :[[@LINE+1]]:1: error: instruction requires the following: 'XVortexTCU' (Vortex Tensor Core Unit){{$}}
vx_tmem_ld x48, a0, 8
# NOTCU: :[[@LINE+1]]:1: error: instruction requires the following: 'XVortexTCU' (Vortex Tensor Core Unit){{$}}
vx_tmem_st.f x48, a0, 8

# The fixed-register forms are gone: the fields are registers.
# CHECK: :[[@LINE+1]]:9: error: invalid operand for instruction
vx_wmma 0, 2, 0
# CHECK: :[[@LINE+1]]:10: error: invalid operand for instruction
vx_wgmma 0, 1, 28

# The groups keep the register banks of the fixed map: C/D and B start at
# 0 mod 4, A at 2 mod 4; none crosses a window or holds x0. A base only the
# half-size groups of XLEN 64 allow reports that it needs RV64.
# CHECK: :[[@LINE+1]]:9: error: invalid operand for instruction
vx_wmma x34, x42, x56, 2, 0
# CHECK: :[[@LINE+1]]:14: error: invalid operand for instruction
vx_wmma x32, x40, x56, 2, 0
# CHECK: :[[@LINE+1]]:19: error: invalid operand for instruction
vx_wmma x32, x42, x58, 2, 0
# CHECK: :[[@LINE+1]]:1: error: instruction requires the following: RV64I Base Instruction Set{{$}}
vx_wmma x32, x58, x56, 2, 0
# CHECK: :[[@LINE+1]]:1: error: instruction requires the following: RV64I Base Instruction Set{{$}}
vx_wmma x60, x42, x56, 2, 0
# CHECK: :[[@LINE+1]]:9: error: invalid operand for instruction
vx_wmma x0, x42, x56, 2, 0
# CHECK: :[[@LINE+1]]:19: error: invalid operand for instruction
vx_wmma x32, x42, x0, 2, 0
# CHECK: :[[@LINE+1]]:14: error: invalid operand for instruction
vx_wmma x32, x10, x56, 2, 0
# CHECK: :[[@LINE+1]]:24: error: immediate must be an integer in the range [0, 31]
vx_wmma x32, x42, x56, 32, 0

# A vx_wgmma accumulator is an aligned group of 8 or more (4 or more on RV64),
# never x0's.
# CHECK: :[[@LINE+1]]:1: error: instruction requires the following: RV64I Base Instruction Set{{$}}
vx_wgmma x36, 1, 12
# CHECK: :[[@LINE+1]]:10: error: invalid operand for instruction
vx_wgmma x0, 1, 12
# CHECK: :[[@LINE+1]]:18: error: immediate must be an integer in the range [0, 15]
vx_wgmma x32, 1, 16

# A TMEM transfer moves 8, 16 or 32 registers, from a multiple of that, never
# x0's.
# CHECK: :[[@LINE+1]]:21: error: operand must be 8, 16 or 32
vx_tmem_ld x48, a0, 4
# CHECK: :[[@LINE+1]]:21: error: operand must be 8, 16 or 32
vx_tmem_st x48, a0, 64
# CHECK: :[[@LINE+1]]:12: error: the register group must start at a multiple of 16
vx_tmem_ld x40, a0, 16
# CHECK: :[[@LINE+1]]:14: error: the register group must start at a multiple of 32
vx_tmem_ld.f x48, a0, 32
# CHECK: :[[@LINE+1]]:12: error: invalid operand for instruction
vx_tmem_st x0, a0, 8
# CHECK: :[[@LINE+1]]:1: error: too few operands for instruction
vx_tmem_ld x48, a0
