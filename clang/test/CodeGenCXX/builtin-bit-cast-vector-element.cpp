// RUN: %clang_cc1 -triple x86_64-unknown-unknown -std=c++20 -emit-llvm -o - %s | FileCheck %s

// __builtin_bit_cast of a vector element reads that element: the element has
// no address of its own, so its value goes through a temporary.

typedef unsigned int u32x4 __attribute__((vector_size(16)));
typedef float f32x4 __attribute__((ext_vector_type(4)));

// CHECK-LABEL: @_Z5lane2Dv4_j(
// CHECK: [[V:%.*]] = load <4 x i32>, ptr
// CHECK: [[E:%.*]] = extractelement <4 x i32> [[V]], i32 2
// CHECK: store i32 [[E]], ptr [[TMP:%bitcast.src]]
// CHECK: load float, ptr [[TMP]]
float lane2(u32x4 r) { return __builtin_bit_cast(float, r[2]); }

// CHECK-LABEL: @_Z4laneDv4_jj(
// CHECK: [[E:%.*]] = extractelement <4 x i32> {{.*}}, i32 %{{.*}}
// CHECK: store i32 [[E]], ptr [[TMP:%bitcast.src]]
// CHECK: load float, ptr [[TMP]]
float lane(u32x4 r, unsigned i) { return __builtin_bit_cast(float, r[i]); }

// CHECK-LABEL: @_Z5compwDv4_f(
// CHECK: [[E:%.*]] = extractelement <4 x float> {{.*}}, i64 3
// CHECK: store float [[E]], ptr [[TMP:%bitcast.src]]
// CHECK: load i32, ptr [[TMP]]
unsigned compw(f32x4 r) { return __builtin_bit_cast(unsigned, r.w); }
