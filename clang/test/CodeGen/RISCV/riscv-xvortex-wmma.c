// RUN: %clang_cc1 -triple riscv32 -target-feature +zfinx -target-feature +xvortextcu \
// RUN:     -emit-llvm %s -o - | FileCheck %s
// RUN: %clang_cc1 -triple riscv32 -target-feature +zfinx -target-feature +xvortex \
// RUN:     -DNO_TCU -fsyntax-only -verify %s

// The warp MMA builtins pass each fragment lane as a scalar of the
// llvm.riscv.vx.wmma* intrinsic and rebuild D from its results. Without
// xvortextcu the builtins do not exist (vx_tensor.h falls back to its asm).

typedef float frag8 __attribute__((ext_vector_type(8)));
typedef float frag4 __attribute__((ext_vector_type(4)));

#ifdef NO_TCU
#if __has_builtin(__builtin_riscv_vx_wmma8)
#error "wmma8 without xvortextcu"
#endif
// expected-no-diagnostics
#else
// CHECK-LABEL: @test_wmma8(
// CHECK: [[R:%.*]] = call { float, float, float, float, float, float, float, float } @llvm.riscv.vx.wmma8(float {{.*}}, i32 0, i32 2, i32 1)
// CHECK: extractvalue { float, float, float, float, float, float, float, float } [[R]], 7
frag8 test_wmma8(frag8 c, frag8 a, frag8 b) {
  return __builtin_riscv_vx_wmma8(c, a, b, 0, 2, 1);
}

// CHECK-LABEL: @test_wmma4(
// CHECK: call { float, float, float, float, float, float, float, float } @llvm.riscv.vx.wmma4(float {{.*}}, i32 0, i32 2, i32 0)
frag8 test_wmma4(frag8 c, frag8 a, frag4 b) {
  return __builtin_riscv_vx_wmma4(c, a, b, 0, 2, 0);
}

// CHECK-LABEL: @test_tcu_ld(
// CHECK: call void @llvm.riscv.vx.tcu.ld(ptr {{.*}}, i32 16, i32 8)
void test_tcu_ld(const void *p) { __builtin_riscv_vx_tcu_ld(p, 16, 8); }
#endif
