// RUN: %clang_cc1 -triple riscv64 -target-feature +xvortex -emit-llvm \
// RUN:     -disable-llvm-passes %s -o - | FileCheck %s --check-prefix=ATTR
// RUN: %clang_cc1 -triple riscv64 -emit-llvm -disable-llvm-passes %s -o - \
// RUN:     | FileCheck %s --check-prefix=PLAIN
// RUN: %clang_cc1 -triple riscv64 -target-feature +xvortex -emit-llvm -O2 \
// RUN:     %s -o - | FileCheck %s --check-prefix=ONE
// RUN: %clang_cc1 -triple riscv32 -target-feature +xvortex -emit-llvm -O2 \
// RUN:     %s -o - | FileCheck %s --check-prefix=ONE
// RUN: %clang_cc1 -triple riscv64 -target-feature +xvortex -emit-llvm -O2 \
// RUN:     -fno-convergent-functions %s -o - | FileCheck %s --check-prefix=DUP
//
// The last of +xvortex and -xvortex wins, in both orders. The Vortex makefiles
// take the first: -march expands to -xvortex, then -Xclang adds +xvortex.
// RUN: %clang_cc1 -triple riscv64 -target-feature -xvortex \
// RUN:     -target-feature +xvortex -emit-llvm -O2 %s -o - \
// RUN:     | FileCheck %s --check-prefix=ONE
// RUN: %clang_cc1 -triple riscv64 -target-feature +xvortex \
// RUN:     -target-feature -xvortex -emit-llvm -disable-llvm-passes %s -o - \
// RUN:     | FileCheck %s --check-prefix=PLAIN
// RUN: %clang --target=riscv64-unknown-elf -march=rv64ima \
// RUN:     -Xclang -target-feature -Xclang +xvortex -O2 -S -emit-llvm %s -o - \
// RUN:     | FileCheck %s --check-prefix=ONE
//
// An extension that implies XVortex enables it.
// RUN: %clang_cc1 -triple riscv32 -target-feature +f \
// RUN:     -target-feature +xvortextfu -emit-llvm -O2 %s -o - \
// RUN:     | FileCheck %s --check-prefix=ONE
//
// OpenCL and SYCL device code already make every asm convergent; XVortex
// leaves that as it is.
// RUN: %clang_cc1 -triple riscv64 -target-feature +xvortex -x cl \
// RUN:     -cl-std=CL2.0 -emit-llvm -disable-llvm-passes %s -o - \
// RUN:     | FileCheck %s --check-prefix=LANG
// RUN: %clang_cc1 -triple riscv64 -target-feature +xvortex -x c++ \
// RUN:     -fsycl-is-device -emit-llvm -disable-llvm-passes %s -o - \
// RUN:     | FileCheck %s --check-prefix=LANG

// Vortex kernels reach the CTA barrier, vx_split, vote and shuffle through
// asm volatile (vx_intrinsics.h). With XVortex, functions are assumed
// convergent and an asm with side effects is convergent, so the optimizer
// neither duplicates a barrier nor makes it depend on a divergent branch. An
// asm without side effects (a CSR read) is not, in C and C++: it stays free
// to hoist.

static inline void barrier(int id, int n) {
  __asm__ volatile(".insn r 0x0b, 4, 0, x0, %0, %1" ::"r"(id), "r"(n)
                   : "memory");
}

static inline __attribute__((const)) int thread_id(void) {
  long r;
  __asm__("csrr %0, 0xcc0" : "=r"(r));
  return (int)r;
}

// ATTR-LABEL: define{{.*}} void @two_loops(
// ATTR-SAME: #[[FN:[0-9]+]]
// PLAIN-LABEL: define{{.*}} void @two_loops(
//
// Two loops behind the same tid < n with a barrier between them. Without
// convergence, jump threading gives each path its own barrier (one on each
// path that skips a loop, three in all): the warps that skip and the ones
// that run arrive from different places in a divergent region, and the
// barrier count releases a phase early.
// ONE-LABEL: define{{.*}} void @two_loops(
// ONE-COUNT-1: call void asm sideeffect ".insn r 0x0b, 4
// ONE-NOT: call void asm sideeffect ".insn r 0x0b, 4
// ONE: {{^}}}
// DUP-LABEL: define{{.*}} void @two_loops(
// DUP-COUNT-3: call void asm sideeffect ".insn r 0x0b, 4
// DUP-NOT: call void asm sideeffect ".insn r 0x0b, 4
// DUP: {{^}}}
void two_loops(int *a, int *b, int n, int m) {
  int tid = thread_id();
  if (tid < n)
    for (int i = 0; i < m; ++i)
      a[tid + i * 64] += i;
  barrier(0, 4);
  if (tid < n)
    for (int i = 0; i < m; ++i)
      b[tid + i * 64] += a[(tid + 1) * 3 + i];
}

// ATTR-DAG: call void asm sideeffect ".insn r 0x0b, 4{{.*}} #[[CONV:[0-9]+]]
// ATTR-DAG: call i64 asm "csrr {{.*}} #[[PURE:[0-9]+]]
// PLAIN: call void asm sideeffect ".insn r 0x0b, 4
// LANG-DAG: call {{.*}} asm "csrr {{.*}} #[[OPURE:[0-9]+]]
// LANG-DAG: attributes #[[OPURE]] = { convergent

// ATTR-DAG: attributes #[[FN]] = { convergent
// ATTR-DAG: attributes #[[CONV]] = { convergent
// ATTR-DAG: attributes #[[PURE]] = { nounwind memory(none) }
// PLAIN-NOT: convergent
