// RUN: %clang_cc1 -triple riscv64 -target-feature +xvortex -emit-llvm %s -o - \
// RUN:     | FileCheck %s
// RUN: %clang_cc1 -triple riscv64 -target-feature +xvortex -emit-llvm-only \
// RUN:     -verify=rv64 -DERRORS %s
// RUN: %clang_cc1 -triple riscv32 -target-feature +xvortex -emit-llvm-only \
// RUN:     -verify=rv32 -DRV32 %s

// On RV64 a fragment register holds two 32-bit fragment words: the matrix
// load/store builtins take 64-bit fragment and address lanes and call
// llvm.riscv.vx.ldm/stm on i64 groups.

typedef __UINT64_TYPE__ u64;
typedef u64 u64x2 __attribute__((vector_size(16)));
typedef u64 u64x4 __attribute__((vector_size(32)));
typedef u64 u64x8 __attribute__((vector_size(64)));

#if defined(RV32)
u64x4 test_feature(u64x2 g) {
  return __builtin_riscv_vx_ldm4p_j2(g, 0); // rv32-error {{'__builtin_riscv_vx_ldm4p_j2' needs target feature xvortex,64bit}}
}
#elif defined(ERRORS)
u64x4 test_range(u64x4 g, int n) {
  u64x4 r = __builtin_riscv_vx_ldm4p_j4(g, 2048); // rv64-error {{argument value 2048 is outside the valid range [-2048, 2047]}}
  r += __builtin_riscv_vx_ldm4p_j4(g, n); // rv64-error {{argument to '__builtin_riscv_vx_ldm4p_j4' must be a constant integer}}
  __builtin_riscv_vx_stm4p_j4(r, g, -2049); // rv64-error {{argument value -2049 is outside the valid range [-2048, 2047]}}
  return r;
}
#else
// CHECK-LABEL: @test_ldm2p_j2(
// CHECK: call <2 x i64> @llvm.riscv.vx.ldm.v2i64.v2i64(<2 x i64> %{{.*}}, i32 2)
u64x2 test_ldm2p_j2(u64x2 g) { return __builtin_riscv_vx_ldm2p_j2(g, 2); }

// CHECK-LABEL: @test_ldm2p_j4(
// CHECK: call <2 x i64> @llvm.riscv.vx.ldm.v2i64.v4i64(<4 x i64> %{{.*}}, i32 2)
u64x2 test_ldm2p_j4(u64x4 g) { return __builtin_riscv_vx_ldm2p_j4(g, 2); }

// CHECK-LABEL: @test_ldm4p_j2(
// CHECK: call <4 x i64> @llvm.riscv.vx.ldm.v4i64.v2i64(<2 x i64> %{{.*}}, i32 4)
u64x4 test_ldm4p_j2(u64x2 g) { return __builtin_riscv_vx_ldm4p_j2(g, 4); }

// CHECK-LABEL: @test_ldm4p_j4(
// CHECK: call <4 x i64> @llvm.riscv.vx.ldm.v4i64.v4i64(<4 x i64> %{{.*}}, i32 -2048)
u64x4 test_ldm4p_j4(u64x4 g) { return __builtin_riscv_vx_ldm4p_j4(g, -2048); }

// CHECK-LABEL: @test_ldm8p_j2(
// CHECK: call <8 x i64> @llvm.riscv.vx.ldm.v8i64.v2i64(<2 x i64> %{{.*}}, i32 5)
u64x8 test_ldm8p_j2(u64x2 g) { return __builtin_riscv_vx_ldm8p_j2(g, 5); }

// CHECK-LABEL: @test_ldm8p_j4(
// CHECK: call <8 x i64> @llvm.riscv.vx.ldm.v8i64.v4i64(<4 x i64> %{{.*}}, i32 2047)
u64x8 test_ldm8p_j4(u64x4 g) { return __builtin_riscv_vx_ldm8p_j4(g, 2047); }

// CHECK-LABEL: @test_stm(
// CHECK: call void @llvm.riscv.vx.stm.v2i64.v2i64(<2 x i64> %{{.*}}, <2 x i64> %{{.*}}, i32 2)
// CHECK: call void @llvm.riscv.vx.stm.v2i64.v4i64(<2 x i64> %{{.*}}, <4 x i64> %{{.*}}, i32 2)
// CHECK: call void @llvm.riscv.vx.stm.v4i64.v2i64(<4 x i64> %{{.*}}, <2 x i64> %{{.*}}, i32 4)
// CHECK: call void @llvm.riscv.vx.stm.v4i64.v4i64(<4 x i64> %{{.*}}, <4 x i64> %{{.*}}, i32 0)
// CHECK: call void @llvm.riscv.vx.stm.v8i64.v2i64(<8 x i64> %{{.*}}, <2 x i64> %{{.*}}, i32 5)
// CHECK: call void @llvm.riscv.vx.stm.v8i64.v4i64(<8 x i64> %{{.*}}, <4 x i64> %{{.*}}, i32 -8)
void test_stm(u64x4 v, u64x8 w, u64x2 g2, u64x4 g4) {
  __builtin_riscv_vx_stm2p_j2(g2, g2, 2);
  __builtin_riscv_vx_stm2p_j4(g2, g4, 2);
  __builtin_riscv_vx_stm4p_j2(v, g2, 4);
  __builtin_riscv_vx_stm4p_j4(v, g4, 0);
  __builtin_riscv_vx_stm8p_j2(w, g2, 5);
  __builtin_riscv_vx_stm8p_j4(w, g4, -8);
}
#endif
