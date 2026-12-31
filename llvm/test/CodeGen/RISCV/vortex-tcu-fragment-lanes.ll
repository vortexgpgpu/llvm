; RUN: llc -mtriple=riscv32 -mattr=+zfinx,+xvortex,+xvortextcu \
; RUN:   -riscv-vortex-max-regs=256 -verify-machineinstrs < %s | FileCheck %s

; The fragments of a warp MMA built from the lanes of loaded vectors. A
; <8 x float> load is one group, 8-aligned (GPRG8); the A fragment of vx_wmma
; lives at 2 mod 4. Instruction selection builds each fragment from the
; loaded lanes themselves: joining the fragment with the loaded group would
; leave a value in the intersection of their classes, which is empty, so the
; group would be split and the fragment placed in another window. In the K
; loop A and B are loaded straight into their fragment registers, with no
; move.

declare { float, float, float, float, float, float, float, float } @llvm.riscv.vx.wmma8(float, float, float, float, float, float, float, float, float, float, float, float, float, float, float, float, float, float, float, float, float, float, float, float, i32, i32, i32)

define void @gemm_loop(ptr %a, ptr %b, ptr %c, i32 %n) {
;
; CHECK-LABEL: gemm_loop:
; CHECK:       .LBB0_1: # %loop
; CHECK-NOT:     mv
; CHECK:         lw x49, 28(a0)
; CHECK-NOT:     mv
; CHECK:         lw x42, 0(a0)
; CHECK-NEXT:    lw x59, 28(a1)
; CHECK-NOT:     mv
; CHECK:         lw x52, 0(a1)
; CHECK-NOT:     mv
; CHECK:         vx_wmma x32, x42, x52, 2, 0
; CHECK-NEXT:    vx_pred_n [[C:a[0-9]]], {{a[0-9]}}
; CHECK-NEXT:    beqz [[C]], .LBB0_1
entry:
  %cv = load <8 x float>, ptr %c, align 4
  %c0 = extractelement <8 x float> %cv, i32 0
  %c1 = extractelement <8 x float> %cv, i32 1
  %c2 = extractelement <8 x float> %cv, i32 2
  %c3 = extractelement <8 x float> %cv, i32 3
  %c4 = extractelement <8 x float> %cv, i32 4
  %c5 = extractelement <8 x float> %cv, i32 5
  %c6 = extractelement <8 x float> %cv, i32 6
  %c7 = extractelement <8 x float> %cv, i32 7
  br label %loop

loop:
  %i = phi i32 [ 0, %entry ], [ %i.next, %loop ]
  %acc0 = phi float [ %c0, %entry ], [ %d0, %loop ]
  %acc1 = phi float [ %c1, %entry ], [ %d1, %loop ]
  %acc2 = phi float [ %c2, %entry ], [ %d2, %loop ]
  %acc3 = phi float [ %c3, %entry ], [ %d3, %loop ]
  %acc4 = phi float [ %c4, %entry ], [ %d4, %loop ]
  %acc5 = phi float [ %c5, %entry ], [ %d5, %loop ]
  %acc6 = phi float [ %c6, %entry ], [ %d6, %loop ]
  %acc7 = phi float [ %c7, %entry ], [ %d7, %loop ]
  %ai = getelementptr <8 x float>, ptr %a, i32 %i
  %bi = getelementptr <8 x float>, ptr %b, i32 %i
  %xv = load <8 x float>, ptr %ai, align 4
  %x0 = extractelement <8 x float> %xv, i32 0
  %x1 = extractelement <8 x float> %xv, i32 1
  %x2 = extractelement <8 x float> %xv, i32 2
  %x3 = extractelement <8 x float> %xv, i32 3
  %x4 = extractelement <8 x float> %xv, i32 4
  %x5 = extractelement <8 x float> %xv, i32 5
  %x6 = extractelement <8 x float> %xv, i32 6
  %x7 = extractelement <8 x float> %xv, i32 7
  %yv = load <8 x float>, ptr %bi, align 4
  %y0 = extractelement <8 x float> %yv, i32 0
  %y1 = extractelement <8 x float> %yv, i32 1
  %y2 = extractelement <8 x float> %yv, i32 2
  %y3 = extractelement <8 x float> %yv, i32 3
  %y4 = extractelement <8 x float> %yv, i32 4
  %y5 = extractelement <8 x float> %yv, i32 5
  %y6 = extractelement <8 x float> %yv, i32 6
  %y7 = extractelement <8 x float> %yv, i32 7
  %r = call { float, float, float, float, float, float, float, float } @llvm.riscv.vx.wmma8(float %acc0, float %acc1, float %acc2, float %acc3, float %acc4, float %acc5, float %acc6, float %acc7, float %x0, float %x1, float %x2, float %x3, float %x4, float %x5, float %x6, float %x7, float %y0, float %y1, float %y2, float %y3, float %y4, float %y5, float %y6, float %y7, i32 0, i32 2, i32 0)
  %d0 = extractvalue { float, float, float, float, float, float, float, float } %r, 0
  %d1 = extractvalue { float, float, float, float, float, float, float, float } %r, 1
  %d2 = extractvalue { float, float, float, float, float, float, float, float } %r, 2
  %d3 = extractvalue { float, float, float, float, float, float, float, float } %r, 3
  %d4 = extractvalue { float, float, float, float, float, float, float, float } %r, 4
  %d5 = extractvalue { float, float, float, float, float, float, float, float } %r, 5
  %d6 = extractvalue { float, float, float, float, float, float, float, float } %r, 6
  %d7 = extractvalue { float, float, float, float, float, float, float, float } %r, 7
  %i.next = add i32 %i, 1
  %done = icmp eq i32 %i.next, %n
  br i1 %done, label %exit, label %loop

exit:
  %dv0 = insertelement <8 x float> poison, float %d0, i32 0
  %dv1 = insertelement <8 x float> %dv0, float %d1, i32 1
  %dv2 = insertelement <8 x float> %dv1, float %d2, i32 2
  %dv3 = insertelement <8 x float> %dv2, float %d3, i32 3
  %dv4 = insertelement <8 x float> %dv3, float %d4, i32 4
  %dv5 = insertelement <8 x float> %dv4, float %d5, i32 5
  %dv6 = insertelement <8 x float> %dv5, float %d6, i32 6
  %dv7 = insertelement <8 x float> %dv6, float %d7, i32 7
  store <8 x float> %dv7, ptr %c, align 4
  ret void
}
