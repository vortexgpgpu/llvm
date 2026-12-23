; RUN: llc -mtriple=riscv32 -mattr=+f,+xvortextfu -target-abi=ilp32f < %s \
; RUN:     | FileCheck %s --implicit-check-not=vx_split --implicit-check-not=vx_join
; RUN: llc -mtriple=riscv64 -mattr=+d,+xvortextfu -target-abi=lp64d < %s \
; RUN:     | FileCheck %s --implicit-check-not=vx_split --implicit-check-not=vx_join

; Each llvm.riscv.vx.tfu.* intrinsic selects its TFU instruction.

define float @rcp(float %x) {
; CHECK-LABEL: rcp:
; CHECK:       # %bb.0:
; CHECK-NEXT:    vx_rcp.s fa0, fa0
; CHECK-NEXT:    ret
  %r = call float @llvm.riscv.vx.tfu.rcp(float %x)
  ret float %r
}

define float @rsqrt(float %x) {
; CHECK-LABEL: rsqrt:
; CHECK:       # %bb.0:
; CHECK-NEXT:    vx_rsqrt.s fa0, fa0
; CHECK-NEXT:    ret
  %r = call float @llvm.riscv.vx.tfu.rsqrt(float %x)
  ret float %r
}

define float @ex2(float %x) {
; CHECK-LABEL: ex2:
; CHECK:       # %bb.0:
; CHECK-NEXT:    vx_ex2.s fa0, fa0
; CHECK-NEXT:    ret
  %r = call float @llvm.riscv.vx.tfu.ex2(float %x)
  ret float %r
}

define float @lg2(float %x) {
; CHECK-LABEL: lg2:
; CHECK:       # %bb.0:
; CHECK-NEXT:    vx_lg2.s fa0, fa0
; CHECK-NEXT:    ret
  %r = call float @llvm.riscv.vx.tfu.lg2(float %x)
  ret float %r
}

define float @sinpi(float %x) {
; CHECK-LABEL: sinpi:
; CHECK:       # %bb.0:
; CHECK-NEXT:    vx_sinpi.s fa0, fa0
; CHECK-NEXT:    ret
  %r = call float @llvm.riscv.vx.tfu.sinpi(float %x)
  ret float %r
}

define float @cospi(float %x) {
; CHECK-LABEL: cospi:
; CHECK:       # %bb.0:
; CHECK-NEXT:    vx_cospi.s fa0, fa0
; CHECK-NEXT:    ret
  %r = call float @llvm.riscv.vx.tfu.cospi(float %x)
  ret float %r
}

define float @tanh(float %x) {
; CHECK-LABEL: tanh:
; CHECK:       # %bb.0:
; CHECK-NEXT:    vx_tanh.s fa0, fa0
; CHECK-NEXT:    ret
  %r = call float @llvm.riscv.vx.tfu.tanh(float %x)
  ret float %r
}

; The intrinsics read no memory and have no side effects: two calls on the
; same operand are one instruction.
define float @ex2_cse(float %x) {
; CHECK-LABEL: ex2_cse:
; CHECK:       # %bb.0:
; CHECK-NEXT:    vx_ex2.s fa5, fa0
; CHECK-NEXT:    fadd.s fa0, fa5, fa5
; CHECK-NEXT:    ret
  %a = call float @llvm.riscv.vx.tfu.ex2(float %x)
  %b = call float @llvm.riscv.vx.tfu.ex2(float %x)
  %r = fadd float %a, %b
  ret float %r
}
