; RUN: not llc -mtriple=riscv32 -mattr=+xvortex < %s 2>&1 | FileCheck %s
; RUN: not llc -mtriple=riscv64 -mattr=+xvortex < %s 2>&1 | FileCheck %s

; XVortex has no fixed-frequency counter: mcycle is per core and stops while the
; core is idle. readsteadycounter.ll checks the targets without XVortex.

; CHECK: error: {{.*}}in function steady i64 (): XVortex has no steady counter; use llvm.readcyclecounter
; CHECK-NOT: rdtime
; CHECK-NOT: 0xc01
define i64 @steady() nounwind {
  %r = call i64 @llvm.readsteadycounter()
  ret i64 %r
}
