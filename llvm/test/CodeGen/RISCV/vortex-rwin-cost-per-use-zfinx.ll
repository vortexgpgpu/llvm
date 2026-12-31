; The Zfinx and Zhinx registers of x32-x255 (the _W and _H sub-registers, in
; GPRF32 and GPRF16) cost as much per use as the full registers: 0 without C,
; 1 with it. Without the cost they took the top of the register file at 256
; registers with C (x32..x255), as the full registers did
; (vortex-rwin-cost-per-use.ll).
; RUN: llc -mtriple=riscv32 -mattr=+c,+zfinx,+zhinx,+xvortex,+xvortexldstwide \
; RUN:   -riscv-vortex-max-regs=256 -verify-machineinstrs < %s \
; RUN:   | FileCheck %s --check-prefixes=CHECK,RV32
; RUN: llc -mtriple=riscv64 -mattr=+c,+zfinx,+zhinx,+xvortex,+xvortexldstwide \
; RUN:   -riscv-vortex-max-regs=256 -verify-machineinstrs < %s | FileCheck %s
; RUN: llc -mtriple=riscv32 -mattr=+zfinx,+zhinx,+xvortex,+xvortexldstwide \
; RUN:   -riscv-vortex-max-regs=256 -verify-machineinstrs < %s \
; RUN:   | FileCheck %s --check-prefixes=CHECK,RV32

; 24 floats live at once, each added to another: x5-x7 and x16-x31 fill
; before the window, whose first register is x32, and the values end at x41.
; CHECK-LABEL: livef:
; CHECK-NOT:   x{{(4[2-9]|[5-9][0-9]|1[0-9][0-9]|2[0-5][0-9])}}
; CHECK:       vx_rwin 1, 0, 0, 0
; CHECK-NEXT:  lw x32,
; CHECK-NOT:   x{{(4[2-9]|[5-9][0-9]|1[0-9][0-9]|2[0-5][0-9])}}
; CHECK:       ret

; The same with halves (Zhinx, GPRF16).
; CHECK-LABEL: liveh:
; CHECK-NOT:   x{{(4[2-9]|[5-9][0-9]|1[0-9][0-9]|2[0-5][0-9])}}
; CHECK:       vx_rwin 1, 0, 0, 0
; CHECK-NEXT:  lh x32,
; CHECK-NOT:   x{{(4[2-9]|[5-9][0-9]|1[0-9][0-9]|2[0-5][0-9])}}
; CHECK:       ret

; Register tuples take the cost of their first register, so with C the quads
; based at x32 and up now cost 1, as t3's does. 8 float4 values live at once
; (RV32 wide loads into GPRG4 quads) take the two free window-0 quads, then
; the quads from x32 up, and stay below x56. They were placed so before the
; cost change too; the check keeps them from moving to the top of the file.
; RV32-LABEL: quads:
; RV32-NOT:   x{{(5[6-9]|[6-9][0-9]|1[0-9][0-9]|2[0-5][0-9])}}
; RV32:       vx_flw.q x32,
; RV32-NOT:   x{{(5[6-9]|[6-9][0-9]|1[0-9][0-9]|2[0-5][0-9])}}
; RV32:       ret

define void @livef(ptr %p) {
  %a0 = getelementptr inbounds float, ptr %p, i32 0
  %v0 = load volatile float, ptr %a0
  %a1 = getelementptr inbounds float, ptr %p, i32 1
  %v1 = load volatile float, ptr %a1
  %a2 = getelementptr inbounds float, ptr %p, i32 2
  %v2 = load volatile float, ptr %a2
  %a3 = getelementptr inbounds float, ptr %p, i32 3
  %v3 = load volatile float, ptr %a3
  %a4 = getelementptr inbounds float, ptr %p, i32 4
  %v4 = load volatile float, ptr %a4
  %a5 = getelementptr inbounds float, ptr %p, i32 5
  %v5 = load volatile float, ptr %a5
  %a6 = getelementptr inbounds float, ptr %p, i32 6
  %v6 = load volatile float, ptr %a6
  %a7 = getelementptr inbounds float, ptr %p, i32 7
  %v7 = load volatile float, ptr %a7
  %a8 = getelementptr inbounds float, ptr %p, i32 8
  %v8 = load volatile float, ptr %a8
  %a9 = getelementptr inbounds float, ptr %p, i32 9
  %v9 = load volatile float, ptr %a9
  %a10 = getelementptr inbounds float, ptr %p, i32 10
  %v10 = load volatile float, ptr %a10
  %a11 = getelementptr inbounds float, ptr %p, i32 11
  %v11 = load volatile float, ptr %a11
  %a12 = getelementptr inbounds float, ptr %p, i32 12
  %v12 = load volatile float, ptr %a12
  %a13 = getelementptr inbounds float, ptr %p, i32 13
  %v13 = load volatile float, ptr %a13
  %a14 = getelementptr inbounds float, ptr %p, i32 14
  %v14 = load volatile float, ptr %a14
  %a15 = getelementptr inbounds float, ptr %p, i32 15
  %v15 = load volatile float, ptr %a15
  %a16 = getelementptr inbounds float, ptr %p, i32 16
  %v16 = load volatile float, ptr %a16
  %a17 = getelementptr inbounds float, ptr %p, i32 17
  %v17 = load volatile float, ptr %a17
  %a18 = getelementptr inbounds float, ptr %p, i32 18
  %v18 = load volatile float, ptr %a18
  %a19 = getelementptr inbounds float, ptr %p, i32 19
  %v19 = load volatile float, ptr %a19
  %a20 = getelementptr inbounds float, ptr %p, i32 20
  %v20 = load volatile float, ptr %a20
  %a21 = getelementptr inbounds float, ptr %p, i32 21
  %v21 = load volatile float, ptr %a21
  %a22 = getelementptr inbounds float, ptr %p, i32 22
  %v22 = load volatile float, ptr %a22
  %a23 = getelementptr inbounds float, ptr %p, i32 23
  %v23 = load volatile float, ptr %a23
  %s0 = fadd float %v0, %v23
  %s1 = fadd float %v1, %v22
  %s2 = fadd float %v2, %v21
  %s3 = fadd float %v3, %v20
  %s4 = fadd float %v4, %v19
  %s5 = fadd float %v5, %v18
  %s6 = fadd float %v6, %v17
  %s7 = fadd float %v7, %v16
  %s8 = fadd float %v8, %v15
  %s9 = fadd float %v9, %v14
  %s10 = fadd float %v10, %v13
  %s11 = fadd float %v11, %v12
  %s12 = fadd float %v12, %v11
  %s13 = fadd float %v13, %v10
  %s14 = fadd float %v14, %v9
  %s15 = fadd float %v15, %v8
  %s16 = fadd float %v16, %v7
  %s17 = fadd float %v17, %v6
  %s18 = fadd float %v18, %v5
  %s19 = fadd float %v19, %v4
  %s20 = fadd float %v20, %v3
  %s21 = fadd float %v21, %v2
  %s22 = fadd float %v22, %v1
  %s23 = fadd float %v23, %v0
  store volatile float %s0, ptr %a0
  store volatile float %s1, ptr %a1
  store volatile float %s2, ptr %a2
  store volatile float %s3, ptr %a3
  store volatile float %s4, ptr %a4
  store volatile float %s5, ptr %a5
  store volatile float %s6, ptr %a6
  store volatile float %s7, ptr %a7
  store volatile float %s8, ptr %a8
  store volatile float %s9, ptr %a9
  store volatile float %s10, ptr %a10
  store volatile float %s11, ptr %a11
  store volatile float %s12, ptr %a12
  store volatile float %s13, ptr %a13
  store volatile float %s14, ptr %a14
  store volatile float %s15, ptr %a15
  store volatile float %s16, ptr %a16
  store volatile float %s17, ptr %a17
  store volatile float %s18, ptr %a18
  store volatile float %s19, ptr %a19
  store volatile float %s20, ptr %a20
  store volatile float %s21, ptr %a21
  store volatile float %s22, ptr %a22
  store volatile float %s23, ptr %a23
  ret void
}

define void @liveh(ptr %p) {
  %a0 = getelementptr inbounds half, ptr %p, i32 0
  %v0 = load volatile half, ptr %a0
  %a1 = getelementptr inbounds half, ptr %p, i32 1
  %v1 = load volatile half, ptr %a1
  %a2 = getelementptr inbounds half, ptr %p, i32 2
  %v2 = load volatile half, ptr %a2
  %a3 = getelementptr inbounds half, ptr %p, i32 3
  %v3 = load volatile half, ptr %a3
  %a4 = getelementptr inbounds half, ptr %p, i32 4
  %v4 = load volatile half, ptr %a4
  %a5 = getelementptr inbounds half, ptr %p, i32 5
  %v5 = load volatile half, ptr %a5
  %a6 = getelementptr inbounds half, ptr %p, i32 6
  %v6 = load volatile half, ptr %a6
  %a7 = getelementptr inbounds half, ptr %p, i32 7
  %v7 = load volatile half, ptr %a7
  %a8 = getelementptr inbounds half, ptr %p, i32 8
  %v8 = load volatile half, ptr %a8
  %a9 = getelementptr inbounds half, ptr %p, i32 9
  %v9 = load volatile half, ptr %a9
  %a10 = getelementptr inbounds half, ptr %p, i32 10
  %v10 = load volatile half, ptr %a10
  %a11 = getelementptr inbounds half, ptr %p, i32 11
  %v11 = load volatile half, ptr %a11
  %a12 = getelementptr inbounds half, ptr %p, i32 12
  %v12 = load volatile half, ptr %a12
  %a13 = getelementptr inbounds half, ptr %p, i32 13
  %v13 = load volatile half, ptr %a13
  %a14 = getelementptr inbounds half, ptr %p, i32 14
  %v14 = load volatile half, ptr %a14
  %a15 = getelementptr inbounds half, ptr %p, i32 15
  %v15 = load volatile half, ptr %a15
  %a16 = getelementptr inbounds half, ptr %p, i32 16
  %v16 = load volatile half, ptr %a16
  %a17 = getelementptr inbounds half, ptr %p, i32 17
  %v17 = load volatile half, ptr %a17
  %a18 = getelementptr inbounds half, ptr %p, i32 18
  %v18 = load volatile half, ptr %a18
  %a19 = getelementptr inbounds half, ptr %p, i32 19
  %v19 = load volatile half, ptr %a19
  %a20 = getelementptr inbounds half, ptr %p, i32 20
  %v20 = load volatile half, ptr %a20
  %a21 = getelementptr inbounds half, ptr %p, i32 21
  %v21 = load volatile half, ptr %a21
  %a22 = getelementptr inbounds half, ptr %p, i32 22
  %v22 = load volatile half, ptr %a22
  %a23 = getelementptr inbounds half, ptr %p, i32 23
  %v23 = load volatile half, ptr %a23
  %s0 = fadd half %v0, %v23
  %s1 = fadd half %v1, %v22
  %s2 = fadd half %v2, %v21
  %s3 = fadd half %v3, %v20
  %s4 = fadd half %v4, %v19
  %s5 = fadd half %v5, %v18
  %s6 = fadd half %v6, %v17
  %s7 = fadd half %v7, %v16
  %s8 = fadd half %v8, %v15
  %s9 = fadd half %v9, %v14
  %s10 = fadd half %v10, %v13
  %s11 = fadd half %v11, %v12
  %s12 = fadd half %v12, %v11
  %s13 = fadd half %v13, %v10
  %s14 = fadd half %v14, %v9
  %s15 = fadd half %v15, %v8
  %s16 = fadd half %v16, %v7
  %s17 = fadd half %v17, %v6
  %s18 = fadd half %v18, %v5
  %s19 = fadd half %v19, %v4
  %s20 = fadd half %v20, %v3
  %s21 = fadd half %v21, %v2
  %s22 = fadd half %v22, %v1
  %s23 = fadd half %v23, %v0
  store volatile half %s0, ptr %a0
  store volatile half %s1, ptr %a1
  store volatile half %s2, ptr %a2
  store volatile half %s3, ptr %a3
  store volatile half %s4, ptr %a4
  store volatile half %s5, ptr %a5
  store volatile half %s6, ptr %a6
  store volatile half %s7, ptr %a7
  store volatile half %s8, ptr %a8
  store volatile half %s9, ptr %a9
  store volatile half %s10, ptr %a10
  store volatile half %s11, ptr %a11
  store volatile half %s12, ptr %a12
  store volatile half %s13, ptr %a13
  store volatile half %s14, ptr %a14
  store volatile half %s15, ptr %a15
  store volatile half %s16, ptr %a16
  store volatile half %s17, ptr %a17
  store volatile half %s18, ptr %a18
  store volatile half %s19, ptr %a19
  store volatile half %s20, ptr %a20
  store volatile half %s21, ptr %a21
  store volatile half %s22, ptr %a22
  store volatile half %s23, ptr %a23
  ret void
}

define void @quads(ptr %p) {
  %a0 = getelementptr inbounds <4 x float>, ptr %p, i32 0
  %v0 = load volatile <4 x float>, ptr %a0, align 4
  %a1 = getelementptr inbounds <4 x float>, ptr %p, i32 1
  %v1 = load volatile <4 x float>, ptr %a1, align 4
  %a2 = getelementptr inbounds <4 x float>, ptr %p, i32 2
  %v2 = load volatile <4 x float>, ptr %a2, align 4
  %a3 = getelementptr inbounds <4 x float>, ptr %p, i32 3
  %v3 = load volatile <4 x float>, ptr %a3, align 4
  %a4 = getelementptr inbounds <4 x float>, ptr %p, i32 4
  %v4 = load volatile <4 x float>, ptr %a4, align 4
  %a5 = getelementptr inbounds <4 x float>, ptr %p, i32 5
  %v5 = load volatile <4 x float>, ptr %a5, align 4
  %a6 = getelementptr inbounds <4 x float>, ptr %p, i32 6
  %v6 = load volatile <4 x float>, ptr %a6, align 4
  %a7 = getelementptr inbounds <4 x float>, ptr %p, i32 7
  %v7 = load volatile <4 x float>, ptr %a7, align 4
  store volatile <4 x float> %v7, ptr %a0, align 4
  store volatile <4 x float> %v6, ptr %a1, align 4
  store volatile <4 x float> %v5, ptr %a2, align 4
  store volatile <4 x float> %v4, ptr %a3, align 4
  store volatile <4 x float> %v3, ptr %a4, align 4
  store volatile <4 x float> %v2, ptr %a5, align 4
  store volatile <4 x float> %v1, ptr %a6, align 4
  store volatile <4 x float> %v0, ptr %a7, align 4
  ret void
}
