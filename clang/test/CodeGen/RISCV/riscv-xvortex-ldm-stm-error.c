// RUN: %clang_cc1 -triple riscv32 -target-feature +xvortex -emit-llvm-only \
// RUN:     -verify %s
// RUN: %clang_cc1 -triple riscv64 -target-feature +xvortex -emit-llvm-only \
// RUN:     -verify=rv64 -DRV64 %s
// RUN: %clang_cc1 -triple riscv32 -emit-llvm-only -verify=novortex -DRV64 %s

// __has_builtin follows the target: the header selects the builtins by it.
#if defined(RV64) == __has_builtin(__builtin_riscv_vx_ldm8_j4)
#error "__has_builtin(__builtin_riscv_vx_ldm8_j4) does not follow the target"
#endif

// The matrix load/store immediate is a 12-bit signed one.

typedef unsigned int u32x4 __attribute__((vector_size(16)));
typedef unsigned int u32x8 __attribute__((vector_size(32)));

#ifndef RV64
u32x8 test(u32x4 g, int n) {
  u32x8 r = __builtin_riscv_vx_ldm8_j4(g, 2048); // expected-error {{argument value 2048 is outside the valid range [-2048, 2047]}}
  r += __builtin_riscv_vx_ldm8_j4(g, n); // expected-error {{argument to '__builtin_riscv_vx_ldm8_j4' must be a constant integer}}
  __builtin_riscv_vx_stm8_j4(r, g, -2049); // expected-error {{argument value -2049 is outside the valid range [-2048, 2047]}}
  return r;
}

#else
// The builtins are RV32 ones of the Vortex extension.
u32x8 test_feature(u32x4 g) {
  return __builtin_riscv_vx_ldm8_j4(g, 0); // rv64-error {{'__builtin_riscv_vx_ldm8_j4' needs target feature xvortex,32bit}} \
                                           // novortex-error {{'__builtin_riscv_vx_ldm8_j4' needs target feature xvortex,32bit}}
}
#endif
