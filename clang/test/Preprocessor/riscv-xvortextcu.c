// RUN: %clang --target=riscv32 -march=rv32i_zfinx_xvortextcu -E -dM %s -o - \
// RUN:     | FileCheck %s --check-prefix=TCU
// RUN: not %clang --target=riscv32 -march=rv32if_xvortextcu -E -dM %s -o - 2>&1 \
// RUN:     | FileCheck %s --check-prefix=NOZFINX

// xvortextcu implies xvortex. The fragment lanes are x registers, so the
// tensor core needs Zfinx.
// TCU-DAG: #define __riscv_xvortex 1000000{{$}}
// TCU-DAG: #define __riscv_xvortextcu 1000000{{$}}
// NOZFINX: error: invalid arch name 'rv32if_xvortextcu', 'xvortextcu' requires 'zfinx' extension to also be specified
