# RUN: not llvm-mca -mtriple=riscv32 -mcpu=sifive-e76 -mattr=+f,+xvortextfu < %s 2>&1 | FileCheck %s
# RUN: not llvm-mca -mtriple=riscv64 -mcpu=rocket-rv64 -mattr=+f,+xvortextfu < %s 2>&1 | FileCheck %s
# RUN: not llvm-mca -mtriple=riscv64 -mcpu=sifive-p670 -mattr=+f,+xvortextfu < %s 2>&1 | FileCheck %s

# Only the Vortex models describe the TFU. On other cores its scheduling class
# says so, instead of being unresolved.

vx_rcp.s fa0, fa1

# CHECK: error: found an unsupported instruction in the input assembly sequence
# CHECK-NEXT: note: instruction: vx_rcp.s fa0, fa1
