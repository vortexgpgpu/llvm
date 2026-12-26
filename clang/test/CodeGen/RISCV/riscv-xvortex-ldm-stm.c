// RUN: %clang_cc1 -triple riscv32 -target-feature +xvortex -emit-llvm %s -o - \
// RUN:     | FileCheck %s

// Each matrix load/store builtin is a call of llvm.riscv.vx.ldm/stm,
// overloaded on the fragment and address group types.

typedef unsigned int u32x2 __attribute__((vector_size(8)));
typedef unsigned int u32x4 __attribute__((vector_size(16)));
typedef unsigned int u32x8 __attribute__((vector_size(32)));

// CHECK-LABEL: @test_ldm8_j4(
// CHECK: call <8 x i32> @llvm.riscv.vx.ldm.v8i32.v4i32(<4 x i32> %{{.*}}, i32 36)
u32x8 test_ldm8_j4(u32x4 g) { return __builtin_riscv_vx_ldm8_j4(g, 36); }

// CHECK-LABEL: @test_ldm8_j2(
// CHECK: call <8 x i32> @llvm.riscv.vx.ldm.v8i32.v2i32(<2 x i32> %{{.*}}, i32 5)
u32x8 test_ldm8_j2(u32x2 g) { return __builtin_riscv_vx_ldm8_j2(g, 5); }

// CHECK-LABEL: @test_ldm4_j4(
// CHECK: call <4 x i32> @llvm.riscv.vx.ldm.v4i32.v4i32(<4 x i32> %{{.*}}, i32 -2048)
u32x4 test_ldm4_j4(u32x4 g) { return __builtin_riscv_vx_ldm4_j4(g, -2048); }

// CHECK-LABEL: @test_ldm4_j2(
// CHECK: call <4 x i32> @llvm.riscv.vx.ldm.v4i32.v2i32(<2 x i32> %{{.*}}, i32 2047)
u32x4 test_ldm4_j2(u32x2 g) { return __builtin_riscv_vx_ldm4_j2(g, 2047); }

// CHECK-LABEL: @test_stm(
// CHECK: call void @llvm.riscv.vx.stm.v8i32.v4i32(<8 x i32> %{{.*}}, <4 x i32> %{{.*}}, i32 4)
// CHECK: call void @llvm.riscv.vx.stm.v8i32.v2i32(<8 x i32> %{{.*}}, <2 x i32> %{{.*}}, i32 4)
// CHECK: call void @llvm.riscv.vx.stm.v4i32.v4i32(<4 x i32> %{{.*}}, <4 x i32> %{{.*}}, i32 0)
// CHECK: call void @llvm.riscv.vx.stm.v4i32.v2i32(<4 x i32> %{{.*}}, <2 x i32> %{{.*}}, i32 0)
void test_stm(u32x8 v8, u32x4 v4, u32x4 g4, u32x2 g2) {
  __builtin_riscv_vx_stm8_j4(v8, g4, 4);
  __builtin_riscv_vx_stm8_j2(v8, g2, 4);
  __builtin_riscv_vx_stm4_j4(v4, g4, 0);
  __builtin_riscv_vx_stm4_j2(v4, g2, 0);
}
