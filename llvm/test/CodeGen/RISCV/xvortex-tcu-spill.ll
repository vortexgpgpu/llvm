; RUN: llc -mtriple=riscv32 -mattr=+xvortex,+zfinx,+zhinx,+xvortextcu \
; RUN:   -riscv-vortex-max-regs=64 -verify-machineinstrs < %s | FileCheck %s
; RUN: llc -mtriple=riscv32 -mattr=+xvortex,+zfinx,+zhinx,+xvortextcu \
; RUN:   -riscv-vortex-max-regs=64 -verify-machineinstrs \
; RUN:   -stop-before=riscv-expand-pseudo < %s | FileCheck %s --check-prefix=MIR

; WGMMA accumulators are register groups vx_wgmma names, so at 64 registers
; three 16-register accumulators live in their own aligned groups (x16, x32,
; x48) with no spill. A fourth does not fit: the groups that do not are
; spilled and reloaded by one pseudo through register allocation, so a live
; interval stays one def or use; the pseudo becomes one word access per
; register after allocation.

; CHECK-LABEL: three:
; CHECK:       .LBB0_1:
; CHECK-NOT:     {{lw|sw}} {{.*}}(sp)
; CHECK:         vx_wgmma
; CHECK-NOT:     {{lw|sw}} {{.*}}(sp)
; CHECK:         vx_wgmma
; CHECK-NOT:     {{lw|sw}} {{.*}}(sp)
; CHECK:         vx_wgmma
; CHECK-NOT:     {{lw|sw}} {{.*}}(sp)
; CHECK:         bnez

; MIR-LABEL: name: four
; MIR-LABEL:   bb.1.loop:
; MIR:         = PseudoVX_GPRG16_RELOAD $x2
; MIR-NEXT:    = VX_WGMMA_SS16
; MIR-NEXT:    PseudoVX_GPRG16_SPILL
; MIR-NOT:     LW_INX %stack

define void @three(ptr %p, i32 %a, i32 %b0, i32 %b1, i32 %b2, i32 %n) {
entry:
  br label %loop
loop:
  %i = phi i32 [ 0, %entry ], [ %i1, %loop ]
  %c0 = phi <16 x float> [ zeroinitializer, %entry ], [ %d0, %loop ]
  %c1 = phi <16 x float> [ zeroinitializer, %entry ], [ %d1, %loop ]
  %c2 = phi <16 x float> [ zeroinitializer, %entry ], [ %d2, %loop ]
  %d0 = call <16 x float> @llvm.riscv.vx.wgmma.ss.v16f32(<16 x float> %c0, i32 %a, i32 %b0, i32 1, i32 0, i32 0)
  %d1 = call <16 x float> @llvm.riscv.vx.wgmma.ss.v16f32(<16 x float> %c1, i32 %a, i32 %b1, i32 1, i32 0, i32 0)
  %d2 = call <16 x float> @llvm.riscv.vx.wgmma.ss.v16f32(<16 x float> %c2, i32 %a, i32 %b2, i32 1, i32 0, i32 0)
  %i1 = add i32 %i, 1
  %cc = icmp ult i32 %i1, %n
  br i1 %cc, label %loop, label %exit
exit:
  store <16 x float> %d0, ptr %p
  %p1 = getelementptr <16 x float>, ptr %p, i32 1
  store <16 x float> %d1, ptr %p1
  %p2 = getelementptr <16 x float>, ptr %p, i32 2
  store <16 x float> %d2, ptr %p2
  ret void
}

define void @four(ptr %p, i32 %a, i32 %b0, i32 %b1, i32 %b2, i32 %b3, i32 %n) {
entry:
  br label %loop
loop:
  %i = phi i32 [ 0, %entry ], [ %i1, %loop ]
  %c0 = phi <16 x float> [ zeroinitializer, %entry ], [ %d0, %loop ]
  %c1 = phi <16 x float> [ zeroinitializer, %entry ], [ %d1, %loop ]
  %c2 = phi <16 x float> [ zeroinitializer, %entry ], [ %d2, %loop ]
  %c3 = phi <16 x float> [ zeroinitializer, %entry ], [ %d3, %loop ]
  %d0 = call <16 x float> @llvm.riscv.vx.wgmma.ss.v16f32(<16 x float> %c0, i32 %a, i32 %b0, i32 1, i32 0, i32 0)
  %d1 = call <16 x float> @llvm.riscv.vx.wgmma.ss.v16f32(<16 x float> %c1, i32 %a, i32 %b1, i32 1, i32 0, i32 0)
  %d2 = call <16 x float> @llvm.riscv.vx.wgmma.ss.v16f32(<16 x float> %c2, i32 %a, i32 %b2, i32 1, i32 0, i32 0)
  %d3 = call <16 x float> @llvm.riscv.vx.wgmma.ss.v16f32(<16 x float> %c3, i32 %a, i32 %b3, i32 1, i32 0, i32 0)
  %i1 = add i32 %i, 1
  %cc = icmp ult i32 %i1, %n
  br i1 %cc, label %loop, label %exit
exit:
  store <16 x float> %d0, ptr %p
  %p1 = getelementptr <16 x float>, ptr %p, i32 1
  store <16 x float> %d1, ptr %p1
  %p2 = getelementptr <16 x float>, ptr %p, i32 2
  store <16 x float> %d2, ptr %p2
  %p3 = getelementptr <16 x float>, ptr %p, i32 3
  store <16 x float> %d3, ptr %p3
  ret void
}

declare <16 x float> @llvm.riscv.vx.wgmma.ss.v16f32(<16 x float>, i32, i32, i32, i32, i32)
