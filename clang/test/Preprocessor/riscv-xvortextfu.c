// RUN: %clang --target=riscv32 -march=rv32i_xvortextfu -E -dM %s -o - \
// RUN:     | FileCheck %s --check-prefix=TFU \
// RUN:         --implicit-check-not=__riscv_xvortextfurcp
// RUN: %clang --target=riscv64 -march=rv64i_xvortextfu -E -dM %s -o - \
// RUN:     | FileCheck %s --check-prefix=TFU \
// RUN:         --implicit-check-not=__riscv_xvortextfurcp
// RUN: %clang --target=riscv32 -march=rv32if_xvortex -E -dM %s -o - \
// RUN:     | FileCheck %s --check-prefix=NONE \
// RUN:         --implicit-check-not=__riscv_xvortextfu

// xvortextfu implies xvortex and F, and carries all seven TFU functions: no
// separate reciprocal extension is defined.
// TFU-DAG: #define __riscv_f 2002000{{$}}
// TFU-DAG: #define __riscv_xvortex 1000000{{$}}
// TFU-DAG: #define __riscv_xvortextfu 1000000{{$}}
// NONE: #define __riscv_xvortex 1000000{{$}}
