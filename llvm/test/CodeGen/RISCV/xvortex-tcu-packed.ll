; RUN: llc -mtriple=riscv64 -mattr=+xvortex,+zdinx,+zhinx,+xvortextcu \
; RUN:   -riscv-vortex-max-regs=256 -verify-machineinstrs < %s | FileCheck %s
; RUN: llc -mtriple=riscv64 -mattr=+xvortex,+zdinx,+zhinx,+xvortextcu \
; RUN:   -riscv-vortex-max-regs=256 --show-mc-encoding < %s \
; RUN:   | FileCheck %s --check-prefix=ENC
; RUN: llc -mtriple=riscv64 -mattr=+xvortex,+zdinx,+zhinx,+xvortextcu \
; RUN:   -riscv-vortex-max-regs=256 -filetype=obj < %s \
; RUN:   | llvm-objdump --mattr=+xvortex,+zdinx,+zhinx,+xvortextcu \
; RUN:       -M no-aliases --no-print-imm-hex -d - \
; RUN:   | FileCheck %s --check-prefix=OBJ --implicit-check-not="<unknown>"
; RUN: llc -mtriple=riscv64 -mattr=+xvortex,+zdinx,+zhinx,+xvortextcu \
; RUN:   -riscv-vortex-max-regs=256 < %s \
; RUN:   | llvm-mc -triple=riscv64 -mattr=+xvortex,+zdinx,+zhinx,+xvortextcu \
; RUN:       -filetype=obj \
; RUN:   | llvm-objdump --mattr=+xvortex,+zdinx,+zhinx,+xvortextcu \
; RUN:       -M no-aliases --no-print-imm-hex -d - \
; RUN:   | FileCheck %s --check-prefix=OBJ --implicit-check-not="<unknown>"

; XLEN 64 packs two 32-bit fragment words per register: the packed MMA
; intrinsics take i64 lanes and name groups of half the registers. vx_wmma's
; C/D and an 8-word B are quads at 0 mod 4, A a quad at 2 mod 4 and a 4-word B
; a pair; vx_wgmma's accumulator of NRC words is a group of NRC / 2 registers
; and its register A fragment x56..x57. The encodings are the unpacked ones.
; In the assembly a C/D and a 4-register accumulator start at 0 mod 4 (a
; window-0 name, or x<n> with n = 0 mod 4).
; The object, written directly or assembled from the .s, disassembles (OBJ):
; every group base the packed forms allocate is one the assembler and the
; disassembler accept. OBJ shows the bases in window 1, where the 8- and
; 16-register accumulators show their alignment too.

declare { i64, i64, i64, i64 } @llvm.riscv.vx.wmma8p(i64, i64, i64, i64, i64, i64, i64, i64, i64, i64, i64, i64, i32, i32, i32)
declare { i64, i64, i64, i64 } @llvm.riscv.vx.wmma4p(i64, i64, i64, i64, i64, i64, i64, i64, i64, i64, i32, i32, i32)
declare <4 x i64> @llvm.riscv.vx.wgmma.ss.v4i64(<4 x i64>, i32, i32, i32, i32, i32)
declare <8 x i64> @llvm.riscv.vx.wgmma.ss.v8i64(<8 x i64>, i32, i32, i32, i32, i32)
declare <16 x i64> @llvm.riscv.vx.wgmma.ss.v16i64(<16 x i64>, i32, i32, i32, i32, i32)
declare <4 x i64> @llvm.riscv.vx.wgmma.rsp.v4i64(<4 x i64>, <2 x i64>, i32, i32, i32, i32)
declare <8 x i64> @llvm.riscv.vx.wgmma.rsp.v8i64(<8 x i64>, <2 x i64>, i32, i32, i32, i32)

; One packed accumulator over a K loop: D feeds back as C in its quad, with no
; copies; A lands in a quad at 2 mod 4, B in one at 0 mod 4.
; CHECK-LABEL: wmma8p_loop:
; CHECK:       .LBB0_1:
; CHECK-NOT:     mv
; CHECK:         vx_wmma [[C:(tp|s0|a2|a6|s4|s8|t3|x[0-9]*([02468][048]|[13579][26]))]], x{{(34|38|42|46|50|54|58)}}, x{{(32|36|40|44|48|52|56|60)}}, 1, 0
; CHECK-NOT:     mv
; CHECK:         beqz
; CHECK-NEXT:    # %bb.
; CHECK-NEXT:    sd [[C]], 0(
; ENC-LABEL: wmma8p_loop:
; ENC:           vx_wmma {{.*}} # encoding: [0x0b,0x{{[0-9a-f]+}},0x{{[0-9a-f]+}},0x82]
; OBJ-LABEL: <wmma8p_loop>:
; OBJ:           vx_wmma x{{(32|36|40|44|48|52|56|60)}}, x{{(34|38|42|46|50|54|58)}}, x{{(32|36|40|44|48|52|56|60)}}, 1, 0
define void @wmma8p_loop(ptr %a, ptr %b, ptr %c, i64 %n) {
entry:
  %c0.i = load i64, ptr %c
  %cp1 = getelementptr i64, ptr %c, i64 1
  %c1.i = load i64, ptr %cp1
  %cp2 = getelementptr i64, ptr %c, i64 2
  %c2.i = load i64, ptr %cp2
  %cp3 = getelementptr i64, ptr %c, i64 3
  %c3.i = load i64, ptr %cp3
  br label %loop

loop:
  %i = phi i64 [ 0, %entry ], [ %i.next, %loop ]
  %c0 = phi i64 [ %c0.i, %entry ], [ %d0, %loop ]
  %c1 = phi i64 [ %c1.i, %entry ], [ %d1, %loop ]
  %c2 = phi i64 [ %c2.i, %entry ], [ %d2, %loop ]
  %c3 = phi i64 [ %c3.i, %entry ], [ %d3, %loop ]
  %pa = getelementptr [4 x i64], ptr %a, i64 %i
  %pb = getelementptr [4 x i64], ptr %b, i64 %i
  %a0 = load i64, ptr %pa
  %pa1 = getelementptr i64, ptr %pa, i64 1
  %a1 = load i64, ptr %pa1
  %pa2 = getelementptr i64, ptr %pa, i64 2
  %a2 = load i64, ptr %pa2
  %pa3 = getelementptr i64, ptr %pa, i64 3
  %a3 = load i64, ptr %pa3
  %b0 = load i64, ptr %pb
  %pb1 = getelementptr i64, ptr %pb, i64 1
  %b1 = load i64, ptr %pb1
  %pb2 = getelementptr i64, ptr %pb, i64 2
  %b2 = load i64, ptr %pb2
  %pb3 = getelementptr i64, ptr %pb, i64 3
  %b3 = load i64, ptr %pb3
  %r = call { i64, i64, i64, i64 } @llvm.riscv.vx.wmma8p(i64 %c0, i64 %c1, i64 %c2, i64 %c3, i64 %a0, i64 %a1, i64 %a2, i64 %a3, i64 %b0, i64 %b1, i64 %b2, i64 %b3, i32 0, i32 1, i32 0)
  %d0 = extractvalue { i64, i64, i64, i64 } %r, 0
  %d1 = extractvalue { i64, i64, i64, i64 } %r, 1
  %d2 = extractvalue { i64, i64, i64, i64 } %r, 2
  %d3 = extractvalue { i64, i64, i64, i64 } %r, 3
  %i.next = add i64 %i, 1
  %done = icmp eq i64 %i.next, %n
  br i1 %done, label %exit, label %loop

exit:
  store i64 %d0, ptr %c
  store i64 %d1, ptr %cp1
  store i64 %d2, ptr %cp2
  store i64 %d3, ptr %cp3
  ret void
}

; A 4-word B is a pair at 0 mod 4, like every B (out of the banks of A).
; CHECK-LABEL: wmma4p:
; CHECK:         vx_wmma {{(tp|s0|a2|a6|s4|s8|t3|x[0-9]*([02468][048]|[13579][26]))}}, x{{(34|38|42|46|50|54|58)}}, x{{(32|36|40|44|48|52|56|60)}}, 3, 1
; OBJ-LABEL: <wmma4p>:
; OBJ:           vx_wmma x{{(32|36|40|44|48|52|56|60)}}, x{{(34|38|42|46|50|54|58)}}, x{{(32|36|40|44|48|52|56|60)}}, 3, 1
define { i64, i64, i64, i64 } @wmma4p(i64 %c0, i64 %c1, i64 %c2, i64 %c3, i64 %a0, i64 %a1, i64 %a2, i64 %a3, i64 %b0, i64 %b1) {
  %r = call { i64, i64, i64, i64 } @llvm.riscv.vx.wmma4p(i64 %c0, i64 %c1, i64 %c2, i64 %c3, i64 %a0, i64 %a1, i64 %a2, i64 %a3, i64 %b0, i64 %b1, i32 0, i32 3, i32 1)
  ret { i64, i64, i64, i64 } %r
}

; B arriving in a0/a1 (x10, 2 mod 4) moves to a pair at 0 mod 4.
; CHECK-LABEL: wmma4p_b_a0:
; CHECK:         vx_wmma {{(tp|s0|a2|a6|s4|s8|t3|x[0-9]*([02468][048]|[13579][26]))}}, x{{(34|38|42|46|50|54|58)}}, x{{(32|36|40|44|48|52|56|60)}}, 3, 1
; OBJ-LABEL: <wmma4p_b_a0>:
; OBJ:           vx_wmma x{{(32|36|40|44|48|52|56|60)}}, x{{(34|38|42|46|50|54|58)}}, x{{(32|36|40|44|48|52|56|60)}}, 3, 1
define { i64, i64, i64, i64 } @wmma4p_b_a0(i64 %b0, i64 %b1, i64 %c0, i64 %c1, i64 %c2, i64 %c3, i64 %a0, i64 %a1, i64 %a2, i64 %a3) {
  %r = call { i64, i64, i64, i64 } @llvm.riscv.vx.wmma4p(i64 %c0, i64 %c1, i64 %c2, i64 %c3, i64 %a0, i64 %a1, i64 %a2, i64 %a3, i64 %b0, i64 %b1, i32 0, i32 3, i32 1)
  ret { i64, i64, i64, i64 } %r
}

; Flags: bit 3 A in shared memory, bits 2:1 the accumulator's words (8, 16, 32).
; CHECK-LABEL: ss8p:
; CHECK:         vx_wgmma {{(tp|s0|a2|a6|s4|s8|t3|x[0-9]*([02468][048]|[13579][26]))}}, 1, 8
; OBJ-LABEL: <ss8p>:
; OBJ:           vx_wgmma x{{(32|36|40|44|48|52|56|60)}}, 1, 8
define <4 x i64> @ss8p(<4 x i64> %c, i32 %a, i32 %b) {
  %d = call <4 x i64> @llvm.riscv.vx.wgmma.ss.v4i64(<4 x i64> %c, i32 %a, i32 %b, i32 1, i32 0, i32 0)
  ret <4 x i64> %d
}

; CHECK-LABEL: ss16p:
; CHECK:         vx_wgmma {{[a-z0-9]+}}, 1, 10
; OBJ-LABEL: <ss16p>:
; OBJ:           vx_wgmma x{{(32|40|48|56)}}, 1, 10
define <8 x i64> @ss16p(<8 x i64> %c, i32 %a, i32 %b) {
  %d = call <8 x i64> @llvm.riscv.vx.wgmma.ss.v8i64(<8 x i64> %c, i32 %a, i32 %b, i32 1, i32 0, i32 0)
  ret <8 x i64> %d
}

; CHECK-LABEL: ss32p:
; CHECK:         vx_wgmma {{[a-z0-9]+}}, 1, 12
; OBJ-LABEL: <ss32p>:
; OBJ:           vx_wgmma x{{(32|48)}}, 1, 12
define <16 x i64> @ss32p(<16 x i64> %c, i32 %a, i32 %b) {
  %d = call <16 x i64> @llvm.riscv.vx.wgmma.ss.v16i64(<16 x i64> %c, i32 %a, i32 %b, i32 1, i32 0, i32 0)
  ret <16 x i64> %d
}

; The register A fragment is x56..x57; flags bit 3 is clear.
; CHECK-LABEL: rs8p:
; CHECK-DAG:     mv x56, a{{[0-9]}}
; CHECK-DAG:     mv x57, a{{[0-9]}}
; CHECK:         vx_wgmma {{(tp|s0|a2|a6|s4|s8|t3|x[0-9]*([02468][048]|[13579][26]))}}, 1, 0
; OBJ-LABEL: <rs8p>:
; OBJ:           vx_wgmma x{{(32|36|40|44|48|52|56|60)}}, 1, 0
define <4 x i64> @rs8p(<4 x i64> %c, <2 x i64> %a, i32 %b) {
  %d = call <4 x i64> @llvm.riscv.vx.wgmma.rsp.v4i64(<4 x i64> %c, <2 x i64> %a, i32 %b, i32 1, i32 0, i32 0)
  ret <4 x i64> %d
}

; CHECK-LABEL: rs16p:
; CHECK-DAG:     mv x56, a{{[0-9]}}
; CHECK-DAG:     mv x57, a{{[0-9]}}
; CHECK:         vx_wgmma x{{[0-9]+}}, 1, 2
; OBJ-LABEL: <rs16p>:
; OBJ:           vx_wgmma x{{(32|40|48|56)}}, 1, 2
define <8 x i64> @rs16p(<8 x i64> %c, <2 x i64> %a, i32 %b) {
  %d = call <8 x i64> @llvm.riscv.vx.wgmma.rsp.v8i64(<8 x i64> %c, <2 x i64> %a, i32 %b, i32 1, i32 0, i32 0)
  ret <8 x i64> %d
}
