; RUN: llc -mtriple=riscv32 -mattr=+m,+zfinx,+xvortex,+xvortexldstwide \
; RUN:   -riscv-vortex-max-regs=32 \
; RUN:   -verify-machineinstrs < %s | FileCheck %s --check-prefix=OFF
; RUN: llc -mtriple=riscv32 -mattr=+m,+zfinx,+xvortex,+xvortexldstwide \
; RUN:   -riscv-vortex-max-regs=256 -verify-machineinstrs < %s \
; RUN:   | FileCheck %s --check-prefix=ON

; With register windows, Zfinx keeps f32 vectors in the GPR groups, so
; float2/float4 accesses are one Zfinx vx_flw/fsw.d/.q on a group the
; allocator places in any window. Without windows they stay scalar.

define void @copy4(ptr %p, ptr %q) {
; OFF-LABEL: copy4:
; OFF-COUNT-4: lw
; OFF-COUNT-4: sw
; OFF:         ret
;
; ON-LABEL: copy4:
; ON:         vx_flw.q a2, 0(a0)
; ON-NEXT:    vx_fsw.q a2, 0(a1)
; ON-NEXT:    ret
  %v = load <4 x float>, ptr %p, align 4
  store <4 x float> %v, ptr %q, align 4
  ret void
}

define void @copy2(ptr %p, ptr %q) {
; OFF-LABEL: copy2:
; OFF-COUNT-2: lw
; OFF-COUNT-2: sw
; OFF:         ret
;
; ON-LABEL: copy2:
; ON:         vx_flw.d a2, 8(a0)
; ON-NEXT:    vx_fsw.d a2, 16(a1)
; ON-NEXT:    ret
  %pp = getelementptr inbounds float, ptr %p, i32 2
  %qq = getelementptr inbounds float, ptr %q, i32 4
  %v = load <2 x float>, ptr %pp, align 4
  store <2 x float> %v, ptr %qq, align 4
  ret void
}

; Window 0 has one caller-saved aligned quad free here (t3..t6); the second
; group goes to the first quad above x31. The recoloring gives the window-1
; group to the second load and the second FMA operand: a one-shot prefix for
; the load, then one window switch for the FMAs (where it fuses). The loop
; counter, the compare and the address updates stay between the FMAs, where
; the scheduler put them: the window placement's reorder would group the FMAs
; under the switch, which the model issues later, so it keeps the order. The
; windows go back to 0 for the compare and the address updates, and a prefix
; gives the last FMA its window-1 operand.
define void @dot4(ptr %a, ptr %b, ptr %out, i32 %n) {
; OFF-LABEL: dot4:
; OFF-COUNT-8: lw
; OFF-COUNT-4: fmadd.s
;
; ON-LABEL: dot4:
; ON:         vx_flw.q t3, 0(a0)
; ON:         vx_rpfx 1, 0, 0, 0
; ON-NEXT:    vx_flw.q x32, 0(a1)
; ON-NEXT:    fmadd.s a7, t3, x32, a7
; ON-NEXT:    fmadd.s a7, t4, x33, a7
; ON-NEXT:    addi a4, a4, 4
; ON-NEXT:    fmadd.s a7, t5, x34, a7
; ON-NEXT:    vx_rwin 0, 0, 0, 0
; ON-NEXT:    addi a1, a1, 16
; ON-NEXT:    slt a6, a4, a3
; ON-NEXT:    addi a0, a0, 16
; ON-NEXT:    vx_rpfx 0, 0, 1, 0
; ON-NEXT:    fmadd.s a7, t6, x35, a7
entry:
  br label %loop
loop:
  %i = phi i32 [0, %entry], [%i.next, %loop]
  %acc = phi float [0.0, %entry], [%s3, %loop]
  %pa = getelementptr float, ptr %a, i32 %i
  %pb = getelementptr float, ptr %b, i32 %i
  %va = load <4 x float>, ptr %pa, align 4
  %vb = load <4 x float>, ptr %pb, align 4
  %a0 = extractelement <4 x float> %va, i32 0
  %a1 = extractelement <4 x float> %va, i32 1
  %a2 = extractelement <4 x float> %va, i32 2
  %a3 = extractelement <4 x float> %va, i32 3
  %b0 = extractelement <4 x float> %vb, i32 0
  %b1 = extractelement <4 x float> %vb, i32 1
  %b2 = extractelement <4 x float> %vb, i32 2
  %b3 = extractelement <4 x float> %vb, i32 3
  %s0 = call float @llvm.fma.f32(float %a0, float %b0, float %acc)
  %s1 = call float @llvm.fma.f32(float %a1, float %b1, float %s0)
  %s2 = call float @llvm.fma.f32(float %a2, float %b2, float %s1)
  %s3 = call float @llvm.fma.f32(float %a3, float %b3, float %s2)
  %i.next = add i32 %i, 4
  %c = icmp slt i32 %i.next, %n
  br i1 %c, label %loop, label %exit
exit:
  store float %s3, ptr %out
  ret void
}

declare float @llvm.fma.f32(float, float, float)
