; RUN: llc -mtriple=riscv32 -mattr=+m,+zfinx,+xvortex -O3 -riscv-vortex-max-regs=256 \
; RUN:   -riscv-vortex-rwin-recolor=0 < %s | FileCheck %s
; Register window groups: the elements of an array held in registers (values
; with !alloca.slot, as SROA writes them) take their chunk's window. In @groups,
; slices 0..60 (chunk 0) go to window 7 (x224-x255) and slices 64..92 (chunk 1)
; to window 6 (x192-x223); a value computed only from one chunk's values joins
; it. An aggregate with fewer than 24 slices forms no group (@few), nor one
; whose values are combined more often with outside values than with each other
; (@external), nor any at 64 registers (one window above window zero). The window recoloring is off: on these small
; functions it rightly moves every value back to window 0.

; CHECK-LABEL: groups:
; CHECK-DAG:     addi x{{22[4-9]|2[3-5][0-9]}}, a0, 100
; CHECK-DAG:     addi x{{22[4-9]|2[3-5][0-9]}}, a0, 115
; CHECK-DAG:     xori x{{19[2-9]|20[0-9]|21[0-9]|22[0-3]}}, a0, 116
; CHECK-DAG:     xori x{{19[2-9]|20[0-9]|21[0-9]|22[0-3]}}, a0, 123
; CHECK-DAG:     xor x{{22[4-9]|2[3-5][0-9]}}, x{{22[4-9]|2[3-5][0-9]}}, x{{22[4-9]|2[3-5][0-9]}}
; CHECK-DAG:     or x{{19[2-9]|20[0-9]|21[0-9]|22[0-3]}}, x{{19[2-9]|20[0-9]|21[0-9]|22[0-3]}}, x{{19[2-9]|20[0-9]|21[0-9]|22[0-3]}}
; CHECK-LABEL: few:
; CHECK-NOT: x{{[0-9][0-9]+}}
; CHECK-LABEL: external:
; CHECK-NOT: x{{1[0-9][0-9]|2[0-9][0-9]}}
; CHECK-LABEL: .Lfunc_end2:

define void @groups(i32 %x, i32 %z, ptr %p) {
  %v0 = add i32 %x, 100, !alloca.slot !0
  %v1 = add i32 %x, 101, !alloca.slot !1
  %v2 = add i32 %x, 102, !alloca.slot !2
  %v3 = add i32 %x, 103, !alloca.slot !3
  %v4 = add i32 %x, 104, !alloca.slot !4
  %v5 = add i32 %x, 105, !alloca.slot !5
  %v6 = add i32 %x, 106, !alloca.slot !6
  %v7 = add i32 %x, 107, !alloca.slot !7
  %v8 = add i32 %x, 108, !alloca.slot !8
  %v9 = add i32 %x, 109, !alloca.slot !9
  %v10 = add i32 %x, 110, !alloca.slot !10
  %v11 = add i32 %x, 111, !alloca.slot !11
  %v12 = add i32 %x, 112, !alloca.slot !12
  %v13 = add i32 %x, 113, !alloca.slot !13
  %v14 = add i32 %x, 114, !alloca.slot !14
  %v15 = add i32 %x, 115, !alloca.slot !15
  %v16 = xor i32 %x, 116, !alloca.slot !16
  %v17 = xor i32 %x, 117, !alloca.slot !17
  %v18 = xor i32 %x, 118, !alloca.slot !18
  %v19 = xor i32 %x, 119, !alloca.slot !19
  %v20 = xor i32 %x, 120, !alloca.slot !20
  %v21 = xor i32 %x, 121, !alloca.slot !21
  %v22 = xor i32 %x, 122, !alloca.slot !22
  %v23 = xor i32 %x, 123, !alloca.slot !23
  %c0 = xor i32 %v0, %v1
  store volatile i32 %c0, ptr %p
  %c2 = xor i32 %v2, %v3
  store volatile i32 %c2, ptr %p
  %c4 = xor i32 %v4, %v5
  store volatile i32 %c4, ptr %p
  %c6 = xor i32 %v6, %v7
  store volatile i32 %c6, ptr %p
  %c8 = xor i32 %v8, %v9
  store volatile i32 %c8, ptr %p
  %c10 = xor i32 %v10, %v11
  store volatile i32 %c10, ptr %p
  %c12 = xor i32 %v12, %v13
  store volatile i32 %c12, ptr %p
  %c14 = xor i32 %v14, %v15
  store volatile i32 %c14, ptr %p
  %c16 = or i32 %v16, %v17
  store volatile i32 %c16, ptr %p
  %c18 = or i32 %v18, %v19
  store volatile i32 %c18, ptr %p
  %c20 = or i32 %v20, %v21
  store volatile i32 %c20, ptr %p
  %c22 = or i32 %v22, %v23
  store volatile i32 %c22, ptr %p
  ret void
}
define void @few(i32 %x, i32 %z, ptr %p) {
  %v0 = add i32 %x, 100, !alloca.slot !0
  %v1 = add i32 %x, 101, !alloca.slot !1
  %v2 = add i32 %x, 102, !alloca.slot !2
  %v3 = add i32 %x, 103, !alloca.slot !3
  %v4 = add i32 %x, 104, !alloca.slot !4
  %v5 = add i32 %x, 105, !alloca.slot !5
  %v6 = add i32 %x, 106, !alloca.slot !6
  %v7 = add i32 %x, 107, !alloca.slot !7
  %c0 = xor i32 %v0, %v1
  store volatile i32 %c0, ptr %p
  %c2 = xor i32 %v2, %v3
  store volatile i32 %c2, ptr %p
  %c4 = xor i32 %v4, %v5
  store volatile i32 %c4, ptr %p
  %c6 = xor i32 %v6, %v7
  store volatile i32 %c6, ptr %p
  ret void
}
define void @external(i32 %x, i32 %z, ptr %p) {
  %v0 = add i32 %x, 100, !alloca.slot !0
  %v1 = add i32 %x, 101, !alloca.slot !1
  %v2 = add i32 %x, 102, !alloca.slot !2
  %v3 = add i32 %x, 103, !alloca.slot !3
  %v4 = add i32 %x, 104, !alloca.slot !4
  %v5 = add i32 %x, 105, !alloca.slot !5
  %v6 = add i32 %x, 106, !alloca.slot !6
  %v7 = add i32 %x, 107, !alloca.slot !7
  %v8 = add i32 %x, 108, !alloca.slot !8
  %v9 = add i32 %x, 109, !alloca.slot !9
  %v10 = add i32 %x, 110, !alloca.slot !10
  %v11 = add i32 %x, 111, !alloca.slot !11
  %v12 = add i32 %x, 112, !alloca.slot !12
  %v13 = add i32 %x, 113, !alloca.slot !13
  %v14 = add i32 %x, 114, !alloca.slot !14
  %v15 = add i32 %x, 115, !alloca.slot !15
  %v16 = xor i32 %x, 116, !alloca.slot !16
  %v17 = xor i32 %x, 117, !alloca.slot !17
  %v18 = xor i32 %x, 118, !alloca.slot !18
  %v19 = xor i32 %x, 119, !alloca.slot !19
  %v20 = xor i32 %x, 120, !alloca.slot !20
  %v21 = xor i32 %x, 121, !alloca.slot !21
  %v22 = xor i32 %x, 122, !alloca.slot !22
  %v23 = xor i32 %x, 123, !alloca.slot !23
  %e0 = add i32 %v0, %z
  store volatile i32 %e0, ptr %p
  %e1 = add i32 %v1, %z
  store volatile i32 %e1, ptr %p
  %e2 = add i32 %v2, %z
  store volatile i32 %e2, ptr %p
  %e3 = add i32 %v3, %z
  store volatile i32 %e3, ptr %p
  %e4 = add i32 %v4, %z
  store volatile i32 %e4, ptr %p
  %e5 = add i32 %v5, %z
  store volatile i32 %e5, ptr %p
  %e6 = add i32 %v6, %z
  store volatile i32 %e6, ptr %p
  %e7 = add i32 %v7, %z
  store volatile i32 %e7, ptr %p
  %e8 = add i32 %v8, %z
  store volatile i32 %e8, ptr %p
  %e9 = add i32 %v9, %z
  store volatile i32 %e9, ptr %p
  %e10 = add i32 %v10, %z
  store volatile i32 %e10, ptr %p
  %e11 = add i32 %v11, %z
  store volatile i32 %e11, ptr %p
  %e12 = add i32 %v12, %z
  store volatile i32 %e12, ptr %p
  %e13 = add i32 %v13, %z
  store volatile i32 %e13, ptr %p
  %e14 = add i32 %v14, %z
  store volatile i32 %e14, ptr %p
  %e15 = add i32 %v15, %z
  store volatile i32 %e15, ptr %p
  %e16 = add i32 %v16, %z
  store volatile i32 %e16, ptr %p
  %e17 = add i32 %v17, %z
  store volatile i32 %e17, ptr %p
  %e18 = add i32 %v18, %z
  store volatile i32 %e18, ptr %p
  %e19 = add i32 %v19, %z
  store volatile i32 %e19, ptr %p
  %e20 = add i32 %v20, %z
  store volatile i32 %e20, ptr %p
  %e21 = add i32 %v21, %z
  store volatile i32 %e21, ptr %p
  %e22 = add i32 %v22, %z
  store volatile i32 %e22, ptr %p
  %e23 = add i32 %v23, %z
  store volatile i32 %e23, ptr %p
  ret void
}
!0 = !{i32 0, i32 0}
!1 = !{i32 0, i32 4}
!2 = !{i32 0, i32 8}
!3 = !{i32 0, i32 12}
!4 = !{i32 0, i32 16}
!5 = !{i32 0, i32 20}
!6 = !{i32 0, i32 24}
!7 = !{i32 0, i32 28}
!8 = !{i32 0, i32 32}
!9 = !{i32 0, i32 36}
!10 = !{i32 0, i32 40}
!11 = !{i32 0, i32 44}
!12 = !{i32 0, i32 48}
!13 = !{i32 0, i32 52}
!14 = !{i32 0, i32 56}
!15 = !{i32 0, i32 60}
!16 = !{i32 0, i32 64}
!17 = !{i32 0, i32 68}
!18 = !{i32 0, i32 72}
!19 = !{i32 0, i32 76}
!20 = !{i32 0, i32 80}
!21 = !{i32 0, i32 84}
!22 = !{i32 0, i32 88}
!23 = !{i32 0, i32 92}
