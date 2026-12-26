// RUN: %clang_cc1 -triple riscv32 -target-feature +xvortex \
// RUN:     -target-feature +xvortexldstwide -target-feature +zfinx \
// RUN:     -emit-llvm %s -o - | FileCheck %s
// RUN: %clang_cc1 -triple riscv32 -target-feature +xvortex \
// RUN:     -target-feature +xvortexldstwide -emit-llvm-only -verify=nozfinx \
// RUN:     -DERR %s

// Each wide load/store builtin is a call of llvm.riscv.vx.flw.wide/fsw.wide,
// overloaded on the group type.

typedef unsigned int u32x2 __attribute__((vector_size(8)));
typedef unsigned int u32x4 __attribute__((vector_size(16)));

#ifndef ERR
// CHECK-LABEL: @test_wide(
// CHECK: call <4 x i32> @llvm.riscv.vx.flw.wide.v4i32(ptr %{{.*}})
// CHECK: call <2 x i32> @llvm.riscv.vx.flw.wide.v2i32(ptr %{{.*}})
// CHECK: call void @llvm.riscv.vx.fsw.wide.v4i32(<4 x i32> %{{.*}}, ptr %{{.*}})
// CHECK: call void @llvm.riscv.vx.fsw.wide.v2i32(<2 x i32> %{{.*}}, ptr %{{.*}})
void test_wide(const void *s, void *d) {
  u32x4 q = __builtin_riscv_vx_flw_q(s);
  u32x2 p = __builtin_riscv_vx_flw_d(s);
  __builtin_riscv_vx_fsw_q(q, d);
  __builtin_riscv_vx_fsw_d(p, d);
}
#else
// The groups are x registers: the builtins need Zfinx.
#if __has_builtin(__builtin_riscv_vx_flw_q)
#error "__builtin_riscv_vx_flw_q without Zfinx"
#endif
u32x4 test_feature(const void *p) {
  return __builtin_riscv_vx_flw_q(p); // nozfinx-error {{'__builtin_riscv_vx_flw_q' needs target feature xvortexldstwide,zfinx,32bit}}
}
#endif
