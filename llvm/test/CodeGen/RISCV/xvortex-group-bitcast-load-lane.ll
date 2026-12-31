; RUN: llc -mtriple=riscv64 -mattr=+m,+f,+d,+xvortex -verify-machineinstrs < %s \
; RUN:   | FileCheck %s
; RUN: llc -mtriple=riscv64 -mattr=+m,+f,+d,+xvortexldstwide -verify-machineinstrs < %s \
; RUN:   | FileCheck %s

; A lane of a bitcast of a loaded vector is loaded alone, as the result type:
; the generic load narrowing handles it, not the lane-of-bitcast combine, which
; would load the source lane and bitcast it (flw and fmv.x.w for an f32 lane,
; and a stack round trip for a soft-promoted f16 lane).

; CHECK-LABEL: f2i_lane:
; CHECK-NOT:   sp
; CHECK:       lw a0, 8(a0)
; CHECK-NEXT:  ret
define i32 @f2i_lane(ptr %p) {
  %v = load <4 x float>, ptr %p
  %i = bitcast <4 x float> %v to <4 x i32>
  %e = extractelement <4 x i32> %i, i64 2
  ret i32 %e
}

; CHECK-LABEL: h2s_lane:
; CHECK-NOT:   sp
; CHECK:       lh a0, 10(a0)
; CHECK-NEXT:  ret
define i16 @h2s_lane(ptr %p) {
  %v = load <8 x half>, ptr %p
  %i = bitcast <8 x half> %v to <8 x i16>
  %e = extractelement <8 x i16> %i, i64 5
  ret i16 %e
}
