; RUN: llc -mtriple=riscv64 -mattr=+xvortex,+zdinx,+zhinx,+xvortextcu \
; RUN:   -riscv-vortex-max-regs=256 -verify-machineinstrs < %s | FileCheck %s

; On RV64 an f32 group (v8f32, the TMEM load's result) is an illegal type that
; type legalization splits into lanes. A lane of its bitcast to v8i32 is the
; bitcast of the f32 lane, a register already: the lanes are stored as they
; are, with no stack round trip.

; CHECK-LABEL: tmem_ld_i32_lanes:
; CHECK:         vx_tmem_ld.f x{{[0-9]+}}, a0, 8
; CHECK-NOT:     sp)
; CHECK-COUNT-8: sw {{[a-z0-9]+}}, {{[0-9]+}}(a1)
; CHECK-NOT:     sp)
; CHECK:         ret
define void @tmem_ld_i32_lanes(i32 %a, ptr %p) {
  %v = call <8 x float> @llvm.riscv.vx.tmem.ld.v8f32(i32 %a, i32 1)
  %i = bitcast <8 x float> %v to <8 x i32>
  %e0 = extractelement <8 x i32> %i, i64 0
  %e1 = extractelement <8 x i32> %i, i64 1
  %e2 = extractelement <8 x i32> %i, i64 2
  %e3 = extractelement <8 x i32> %i, i64 3
  %e4 = extractelement <8 x i32> %i, i64 4
  %e5 = extractelement <8 x i32> %i, i64 5
  %e6 = extractelement <8 x i32> %i, i64 6
  %e7 = extractelement <8 x i32> %i, i64 7
  store i32 %e0, ptr %p
  %p1 = getelementptr i8, ptr %p, i64 4
  store i32 %e1, ptr %p1
  %p2 = getelementptr i8, ptr %p, i64 8
  store i32 %e2, ptr %p2
  %p3 = getelementptr i8, ptr %p, i64 12
  store i32 %e3, ptr %p3
  %p4 = getelementptr i8, ptr %p, i64 16
  store i32 %e4, ptr %p4
  %p5 = getelementptr i8, ptr %p, i64 20
  store i32 %e5, ptr %p5
  %p6 = getelementptr i8, ptr %p, i64 24
  store i32 %e6, ptr %p6
  %p7 = getelementptr i8, ptr %p, i64 28
  store i32 %e7, ptr %p7
  ret void
}

; A variable lane still goes through the stack, but only once: the f32 lanes
; are stored as they are (8 sw, with no realigned frame for a v8f32 slot), and
; the i32 lane is reloaded from the lane address.
; CHECK-LABEL: tmem_ld_var_lane:
; CHECK-NOT:     s0
; CHECK:         andi a1, a1, 7
; CHECK:         vx_tmem_ld.f x{{[0-9]+}}, a0, 8
; CHECK-COUNT-8: sw x{{[0-9]+}}, {{[0-9]+}}(sp)
; CHECK-NOT:     sw
; CHECK:         lw a0, 0(a{{[0-9]+}})
; CHECK-NOT:     s0
; CHECK:         ret
define i32 @tmem_ld_var_lane(i32 %a, i64 %k) {
  %v = call <8 x float> @llvm.riscv.vx.tmem.ld.v8f32(i32 %a, i32 1)
  %i = bitcast <8 x float> %v to <8 x i32>
  %e = extractelement <8 x i32> %i, i64 %k
  ret i32 %e
}

declare <8 x float> @llvm.riscv.vx.tmem.ld.v8f32(i32, i32)
