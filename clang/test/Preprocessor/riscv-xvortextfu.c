// RUN: %clang --target=riscv32 -march=rv32if_xvortextfu -E -dM %s -o - \
// RUN:     | FileCheck %s --check-prefixes=TFU,TFU-F \
// RUN:         --implicit-check-not=__riscv_xvortextfurcp
// RUN: %clang --target=riscv64 -march=rv64id_xvortextfu -E -dM %s -o - \
// RUN:     | FileCheck %s --check-prefixes=TFU,TFU-F \
// RUN:         --implicit-check-not=__riscv_xvortextfurcp
// RUN: %clang --target=riscv32 -march=rv32i_zfinx_xvortextfu -E -dM %s -o - \
// RUN:     | FileCheck %s --check-prefixes=TFU,TFU-ZFINX \
// RUN:         --implicit-check-not=__riscv_xvortextfurcp --implicit-check-not="__riscv_f 2"
// RUN: %clang --target=riscv64 -march=rv64i_zdinx_xvortextfu -E -dM %s -o - \
// RUN:     | FileCheck %s --check-prefixes=TFU,TFU-ZFINX \
// RUN:         --implicit-check-not=__riscv_xvortextfurcp --implicit-check-not="__riscv_f 2"
// RUN: %clang --target=riscv32 -march=rv32if_xvortex -E -dM %s -o - \
// RUN:     | FileCheck %s --check-prefix=NONE \
// RUN:         --implicit-check-not=__riscv_xvortextfu
// RUN: not %clang --target=riscv32 -march=rv32i_xvortextfu -E -dM %s -o - 2>&1 \
// RUN:     | FileCheck %s --check-prefix=NOFP

// xvortextfu implies xvortex and carries all seven TFU functions: no separate
// reciprocal extension is defined. Its operands are f registers with F and x
// registers with Zfinx, so it needs one of the two and implies neither.
// TFU-DAG: #define __riscv_xvortex 1000000{{$}}
// TFU-DAG: #define __riscv_xvortextfu 1000000{{$}}
// TFU-F-DAG: #define __riscv_f 2002000{{$}}
// TFU-ZFINX-DAG: #define __riscv_zfinx 1000000{{$}}
// NONE: #define __riscv_xvortex 1000000{{$}}
// NOFP: error: invalid arch name 'rv32i_xvortextfu', 'xvortextfu' requires 'f' or 'zfinx' extension to also be specified
