// RUN: %clang_cc1 -triple riscv32 -target-feature +f -target-feature +xvortextfu -emit-llvm \
// RUN:     %s -o - | FileCheck %s
// RUN: %clang_cc1 -triple riscv64 -target-feature +f -target-feature +xvortextfu -emit-llvm \
// RUN:     %s -o - | FileCheck %s

// Each TFU builtin is a call of its llvm.riscv.vx.tfu.* intrinsic.

// CHECK-LABEL: @test_rcp(
// CHECK: call float @llvm.riscv.vx.tfu.rcp(float
float test_rcp(float x) { return __builtin_riscv_vx_tfu_rcpf(x); }

// CHECK-LABEL: @test_rsqrt(
// CHECK: call float @llvm.riscv.vx.tfu.rsqrt(float
float test_rsqrt(float x) { return __builtin_riscv_vx_tfu_rsqrtf(x); }

// CHECK-LABEL: @test_ex2(
// CHECK: call float @llvm.riscv.vx.tfu.ex2(float
float test_ex2(float x) { return __builtin_riscv_vx_tfu_ex2f(x); }

// CHECK-LABEL: @test_lg2(
// CHECK: call float @llvm.riscv.vx.tfu.lg2(float
float test_lg2(float x) { return __builtin_riscv_vx_tfu_lg2f(x); }

// CHECK-LABEL: @test_sinpi(
// CHECK: call float @llvm.riscv.vx.tfu.sinpi(float
float test_sinpi(float x) { return __builtin_riscv_vx_tfu_sinpif(x); }

// CHECK-LABEL: @test_cospi(
// CHECK: call float @llvm.riscv.vx.tfu.cospi(float
float test_cospi(float x) { return __builtin_riscv_vx_tfu_cospif(x); }

// CHECK-LABEL: @test_tanh(
// CHECK: call float @llvm.riscv.vx.tfu.tanh(float
float test_tanh(float x) { return __builtin_riscv_vx_tfu_tanhf(x); }
