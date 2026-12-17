; RUN: rm -rf %t && split-file %s %t
;
; Without xvortextfu no TFU intrinsic selects.
; RUN: not --crash llc -mtriple=riscv32 -mattr=+f,+xvortex -target-abi=ilp32f \
; RUN:     < %t/rcp.ll 2>&1 | FileCheck %t/rcp.ll
; RUN: not --crash llc -mtriple=riscv32 -mattr=+f,+xvortex -target-abi=ilp32f \
; RUN:     < %t/rsqrt.ll 2>&1 | FileCheck %t/rsqrt.ll
; RUN: not --crash llc -mtriple=riscv32 -mattr=+f,+xvortex -target-abi=ilp32f \
; RUN:     < %t/ex2.ll 2>&1 | FileCheck %t/ex2.ll
; RUN: not --crash llc -mtriple=riscv32 -mattr=+f,+xvortex -target-abi=ilp32f \
; RUN:     < %t/lg2.ll 2>&1 | FileCheck %t/lg2.ll
; RUN: not --crash llc -mtriple=riscv32 -mattr=+f,+xvortex -target-abi=ilp32f \
; RUN:     < %t/sinpi.ll 2>&1 | FileCheck %t/sinpi.ll
; RUN: not --crash llc -mtriple=riscv32 -mattr=+f,+xvortex -target-abi=ilp32f \
; RUN:     < %t/cospi.ll 2>&1 | FileCheck %t/cospi.ll
; RUN: not --crash llc -mtriple=riscv32 -mattr=+f,+xvortex -target-abi=ilp32f \
; RUN:     < %t/tanh.ll 2>&1 | FileCheck %t/tanh.ll
; RUN: not --crash llc -mtriple=riscv64 -mattr=+d,+xvortex -target-abi=lp64d \
; RUN:     < %t/rcp.ll 2>&1 | FileCheck %t/rcp.ll
; RUN: not --crash llc -mtriple=riscv64 -mattr=+d,+xvortex -target-abi=lp64d \
; RUN:     < %t/ex2.ll 2>&1 | FileCheck %t/ex2.ll

;--- rcp.ll
; CHECK: LLVM ERROR: Cannot select: intrinsic %llvm.riscv.vx.tfu.rcp
define float @rcp(float %x) {
  %r = call float @llvm.riscv.vx.tfu.rcp(float %x)
  ret float %r
}

;--- rsqrt.ll
; CHECK: LLVM ERROR: Cannot select: intrinsic %llvm.riscv.vx.tfu.rsqrt
define float @rsqrt(float %x) {
  %r = call float @llvm.riscv.vx.tfu.rsqrt(float %x)
  ret float %r
}

;--- ex2.ll
; CHECK: LLVM ERROR: Cannot select: intrinsic %llvm.riscv.vx.tfu.ex2
define float @ex2(float %x) {
  %r = call float @llvm.riscv.vx.tfu.ex2(float %x)
  ret float %r
}

;--- lg2.ll
; CHECK: LLVM ERROR: Cannot select: intrinsic %llvm.riscv.vx.tfu.lg2
define float @lg2(float %x) {
  %r = call float @llvm.riscv.vx.tfu.lg2(float %x)
  ret float %r
}

;--- sinpi.ll
; CHECK: LLVM ERROR: Cannot select: intrinsic %llvm.riscv.vx.tfu.sinpi
define float @sinpi(float %x) {
  %r = call float @llvm.riscv.vx.tfu.sinpi(float %x)
  ret float %r
}

;--- cospi.ll
; CHECK: LLVM ERROR: Cannot select: intrinsic %llvm.riscv.vx.tfu.cospi
define float @cospi(float %x) {
  %r = call float @llvm.riscv.vx.tfu.cospi(float %x)
  ret float %r
}

;--- tanh.ll
; CHECK: LLVM ERROR: Cannot select: intrinsic %llvm.riscv.vx.tfu.tanh
define float @tanh(float %x) {
  %r = call float @llvm.riscv.vx.tfu.tanh(float %x)
  ret float %r
}
