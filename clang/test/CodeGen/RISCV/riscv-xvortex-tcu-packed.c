// RUN: %clang_cc1 -triple riscv64 -target-feature +xvortex -target-feature +zdinx \
// RUN:     -target-feature +xvortextcu -emit-llvm %s -o - | FileCheck %s
// RUN: not %clang_cc1 -triple riscv32 -target-feature +xvortex -target-feature +zfinx \
// RUN:     -target-feature +xvortextcu -emit-llvm %s -o - 2>&1 \
// RUN:     | FileCheck %s --check-prefix=RV32

// The XLEN-64 tensor-core builtins: each register packs two 32-bit fragment
// words, so a fragment or an accumulator is a vector of uint64_t registers.
// wmma8p/4p pass their lanes; the WGMMA forms are the group intrinsics on i64
// vectors (wgmma.rsp with the 2-register A fragment). RV64 only.

typedef __UINT64_TYPE__ u64;
typedef u64 v2u __attribute__((ext_vector_type(2)));
typedef u64 v4u __attribute__((ext_vector_type(4)));
typedef u64 v8u __attribute__((ext_vector_type(8)));
typedef u64 v16u __attribute__((ext_vector_type(16)));

// CHECK-LABEL: @wmma8p(
// CHECK: call { i64, i64, i64, i64 } @llvm.riscv.vx.wmma8p(i64 %{{.*}}, i64 %{{.*}}, i64 %{{.*}}, i64 %{{.*}}, i64 %{{.*}}, i64 %{{.*}}, i64 %{{.*}}, i64 %{{.*}}, i64 %{{.*}}, i64 %{{.*}}, i64 %{{.*}}, i64 %{{.*}}, i32 0, i32 1, i32 0)
// RV32: error: '__builtin_riscv_vx_wmma8p' needs target feature xvortextcu,64bit
v4u wmma8p(v4u c, v4u a, v4u b) {
  return __builtin_riscv_vx_wmma8p(c, a, b, 0, 1, 0);
}

// CHECK-LABEL: @wmma4p(
// CHECK: call { i64, i64, i64, i64 } @llvm.riscv.vx.wmma4p(i64 %{{.*}}, i64 %{{.*}}, i64 %{{.*}}, i64 %{{.*}}, i64 %{{.*}}, i64 %{{.*}}, i64 %{{.*}}, i64 %{{.*}}, i64 %{{.*}}, i64 %{{.*}}, i32 0, i32 3, i32 0)
v4u wmma4p(v4u c, v4u a, v2u b) {
  return __builtin_riscv_vx_wmma4p(c, a, b, 0, 3, 0);
}

// CHECK-LABEL: @wgmma_ss(
// CHECK: call <4 x i64> @llvm.riscv.vx.wgmma.ss.v4i64(<4 x i64> %{{.*}}, i32 %{{.*}}, i32 %{{.*}}, i32 1, i32 0, i32 0)
// CHECK: call <8 x i64> @llvm.riscv.vx.wgmma.ss.v8i64(<8 x i64> %{{.*}}, i32 %{{.*}}, i32 %{{.*}}, i32 1, i32 0, i32 0)
// CHECK: call <16 x i64> @llvm.riscv.vx.wgmma.ss.v16i64(<16 x i64> %{{.*}}, i32 %{{.*}}, i32 %{{.*}}, i32 1, i32 0, i32 0)
v16u wgmma_ss(v4u c4, v8u c8, v16u c16, unsigned a, unsigned b, v4u *d4, v8u *d8) {
  *d4 = __builtin_riscv_vx_wgmma_ss_8p(c4, a, b, 1, 0, 0);
  *d8 = __builtin_riscv_vx_wgmma_ss_16p(c8, a, b, 1, 0, 0);
  return __builtin_riscv_vx_wgmma_ss_32p(c16, a, b, 1, 0, 0);
}

// CHECK-LABEL: @wgmma_rs(
// CHECK: call <4 x i64> @llvm.riscv.vx.wgmma.rsp.v4i64(<4 x i64> %{{.*}}, <2 x i64> %{{.*}}, i32 %{{.*}}, i32 16, i32 16, i32 0)
// CHECK: call <8 x i64> @llvm.riscv.vx.wgmma.rsp.v8i64(<8 x i64> %{{.*}}, <2 x i64> %{{.*}}, i32 %{{.*}}, i32 16, i32 16, i32 0)
v8u wgmma_rs(v4u c4, v8u c8, v2u a, unsigned b, v4u *d4) {
  *d4 = __builtin_riscv_vx_wgmma_rs_8p(c4, a, b, 16, 16, 0);
  return __builtin_riscv_vx_wgmma_rs_16p(c8, a, b, 16, 16, 0);
}
