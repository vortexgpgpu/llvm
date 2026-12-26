; RUN: llc -mtriple=riscv32 -mattr=+f,+xvortextfu -target-abi=ilp32f < %s \
; RUN:     | FileCheck %s
; RUN: llc -mtriple=riscv64 -mattr=+d,+xvortextfu -target-abi=lp64d < %s \
; RUN:     | FileCheck %s

; The TFU lowerings multiply by a constant split into two floats, Hi + Lo:
; log10 as fma(l, Hi, l * Lo), the sin/cos reduction as fma(x, Hi, x * Lo),
; exp and exp10 as t = x * Hi with the error fma(x, Lo, fma(x, Hi, -t)). Hi is
; the constant rounded toward zero, so Lo has the sign of Hi. With afn and no
; ninf, an infinite l then gives a same-signed inf: log10(+-0) = -inf and
; log10(+inf) = +inf, where a Lo of the opposite sign would give inf - inf =
; NaN. Hi and Lo are pinned here; the operation order is pinned in
; xvortex-tfu-fastmath.ll.

; CHECK-LABEL: .LCPI0_0:
; CHECK-NEXT:    .word 0x3284fbd0 # float 1.54813335E-8
; CHECK-LABEL: .LCPI0_1:
; CHECK-NEXT:    .word 0x3e9a209a # float 0.30102998
; CHECK-LABEL: log10_afn:
; CHECK:         vx_lg2.s [[L:f[a-z0-9]+]],
; CHECK:         fmul.s [[P:f[a-z0-9]+]], [[LF:f[a-z0-9]+]], {{f[a-z0-9]+}}
; CHECK-NEXT:    fmadd.s fa0, [[LF]], {{f[a-z0-9]+}}, [[P]]
define float @log10_afn(float %x) {
  %r = call afn float @llvm.log10.f32(float %x)
  ret float %r
}

; CHECK-LABEL: .LCPI1_0:
; CHECK-NEXT:    .word 0x40549a78 # float 3.32192802
; CHECK-LABEL: .LCPI1_1:
; CHECK-NEXT:    .word 0x33979a37 # float 7.05953695E-8
; CHECK-LABEL: exp10_afn:
define float @exp10_afn(float %x) {
  %r = call afn float @llvm.exp10.f32(float %x)
  ret float %r
}

; CHECK-LABEL: .LCPI2_0:
; CHECK-NEXT:    .word 0x3fb8aa3b # float 1.44269502
; CHECK-LABEL: .LCPI2_1:
; CHECK-NEXT:    .word 0x32a57060 # float 1.92596303E-8
; CHECK-LABEL: exp_afn:
define float @exp_afn(float %x) {
  %r = call afn float @llvm.exp.f32(float %x)
  ret float %r
}

; CHECK-LABEL: .LCPI3_0:
; CHECK-NEXT:    .word 0x325c9c88 # float 1.28412765E-8
; CHECK-LABEL: .LCPI3_1:
; CHECK-NEXT:    .word 0x3ea2f983 # float 0.318309873
; CHECK-LABEL: sin_afn:
define float @sin_afn(float %x) {
  %r = call afn float @llvm.sin.f32(float %x)
  ret float %r
}
