; RUN: llc -mtriple=riscv64 -mattr=+xvortex,+zdinx,+zhinx,+xvortextcu \
; RUN:   -riscv-vortex-max-regs=64 -verify-machineinstrs < %s | FileCheck %s
; RUN: llc -mtriple=riscv64 -mattr=+xvortex,+zdinx,+zhinx,+xvortextcu \
; RUN:   -riscv-vortex-max-regs=64 -verify-machineinstrs \
; RUN:   -stop-before=riscv-expand-pseudo < %s | FileCheck %s --check-prefix=MIR

; Ten packed A fragments (quads at 2 mod 4) loaded ahead of a chain of ten
; vx_wmma8p: at 64 registers they do not all fit, so some are spilled. A quad
; is spilled and reloaded whole by one pseudo, and reloaded into a quad at 2
; mod 4 that the MMA reads in place; after allocation the pseudo becomes one
; doubleword access per register.

; MIR-LABEL: name: spill
; MIR:         PseudoVX_GPRG4_SPILL killed renamable $[[S:x(34|38|42|46|50|54|58)]]_x{{[0-9]+}}_x{{[0-9]+}}_x{{[0-9]+}}, $x2, [[OFF:[0-9]+]] :: (store (s256)
; MIR:         renamable $[[R:x(34|38|42|46|50|54|58)_x[0-9]+_x[0-9]+_x[0-9]+]] = PseudoVX_GPRG4_RELOAD $x2, [[OFF]] :: (load (s256)
; MIR-NEXT:    VX_WMMA_P killed renamable $x{{[0-9_x]+}}, killed renamable $[[R]], renamable $x{{[0-9_x]+}}, 1, 0

; CHECK-LABEL: spill:
; CHECK:         sd x{{(34|38|42|46|50|54|58)}}, {{[0-9]+}}(sp) # 8-byte Folded Spill
; CHECK:         ld [[R:x(34|38|42|46|50|54|58)]], {{[0-9]+}}(sp) # 8-byte Folded Reload
; CHECK-NEXT:    ld x{{[0-9]+}}, {{[0-9]+}}(sp) # 8-byte Folded Reload
; CHECK-NEXT:    ld x{{[0-9]+}}, {{[0-9]+}}(sp) # 8-byte Folded Reload
; CHECK-NEXT:    ld x{{[0-9]+}}, {{[0-9]+}}(sp) # 8-byte Folded Reload
; CHECK-NOT:     {{ld|sd}}
; CHECK:         vx_wmma {{[a-z0-9]+}}, [[R]], x{{(32|36|40|44|48|52|56|60)}}, 1, 0

declare <4 x i64> @llvm.riscv.vx.ldm.v4i64.v2i64(<2 x i64>, i32 immarg)
declare { i64, i64, i64, i64 } @llvm.riscv.vx.wmma8p(i64, i64, i64, i64, i64, i64, i64, i64, i64, i64, i64, i64, i32, i32, i32)
define { i64, i64, i64, i64 } @spill(<2 x i64> %g, i64 %c0, i64 %c1, i64 %c2, i64 %c3, i64 %b0, i64 %b1, i64 %b2, i64 %b3) {
  %a0 = call <4 x i64> @llvm.riscv.vx.ldm.v4i64.v2i64(<2 x i64> %g, i32 0)
  %a1 = call <4 x i64> @llvm.riscv.vx.ldm.v4i64.v2i64(<2 x i64> %g, i32 8)
  %a2 = call <4 x i64> @llvm.riscv.vx.ldm.v4i64.v2i64(<2 x i64> %g, i32 16)
  %a3 = call <4 x i64> @llvm.riscv.vx.ldm.v4i64.v2i64(<2 x i64> %g, i32 24)
  %a4 = call <4 x i64> @llvm.riscv.vx.ldm.v4i64.v2i64(<2 x i64> %g, i32 32)
  %a5 = call <4 x i64> @llvm.riscv.vx.ldm.v4i64.v2i64(<2 x i64> %g, i32 40)
  %a6 = call <4 x i64> @llvm.riscv.vx.ldm.v4i64.v2i64(<2 x i64> %g, i32 48)
  %a7 = call <4 x i64> @llvm.riscv.vx.ldm.v4i64.v2i64(<2 x i64> %g, i32 56)
  %a8 = call <4 x i64> @llvm.riscv.vx.ldm.v4i64.v2i64(<2 x i64> %g, i32 64)
  %a9 = call <4 x i64> @llvm.riscv.vx.ldm.v4i64.v2i64(<2 x i64> %g, i32 72)
  %a0_0 = extractelement <4 x i64> %a0, i32 0
  %a0_1 = extractelement <4 x i64> %a0, i32 1
  %a0_2 = extractelement <4 x i64> %a0, i32 2
  %a0_3 = extractelement <4 x i64> %a0, i32 3
  %d0 = call { i64, i64, i64, i64 } @llvm.riscv.vx.wmma8p(i64 %c0, i64 %c1, i64 %c2, i64 %c3, i64 %a0_0, i64 %a0_1, i64 %a0_2, i64 %a0_3, i64 %b0, i64 %b1, i64 %b2, i64 %b3, i32 0, i32 1, i32 0)
  %d0_0 = extractvalue { i64, i64, i64, i64 } %d0, 0
  %d0_1 = extractvalue { i64, i64, i64, i64 } %d0, 1
  %d0_2 = extractvalue { i64, i64, i64, i64 } %d0, 2
  %d0_3 = extractvalue { i64, i64, i64, i64 } %d0, 3
  %a1_0 = extractelement <4 x i64> %a1, i32 0
  %a1_1 = extractelement <4 x i64> %a1, i32 1
  %a1_2 = extractelement <4 x i64> %a1, i32 2
  %a1_3 = extractelement <4 x i64> %a1, i32 3
  %d1 = call { i64, i64, i64, i64 } @llvm.riscv.vx.wmma8p(i64 %d0_0, i64 %d0_1, i64 %d0_2, i64 %d0_3, i64 %a1_0, i64 %a1_1, i64 %a1_2, i64 %a1_3, i64 %b0, i64 %b1, i64 %b2, i64 %b3, i32 0, i32 1, i32 0)
  %d1_0 = extractvalue { i64, i64, i64, i64 } %d1, 0
  %d1_1 = extractvalue { i64, i64, i64, i64 } %d1, 1
  %d1_2 = extractvalue { i64, i64, i64, i64 } %d1, 2
  %d1_3 = extractvalue { i64, i64, i64, i64 } %d1, 3
  %a2_0 = extractelement <4 x i64> %a2, i32 0
  %a2_1 = extractelement <4 x i64> %a2, i32 1
  %a2_2 = extractelement <4 x i64> %a2, i32 2
  %a2_3 = extractelement <4 x i64> %a2, i32 3
  %d2 = call { i64, i64, i64, i64 } @llvm.riscv.vx.wmma8p(i64 %d1_0, i64 %d1_1, i64 %d1_2, i64 %d1_3, i64 %a2_0, i64 %a2_1, i64 %a2_2, i64 %a2_3, i64 %b0, i64 %b1, i64 %b2, i64 %b3, i32 0, i32 1, i32 0)
  %d2_0 = extractvalue { i64, i64, i64, i64 } %d2, 0
  %d2_1 = extractvalue { i64, i64, i64, i64 } %d2, 1
  %d2_2 = extractvalue { i64, i64, i64, i64 } %d2, 2
  %d2_3 = extractvalue { i64, i64, i64, i64 } %d2, 3
  %a3_0 = extractelement <4 x i64> %a3, i32 0
  %a3_1 = extractelement <4 x i64> %a3, i32 1
  %a3_2 = extractelement <4 x i64> %a3, i32 2
  %a3_3 = extractelement <4 x i64> %a3, i32 3
  %d3 = call { i64, i64, i64, i64 } @llvm.riscv.vx.wmma8p(i64 %d2_0, i64 %d2_1, i64 %d2_2, i64 %d2_3, i64 %a3_0, i64 %a3_1, i64 %a3_2, i64 %a3_3, i64 %b0, i64 %b1, i64 %b2, i64 %b3, i32 0, i32 1, i32 0)
  %d3_0 = extractvalue { i64, i64, i64, i64 } %d3, 0
  %d3_1 = extractvalue { i64, i64, i64, i64 } %d3, 1
  %d3_2 = extractvalue { i64, i64, i64, i64 } %d3, 2
  %d3_3 = extractvalue { i64, i64, i64, i64 } %d3, 3
  %a4_0 = extractelement <4 x i64> %a4, i32 0
  %a4_1 = extractelement <4 x i64> %a4, i32 1
  %a4_2 = extractelement <4 x i64> %a4, i32 2
  %a4_3 = extractelement <4 x i64> %a4, i32 3
  %d4 = call { i64, i64, i64, i64 } @llvm.riscv.vx.wmma8p(i64 %d3_0, i64 %d3_1, i64 %d3_2, i64 %d3_3, i64 %a4_0, i64 %a4_1, i64 %a4_2, i64 %a4_3, i64 %b0, i64 %b1, i64 %b2, i64 %b3, i32 0, i32 1, i32 0)
  %d4_0 = extractvalue { i64, i64, i64, i64 } %d4, 0
  %d4_1 = extractvalue { i64, i64, i64, i64 } %d4, 1
  %d4_2 = extractvalue { i64, i64, i64, i64 } %d4, 2
  %d4_3 = extractvalue { i64, i64, i64, i64 } %d4, 3
  %a5_0 = extractelement <4 x i64> %a5, i32 0
  %a5_1 = extractelement <4 x i64> %a5, i32 1
  %a5_2 = extractelement <4 x i64> %a5, i32 2
  %a5_3 = extractelement <4 x i64> %a5, i32 3
  %d5 = call { i64, i64, i64, i64 } @llvm.riscv.vx.wmma8p(i64 %d4_0, i64 %d4_1, i64 %d4_2, i64 %d4_3, i64 %a5_0, i64 %a5_1, i64 %a5_2, i64 %a5_3, i64 %b0, i64 %b1, i64 %b2, i64 %b3, i32 0, i32 1, i32 0)
  %d5_0 = extractvalue { i64, i64, i64, i64 } %d5, 0
  %d5_1 = extractvalue { i64, i64, i64, i64 } %d5, 1
  %d5_2 = extractvalue { i64, i64, i64, i64 } %d5, 2
  %d5_3 = extractvalue { i64, i64, i64, i64 } %d5, 3
  %a6_0 = extractelement <4 x i64> %a6, i32 0
  %a6_1 = extractelement <4 x i64> %a6, i32 1
  %a6_2 = extractelement <4 x i64> %a6, i32 2
  %a6_3 = extractelement <4 x i64> %a6, i32 3
  %d6 = call { i64, i64, i64, i64 } @llvm.riscv.vx.wmma8p(i64 %d5_0, i64 %d5_1, i64 %d5_2, i64 %d5_3, i64 %a6_0, i64 %a6_1, i64 %a6_2, i64 %a6_3, i64 %b0, i64 %b1, i64 %b2, i64 %b3, i32 0, i32 1, i32 0)
  %d6_0 = extractvalue { i64, i64, i64, i64 } %d6, 0
  %d6_1 = extractvalue { i64, i64, i64, i64 } %d6, 1
  %d6_2 = extractvalue { i64, i64, i64, i64 } %d6, 2
  %d6_3 = extractvalue { i64, i64, i64, i64 } %d6, 3
  %a7_0 = extractelement <4 x i64> %a7, i32 0
  %a7_1 = extractelement <4 x i64> %a7, i32 1
  %a7_2 = extractelement <4 x i64> %a7, i32 2
  %a7_3 = extractelement <4 x i64> %a7, i32 3
  %d7 = call { i64, i64, i64, i64 } @llvm.riscv.vx.wmma8p(i64 %d6_0, i64 %d6_1, i64 %d6_2, i64 %d6_3, i64 %a7_0, i64 %a7_1, i64 %a7_2, i64 %a7_3, i64 %b0, i64 %b1, i64 %b2, i64 %b3, i32 0, i32 1, i32 0)
  %d7_0 = extractvalue { i64, i64, i64, i64 } %d7, 0
  %d7_1 = extractvalue { i64, i64, i64, i64 } %d7, 1
  %d7_2 = extractvalue { i64, i64, i64, i64 } %d7, 2
  %d7_3 = extractvalue { i64, i64, i64, i64 } %d7, 3
  %a8_0 = extractelement <4 x i64> %a8, i32 0
  %a8_1 = extractelement <4 x i64> %a8, i32 1
  %a8_2 = extractelement <4 x i64> %a8, i32 2
  %a8_3 = extractelement <4 x i64> %a8, i32 3
  %d8 = call { i64, i64, i64, i64 } @llvm.riscv.vx.wmma8p(i64 %d7_0, i64 %d7_1, i64 %d7_2, i64 %d7_3, i64 %a8_0, i64 %a8_1, i64 %a8_2, i64 %a8_3, i64 %b0, i64 %b1, i64 %b2, i64 %b3, i32 0, i32 1, i32 0)
  %d8_0 = extractvalue { i64, i64, i64, i64 } %d8, 0
  %d8_1 = extractvalue { i64, i64, i64, i64 } %d8, 1
  %d8_2 = extractvalue { i64, i64, i64, i64 } %d8, 2
  %d8_3 = extractvalue { i64, i64, i64, i64 } %d8, 3
  %a9_0 = extractelement <4 x i64> %a9, i32 0
  %a9_1 = extractelement <4 x i64> %a9, i32 1
  %a9_2 = extractelement <4 x i64> %a9, i32 2
  %a9_3 = extractelement <4 x i64> %a9, i32 3
  %d9 = call { i64, i64, i64, i64 } @llvm.riscv.vx.wmma8p(i64 %d8_0, i64 %d8_1, i64 %d8_2, i64 %d8_3, i64 %a9_0, i64 %a9_1, i64 %a9_2, i64 %a9_3, i64 %b0, i64 %b1, i64 %b2, i64 %b3, i32 0, i32 1, i32 0)
  %d9_0 = extractvalue { i64, i64, i64, i64 } %d9, 0
  %d9_1 = extractvalue { i64, i64, i64, i64 } %d9, 1
  %d9_2 = extractvalue { i64, i64, i64, i64 } %d9, 2
  %d9_3 = extractvalue { i64, i64, i64, i64 } %d9, 3
  ret { i64, i64, i64, i64 } %d9
}
