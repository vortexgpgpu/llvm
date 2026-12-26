// RUN: %clang_cc1 -triple riscv32 -target-feature +xvortex -target-feature +zfinx \
// RUN:     -target-feature +xvortextcu -emit-llvm %s -o - \
// RUN:     | FileCheck %s --check-prefixes=CHECK,RV32
// RUN: %clang_cc1 -triple riscv64 -target-feature +xvortex -target-feature +zdinx \
// RUN:     -target-feature +xvortextcu -emit-llvm %s -o - \
// RUN:     | FileCheck %s --check-prefixes=CHECK,RV64

// The tensor-core builtins are calls of their llvm.riscv.vx.* intrinsics; a
// register group is a float vector. The scalar control intrinsics take XLen
// operands: on RV64 the builtins' 32-bit operands are zero-extended and
// tmem.alloc's result truncated.

typedef float v4f __attribute__((ext_vector_type(4)));
typedef float v8f __attribute__((ext_vector_type(8)));
typedef float v16f __attribute__((ext_vector_type(16)));
typedef float v32f __attribute__((ext_vector_type(32)));

// CHECK-LABEL: @wgmma_ss(
// CHECK: call <32 x float> @llvm.riscv.vx.wgmma.ss.v32f32(<32 x float> %{{.*}}, i32 %{{.*}}, i32 %{{.*}}, i32 1, i32 0, i32 0)
v32f wgmma_ss(v32f c, unsigned a, unsigned b) {
  return __builtin_riscv_vx_wgmma_ss_32(c, a, b, 1, 0, 0);
}

// CHECK-LABEL: @wgmma_rs(
// CHECK: call <8 x float> @llvm.riscv.vx.wgmma.rs.v8f32(<8 x float> %{{.*}}, <4 x float> %{{.*}}, i32 %{{.*}}, i32 16, i32 16, i32 1)
v8f wgmma_rs(v8f c, v4f a, unsigned b) {
  return __builtin_riscv_vx_wgmma_rs_8(c, a, b, 16, 16, 1);
}

// CHECK-LABEL: @barriers(
// RV32: call void @llvm.riscv.vx.wg.commit.i32(i32 %{{.*}}, i32 %{{.*}})
// RV32: call void @llvm.riscv.vx.wg.wait.i32(i32 %{{.*}}, i32 %{{.*}})
// RV64: zext i32 %{{.*}} to i64
// RV64: call void @llvm.riscv.vx.wg.commit.i64(i64 %{{.*}}, i64 %{{.*}})
// RV64: call void @llvm.riscv.vx.wg.wait.i64(i64 %{{.*}}, i64 %{{.*}})
void barriers(unsigned bar, unsigned arg) {
  __builtin_riscv_vx_wg_commit(bar, arg);
  __builtin_riscv_vx_wg_wait(bar, arg);
}

// CHECK-LABEL: @tmem(
// CHECK: call <16 x float> @llvm.riscv.vx.tmem.ld.v16f32(i32 %{{.*}}, i32 1)
// CHECK: call void @llvm.riscv.vx.tmem.st.v16f32(i32 %{{.*}}, <16 x float> %{{.*}}, i32 0)
void tmem(unsigned a, unsigned b) {
  v16f v = __builtin_riscv_vx_tmem_ld_16(a, 1);
  __builtin_riscv_vx_tmem_st_16(b, v, 0);
}

// CHECK-LABEL: @umma(
// RV32: call i32 @llvm.riscv.vx.tmem.alloc.i32(i32 %{{.*}})
// RV32: call void @llvm.riscv.vx.tc.mma.i32(i32 %{{.*}}, i32 %{{.*}}, i32 %{{.*}})
// RV32: call void @llvm.riscv.vx.tc.commit.i32(i32 %{{.*}}, i32 %{{.*}})
// RV32: call void @llvm.riscv.vx.tc.cp.i32(i32 %{{.*}}, i32 %{{.*}})
// RV32: call void @llvm.riscv.vx.tmem.dealloc.i32(i32 %{{.*}}, i32 %{{.*}})
// RV64: [[T:%.*]] = call i64 @llvm.riscv.vx.tmem.alloc.i64(i64 %{{.*}})
// RV64: trunc i64 [[T]] to i32
// RV64: call void @llvm.riscv.vx.tc.mma.i64(i64 %{{.*}}, i64 %{{.*}}, i64 %{{.*}})
// RV64: call void @llvm.riscv.vx.tc.commit.i64(i64 %{{.*}}, i64 %{{.*}})
// RV64: call void @llvm.riscv.vx.tc.cp.i64(i64 %{{.*}}, i64 %{{.*}})
// RV64: call void @llvm.riscv.vx.tmem.dealloc.i64(i64 %{{.*}}, i64 %{{.*}})
void umma(unsigned n, unsigned d, unsigned a, unsigned b) {
  unsigned t = __builtin_riscv_vx_tmem_alloc(n);
  __builtin_riscv_vx_tc_mma(d, a, b);
  __builtin_riscv_vx_tc_commit(a, b);
  __builtin_riscv_vx_tc_cp(a, b);
  __builtin_riscv_vx_tmem_dealloc(t, n);
}
