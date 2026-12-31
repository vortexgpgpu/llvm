; RUN: llc -mtriple=riscv32 -mattr=+zfinx,+xvortex,+xvortextcu \
; RUN:   -riscv-vortex-max-regs=64 -verify-machineinstrs < %s | FileCheck %s

; A fragment that vx_ldm loads goes to vx_wmma's A operand where it lands:
; the 8-register vx_ldm takes any even base of a window, like the A operand
; (2 mod 4), and the group the value type gives 8-aligned is widened to it,
; so no register moves sit between them. A group that meets no such operand
; keeps the 8-aligned class (vortex-ldm-stm.ll @move8 and @high,
; vortex-reg-tuples-int.ll @add8).

declare <8 x i32> @llvm.riscv.vx.ldm.v8i32.v4i32(<4 x i32>, i32 immarg)
declare void @llvm.riscv.vx.stm.v8i32.v4i32(<8 x i32>, <4 x i32>, i32 immarg)
declare { float, float, float, float, float, float, float, float } @llvm.riscv.vx.wmma8(float, float, float, float, float, float, float, float, float, float, float, float, float, float, float, float, float, float, float, float, float, float, float, float, i32, i32, i32)

define void @ldm_a(<4 x i32> %asrc, ptr %b, ptr %c) {
; CHECK-LABEL: ldm_a:
; CHECK:       vx_ldm [[A:x[0-9]+]], 36(
; CHECK-NOT:   mv
; CHECK:       vx_wmma {{x[0-9]+}}, [[A]], {{x[0-9]+}}, 2, 0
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
  %af = call <8 x i32> @llvm.riscv.vx.ldm.v8i32.v4i32(<4 x i32> %asrc, i32 36)
  %av = bitcast <8 x i32> %af to <8 x float>
  %x0 = extractelement <8 x float> %av, i32 0
  %x1 = extractelement <8 x float> %av, i32 1
  %x2 = extractelement <8 x float> %av, i32 2
  %x3 = extractelement <8 x float> %av, i32 3
  %x4 = extractelement <8 x float> %av, i32 4
  %x5 = extractelement <8 x float> %av, i32 5
  %x6 = extractelement <8 x float> %av, i32 6
  %x7 = extractelement <8 x float> %av, i32 7
  %yv = load <8 x float>, ptr %b, align 4
  %y0 = extractelement <8 x float> %yv, i32 0
  %y1 = extractelement <8 x float> %yv, i32 1
  %y2 = extractelement <8 x float> %yv, i32 2
  %y3 = extractelement <8 x float> %yv, i32 3
  %y4 = extractelement <8 x float> %yv, i32 4
  %y5 = extractelement <8 x float> %yv, i32 5
  %y6 = extractelement <8 x float> %yv, i32 6
  %y7 = extractelement <8 x float> %yv, i32 7
  %r = call { float, float, float, float, float, float, float, float } @llvm.riscv.vx.wmma8(float %c0, float %c1, float %c2, float %c3, float %c4, float %c5, float %c6, float %c7, float %x0, float %x1, float %x2, float %x3, float %x4, float %x5, float %x6, float %x7, float %y0, float %y1, float %y2, float %y3, float %y4, float %y5, float %y6, float %y7, i32 0, i32 2, i32 0)
  %d0 = extractvalue { float, float, float, float, float, float, float, float } %r, 0
  %d1 = extractvalue { float, float, float, float, float, float, float, float } %r, 1
  %d2 = extractvalue { float, float, float, float, float, float, float, float } %r, 2
  %d3 = extractvalue { float, float, float, float, float, float, float, float } %r, 3
  %d4 = extractvalue { float, float, float, float, float, float, float, float } %r, 4
  %d5 = extractvalue { float, float, float, float, float, float, float, float } %r, 5
  %d6 = extractvalue { float, float, float, float, float, float, float, float } %r, 6
  %d7 = extractvalue { float, float, float, float, float, float, float, float } %r, 7
  %p0 = getelementptr float, ptr %c, i32 0
  store float %d0, ptr %p0, align 4
  %p1 = getelementptr float, ptr %c, i32 1
  store float %d1, ptr %p1, align 4
  %p2 = getelementptr float, ptr %c, i32 2
  store float %d2, ptr %p2, align 4
  %p3 = getelementptr float, ptr %c, i32 3
  store float %d3, ptr %p3, align 4
  %p4 = getelementptr float, ptr %c, i32 4
  store float %d4, ptr %p4, align 4
  %p5 = getelementptr float, ptr %c, i32 5
  store float %d5, ptr %p5, align 4
  %p6 = getelementptr float, ptr %c, i32 6
  store float %d6, ptr %p6, align 4
  %p7 = getelementptr float, ptr %c, i32 7
  store float %d7, ptr %p7, align 4
  ret void
}

; A fragment carried around a loop by a PHI (stored at the top of the next
; iteration) is widened with the PHI, so the vx_ldm, the PHI and the vx_wmma
; A operand share one group: no moves in the loop.
define void @ldm_a_phi(<4 x i32> %asrc, ptr %b, ptr %c, i32 %n) {
; CHECK-LABEL: ldm_a_phi:
; CHECK:       vx_ldm [[A:[a-z]+[0-9]+]], 4(
; CHECK:       # %loop
; CHECK:       vx_stm [[A]], 4(
; CHECK-NOT:   mv
; CHECK:       vx_ldm [[A]], 36(
; CHECK-NOT:   mv
; CHECK:       vx_wmma {{x[0-9]+}}, [[A]], {{x[0-9]+}}, 2, 0
; CHECK-NOT:   mv
; CHECK:       bnez
entry:
  %af0 = call <8 x i32> @llvm.riscv.vx.ldm.v8i32.v4i32(<4 x i32> %asrc, i32 4)
  br label %loop
loop:
  %i = phi i32 [0, %entry], [%i1, %loop]
  %afp = phi <8 x i32> [%af0, %entry], [%af, %loop]
  call void @llvm.riscv.vx.stm.v8i32.v4i32(<8 x i32> %afp, <4 x i32> %asrc, i32 4)
  %cv = load <8 x float>, ptr %c, align 4
  %c0 = extractelement <8 x float> %cv, i32 0
  %c1 = extractelement <8 x float> %cv, i32 1
  %c2 = extractelement <8 x float> %cv, i32 2
  %c3 = extractelement <8 x float> %cv, i32 3
  %c4 = extractelement <8 x float> %cv, i32 4
  %c5 = extractelement <8 x float> %cv, i32 5
  %c6 = extractelement <8 x float> %cv, i32 6
  %c7 = extractelement <8 x float> %cv, i32 7
  %af = call <8 x i32> @llvm.riscv.vx.ldm.v8i32.v4i32(<4 x i32> %asrc, i32 36)
  %av = bitcast <8 x i32> %af to <8 x float>
  %x0 = extractelement <8 x float> %av, i32 0
  %x1 = extractelement <8 x float> %av, i32 1
  %x2 = extractelement <8 x float> %av, i32 2
  %x3 = extractelement <8 x float> %av, i32 3
  %x4 = extractelement <8 x float> %av, i32 4
  %x5 = extractelement <8 x float> %av, i32 5
  %x6 = extractelement <8 x float> %av, i32 6
  %x7 = extractelement <8 x float> %av, i32 7
  %yv = load <8 x float>, ptr %b, align 4
  %y0 = extractelement <8 x float> %yv, i32 0
  %y1 = extractelement <8 x float> %yv, i32 1
  %y2 = extractelement <8 x float> %yv, i32 2
  %y3 = extractelement <8 x float> %yv, i32 3
  %y4 = extractelement <8 x float> %yv, i32 4
  %y5 = extractelement <8 x float> %yv, i32 5
  %y6 = extractelement <8 x float> %yv, i32 6
  %y7 = extractelement <8 x float> %yv, i32 7
  %r = call { float, float, float, float, float, float, float, float } @llvm.riscv.vx.wmma8(float %c0, float %c1, float %c2, float %c3, float %c4, float %c5, float %c6, float %c7, float %x0, float %x1, float %x2, float %x3, float %x4, float %x5, float %x6, float %x7, float %y0, float %y1, float %y2, float %y3, float %y4, float %y5, float %y6, float %y7, i32 0, i32 2, i32 0)
  %d0 = extractvalue { float, float, float, float, float, float, float, float } %r, 0
  %d1 = extractvalue { float, float, float, float, float, float, float, float } %r, 1
  %d2 = extractvalue { float, float, float, float, float, float, float, float } %r, 2
  %d3 = extractvalue { float, float, float, float, float, float, float, float } %r, 3
  %d4 = extractvalue { float, float, float, float, float, float, float, float } %r, 4
  %d5 = extractvalue { float, float, float, float, float, float, float, float } %r, 5
  %d6 = extractvalue { float, float, float, float, float, float, float, float } %r, 6
  %d7 = extractvalue { float, float, float, float, float, float, float, float } %r, 7
  %p0 = getelementptr float, ptr %c, i32 0
  store float %d0, ptr %p0, align 4
  %p1 = getelementptr float, ptr %c, i32 1
  store float %d1, ptr %p1, align 4
  %p2 = getelementptr float, ptr %c, i32 2
  store float %d2, ptr %p2, align 4
  %p3 = getelementptr float, ptr %c, i32 3
  store float %d3, ptr %p3, align 4
  %p4 = getelementptr float, ptr %c, i32 4
  store float %d4, ptr %p4, align 4
  %p5 = getelementptr float, ptr %c, i32 5
  store float %d5, ptr %p5, align 4
  %p6 = getelementptr float, ptr %c, i32 6
  store float %d6, ptr %p6, align 4
  %p7 = getelementptr float, ptr %c, i32 7
  store float %d7, ptr %p7, align 4
  %i1 = add i32 %i, 1
  %cc = icmp slt i32 %i1, %n
  br i1 %cc, label %loop, label %exit
exit:
  call void @llvm.riscv.vx.stm.v8i32.v4i32(<8 x i32> %af, <4 x i32> %asrc, i32 36)
  ret void
}



; Double buffering: the vx_wmma reads the fragment the previous iteration
; loaded while the next one is loaded, so the two are live at once and one
; copy per register stays. The loaded group is not widened with the PHI:
; that would not save the copy and makes the allocator spill.
define void @ldm_a_dbuf(<4 x i32> %asrc, ptr %b, ptr %c, i32 %n) {
; CHECK-LABEL: ldm_a_dbuf:
; CHECK:       # %loop
; CHECK-NOT:   Folded
; CHECK-COUNT-8: mv x{{[0-9]+}}, {{[as][0-9]}}
; CHECK-NOT:   Folded
; CHECK:       vx_wmma
; CHECK-NOT:   Folded
; CHECK:       bnez
entry:
  %af0 = call <8 x i32> @llvm.riscv.vx.ldm.v8i32.v4i32(<4 x i32> %asrc, i32 4)
  br label %loop
loop:
  %i = phi i32 [0, %entry], [%i1, %loop]
  %afp = phi <8 x i32> [%af0, %entry], [%af, %loop]
  %cv = load <8 x float>, ptr %c, align 4
  %c0 = extractelement <8 x float> %cv, i32 0
  %c1 = extractelement <8 x float> %cv, i32 1
  %c2 = extractelement <8 x float> %cv, i32 2
  %c3 = extractelement <8 x float> %cv, i32 3
  %c4 = extractelement <8 x float> %cv, i32 4
  %c5 = extractelement <8 x float> %cv, i32 5
  %c6 = extractelement <8 x float> %cv, i32 6
  %c7 = extractelement <8 x float> %cv, i32 7
  %af = call <8 x i32> @llvm.riscv.vx.ldm.v8i32.v4i32(<4 x i32> %asrc, i32 36)
  %av = bitcast <8 x i32> %afp to <8 x float>
  %x0 = extractelement <8 x float> %av, i32 0
  %x1 = extractelement <8 x float> %av, i32 1
  %x2 = extractelement <8 x float> %av, i32 2
  %x3 = extractelement <8 x float> %av, i32 3
  %x4 = extractelement <8 x float> %av, i32 4
  %x5 = extractelement <8 x float> %av, i32 5
  %x6 = extractelement <8 x float> %av, i32 6
  %x7 = extractelement <8 x float> %av, i32 7
  %yv = load <8 x float>, ptr %b, align 4
  %y0 = extractelement <8 x float> %yv, i32 0
  %y1 = extractelement <8 x float> %yv, i32 1
  %y2 = extractelement <8 x float> %yv, i32 2
  %y3 = extractelement <8 x float> %yv, i32 3
  %y4 = extractelement <8 x float> %yv, i32 4
  %y5 = extractelement <8 x float> %yv, i32 5
  %y6 = extractelement <8 x float> %yv, i32 6
  %y7 = extractelement <8 x float> %yv, i32 7
  %r = call { float, float, float, float, float, float, float, float } @llvm.riscv.vx.wmma8(float %c0, float %c1, float %c2, float %c3, float %c4, float %c5, float %c6, float %c7, float %x0, float %x1, float %x2, float %x3, float %x4, float %x5, float %x6, float %x7, float %y0, float %y1, float %y2, float %y3, float %y4, float %y5, float %y6, float %y7, i32 0, i32 2, i32 0)
  %d0 = extractvalue { float, float, float, float, float, float, float, float } %r, 0
  %d1 = extractvalue { float, float, float, float, float, float, float, float } %r, 1
  %d2 = extractvalue { float, float, float, float, float, float, float, float } %r, 2
  %d3 = extractvalue { float, float, float, float, float, float, float, float } %r, 3
  %d4 = extractvalue { float, float, float, float, float, float, float, float } %r, 4
  %d5 = extractvalue { float, float, float, float, float, float, float, float } %r, 5
  %d6 = extractvalue { float, float, float, float, float, float, float, float } %r, 6
  %d7 = extractvalue { float, float, float, float, float, float, float, float } %r, 7
  %p0 = getelementptr float, ptr %c, i32 0
  store float %d0, ptr %p0, align 4
  %p1 = getelementptr float, ptr %c, i32 1
  store float %d1, ptr %p1, align 4
  %p2 = getelementptr float, ptr %c, i32 2
  store float %d2, ptr %p2, align 4
  %p3 = getelementptr float, ptr %c, i32 3
  store float %d3, ptr %p3, align 4
  %p4 = getelementptr float, ptr %c, i32 4
  store float %d4, ptr %p4, align 4
  %p5 = getelementptr float, ptr %c, i32 5
  store float %d5, ptr %p5, align 4
  %p6 = getelementptr float, ptr %c, i32 6
  store float %d6, ptr %p6, align 4
  %p7 = getelementptr float, ptr %c, i32 7
  store float %d7, ptr %p7, align 4
  %i1 = add i32 %i, 1
  %cc = icmp slt i32 %i1, %n
  br i1 %cc, label %loop, label %exit
exit:
  call void @llvm.riscv.vx.stm.v8i32.v4i32(<8 x i32> %af, <4 x i32> %asrc, i32 36)
  ret void
}
