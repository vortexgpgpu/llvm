# RUN: not llvm-mc -triple=riscv32 -mattr=+f,+xvortex < %s 2>&1 \
# RUN:     | FileCheck --check-prefixes=CHECK,CHECK-NOTFU %s \
# RUN:         --implicit-check-not=error:
# RUN: not llvm-mc -triple=riscv64 -mattr=+d,+xvortex < %s 2>&1 \
# RUN:     | FileCheck --check-prefixes=CHECK,CHECK-NOTFU %s \
# RUN:         --implicit-check-not=error:
# RUN: not llvm-mc -triple=riscv32 -mattr=+f,+xvortextfu < %s 2>&1 \
# RUN:     | FileCheck %s --implicit-check-not=error:
# RUN: not llvm-mc -triple=riscv64 -mattr=+d,+xvortextfu < %s 2>&1 \
# RUN:     | FileCheck %s --implicit-check-not=error:

# All seven need xvortextfu; xvortex alone does not define them.
vx_rcp.s fa0, fa1
# CHECK-NOTFU: :[[@LINE-1]]:1: error: instruction requires the following: 'XVortexTFU' (Vortex Transcendental Function Unit)
vx_rsqrt.s fa0, fa1
# CHECK-NOTFU: :[[@LINE-1]]:1: error: instruction requires the following: 'XVortexTFU' (Vortex Transcendental Function Unit)
vx_ex2.s fa0, fa1
# CHECK-NOTFU: :[[@LINE-1]]:1: error: instruction requires the following: 'XVortexTFU' (Vortex Transcendental Function Unit)
vx_lg2.s fa0, fa1
# CHECK-NOTFU: :[[@LINE-1]]:1: error: instruction requires the following: 'XVortexTFU' (Vortex Transcendental Function Unit)
vx_sinpi.s fa0, fa1
# CHECK-NOTFU: :[[@LINE-1]]:1: error: instruction requires the following: 'XVortexTFU' (Vortex Transcendental Function Unit)
vx_cospi.s fa0, fa1
# CHECK-NOTFU: :[[@LINE-1]]:1: error: instruction requires the following: 'XVortexTFU' (Vortex Transcendental Function Unit)
vx_tanh.s fa0, fa1
# CHECK-NOTFU: :[[@LINE-1]]:1: error: instruction requires the following: 'XVortexTFU' (Vortex Transcendental Function Unit)

# Operands: FP registers only, one source, no rounding mode.
vx_ex2.s a0, fa1
# CHECK: :[[@LINE-1]]:10: error: invalid operand for instruction
vx_lg2.s fa0, a1
# CHECK: :[[@LINE-1]]:15: error: invalid operand for instruction
vx_sinpi.s fa0, fa1, fa2
# CHECK: :[[@LINE-1]]:22: error: invalid operand for instruction
vx_tanh.s fa0, fa1, rne
# CHECK: :[[@LINE-1]]:21: error: invalid operand for instruction
vx_cospi.s fa0
# CHECK: :[[@LINE-1]]:1: error: too few operands for instruction
