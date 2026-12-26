// RUN: %clang_cc1 -triple riscv32 -target-feature +xvortex -target-feature +zfinx \
// RUN:     -emit-llvm-only -verify %s

// The tensor-core builtins need XVortexTCU, the scalar ones (the WGMMA
// barriers, TMEM and tc.*) too: their instructions are the tensor core's.

typedef float f32x8 __attribute__((vector_size(32)));

void test(unsigned a, f32x8 v) {
  __builtin_riscv_vx_wg_commit(a, 1); // expected-error {{'__builtin_riscv_vx_wg_commit' needs target feature xvortextcu}}
  __builtin_riscv_vx_wg_wait(a, 1); // expected-error {{'__builtin_riscv_vx_wg_wait' needs target feature xvortextcu}}
  __builtin_riscv_vx_tmem_st_8(a, v, 0); // expected-error {{'__builtin_riscv_vx_tmem_st_8' needs target feature xvortextcu}}
  (void)__builtin_riscv_vx_tmem_alloc(32); // expected-error {{'__builtin_riscv_vx_tmem_alloc' needs target feature xvortextcu}}
  __builtin_riscv_vx_tmem_dealloc(a, 32); // expected-error {{'__builtin_riscv_vx_tmem_dealloc' needs target feature xvortextcu}}
  __builtin_riscv_vx_tc_mma(a, a, a); // expected-error {{'__builtin_riscv_vx_tc_mma' needs target feature xvortextcu}}
  __builtin_riscv_vx_tc_commit(a, 1); // expected-error {{'__builtin_riscv_vx_tc_commit' needs target feature xvortextcu}}
  __builtin_riscv_vx_tc_cp(a, a); // expected-error {{'__builtin_riscv_vx_tc_cp' needs target feature xvortextcu}}
}
