; RUN: llc -mtriple=riscv32 -mattr=+xvortex,+zfinx,+zhinx,+xvortextcu \
; RUN:   -riscv-vortex-max-regs=256 -verify-machineinstrs < %s | FileCheck %s
; RUN: llc -mtriple=riscv32 -mattr=+xvortex,+zfinx,+zhinx,+xvortextcu \
; RUN:   -riscv-vortex-max-regs=256 --show-mc-encoding < %s \
; RUN:   | FileCheck %s --check-prefix=ENC

; The WGMMA intrinsics take and return the accumulator as one register group.
; vx_wgmma names it in rd (any aligned group), funct7 is {1, sparse, fmt_s},
; funct3 is 1, rs1 is 0 and rs2 holds the remaining flags (A in shared memory,
; group size); the descriptors are in a0 and a1. xvortex-tcu-rv64.ll covers
; RV64.

; CHECK-LABEL: ss8:
; CHECK:         vx_wgmma x{{[0-9]+}}, 1, 8
; ENC-LABEL: ss8:
; ENC:           vx_wgmma x{{[0-9]+}}, 1, 8 # encoding: [0x{{[08]}}b,0x1{{[0-9a-f]}},0x80,0x82]
define <8 x float> @ss8(<8 x float> %c, i32 %a, i32 %b) {
  %d = call <8 x float> @llvm.riscv.vx.wgmma.ss.v8f32(<8 x float> %c, i32 %a, i32 %b, i32 1, i32 0, i32 0)
  ret <8 x float> %d
}

; CHECK-LABEL: ss32:
; CHECK:         vx_wgmma x{{(32|64|96|128|160|192|224)}}, 1, 12
define <32 x float> @ss32(<32 x float> %c, i32 %a, i32 %b) {
  %d = call <32 x float> @llvm.riscv.vx.wgmma.ss.v32f32(<32 x float> %c, i32 %a, i32 %b, i32 1, i32 0, i32 0)
  ret <32 x float> %d
}

; The register A fragment is the fixed x56..x59 group; flags bit 3 is clear.
; CHECK-LABEL: rs16:
; CHECK:         vx_wgmma x{{[0-9]+}}, 1, 2
define <16 x float> @rs16(<16 x float> %c, <4 x float> %a, i32 %b) {
  %d = call <16 x float> @llvm.riscv.vx.wgmma.rs.v16f32(<16 x float> %c, <4 x float> %a, i32 %b, i32 1, i32 0, i32 0)
  ret <16 x float> %d
}

; A chain of WGMMAs keeps the accumulator in its group: no copies between them.
; CHECK-LABEL: chain:
; CHECK:         vx_wgmma x[[R:[0-9]+]], 1, 12
; CHECK-NOT:     mv x{{3[2-9]|[4-6][0-9]}},
; CHECK:         vx_wgmma x[[R]], 1, 12
; CHECK:         vx_wg_commit
; CHECK:         vx_wg_wait
define <32 x float> @chain(<32 x float> %c, i32 %a0, i32 %b0, i32 %a1, i32 %b1, i32 %bar, i32 %ph) {
  %d0 = call <32 x float> @llvm.riscv.vx.wgmma.ss.v32f32(<32 x float> %c, i32 %a0, i32 %b0, i32 1, i32 0, i32 0)
  %d1 = call <32 x float> @llvm.riscv.vx.wgmma.ss.v32f32(<32 x float> %d0, i32 %a1, i32 %b1, i32 1, i32 0, i32 0)
  call void @llvm.riscv.vx.wg.commit.i32(i32 %bar, i32 %ph)
  call void @llvm.riscv.vx.wg.wait.i32(i32 %bar, i32 %ph)
  ret <32 x float> %d1
}

; Two accumulators live at once, each in its own group: no copies.
; CHECK-LABEL: two:
; CHECK-NOT:     mv x{{[0-9]+}}, x{{[0-9]+}}
; CHECK:         vx_wgmma x[[R0:[0-9]+]], 1, 8
; CHECK:         vx_wgmma x[[R1:[0-9]+]], 1, 8
define void @two(ptr %p, i32 %a, i32 %b0, i32 %b1) {
  %c0 = load <8 x float>, ptr %p
  %q = getelementptr <8 x float>, ptr %p, i32 1
  %c1 = load <8 x float>, ptr %q
  %d0 = call <8 x float> @llvm.riscv.vx.wgmma.ss.v8f32(<8 x float> %c0, i32 %a, i32 %b0, i32 1, i32 0, i32 0)
  %d1 = call <8 x float> @llvm.riscv.vx.wgmma.ss.v8f32(<8 x float> %c1, i32 %a, i32 %b1, i32 1, i32 0, i32 0)
  store <8 x float> %d0, ptr %p
  store <8 x float> %d1, ptr %q
  ret void
}

declare <8 x float> @llvm.riscv.vx.wgmma.ss.v8f32(<8 x float>, i32, i32, i32, i32, i32)
declare <32 x float> @llvm.riscv.vx.wgmma.ss.v32f32(<32 x float>, i32, i32, i32, i32, i32)
declare <16 x float> @llvm.riscv.vx.wgmma.rs.v16f32(<16 x float>, <4 x float>, i32, i32, i32, i32)
declare void @llvm.riscv.vx.wg.commit.i32(i32, i32)
declare void @llvm.riscv.vx.wg.wait.i32(i32, i32)
