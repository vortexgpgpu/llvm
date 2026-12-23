// RUN: %clang_cc1 -triple riscv32 -target-feature +f -target-feature +xvortex \
// RUN:     -emit-llvm-only -verify=notfu %s
// RUN: %clang_cc1 -triple riscv32 -target-feature +f -target-feature +xvortextfu \
// RUN:     -emit-llvm-only -verify=tfu %s

// The TFU builtins need xvortextfu. The calls share one function because code
// generation stops at the first function with an error.
// tfu-no-diagnostics

float test(float x) {
  float r = 0.0f;
  r += __builtin_riscv_vx_tfu_rcpf(x); // notfu-error {{'__builtin_riscv_vx_tfu_rcpf' needs target feature xvortextfu}}
  r += __builtin_riscv_vx_tfu_rsqrtf(x); // notfu-error {{'__builtin_riscv_vx_tfu_rsqrtf' needs target feature xvortextfu}}
  r += __builtin_riscv_vx_tfu_ex2f(x); // notfu-error {{'__builtin_riscv_vx_tfu_ex2f' needs target feature xvortextfu}}
  r += __builtin_riscv_vx_tfu_lg2f(x); // notfu-error {{'__builtin_riscv_vx_tfu_lg2f' needs target feature xvortextfu}}
  r += __builtin_riscv_vx_tfu_sinpif(x); // notfu-error {{'__builtin_riscv_vx_tfu_sinpif' needs target feature xvortextfu}}
  r += __builtin_riscv_vx_tfu_cospif(x); // notfu-error {{'__builtin_riscv_vx_tfu_cospif' needs target feature xvortextfu}}
  r += __builtin_riscv_vx_tfu_tanhf(x); // notfu-error {{'__builtin_riscv_vx_tfu_tanhf' needs target feature xvortextfu}}
  return r;
}
