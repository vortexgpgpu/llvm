; RUN: llc -mtriple=riscv32 -mattr=+xvortex,+xvortextcu,+zfinx,+zhinx \
; RUN:   -riscv-vortex-max-regs=256 -verify-machineinstrs < %s | FileCheck %s
; RUN: llc -mtriple=riscv32 -mattr=+xvortex,+xvortextcu,+zfinx,+zhinx \
; RUN:   -riscv-vortex-max-regs=256 -stop-after=finalize-isel < %s \
; RUN:   | FileCheck %s --check-prefix=MIR
; RUN: not llc -mtriple=riscv32 -mattr=+xvortex,+zfinx,+zhinx \
; RUN:   -riscv-vortex-max-regs=256 < %s 2>&1 | FileCheck %s --check-prefix=NOTCU

; The assembly reassembles to the code of the direct object.
; RUN: llc -mtriple=riscv32 -mattr=+xvortex,+xvortextcu,+zfinx,+zhinx \
; RUN:   -riscv-vortex-max-regs=256 -filetype=obj < %s -o %t.direct.o
; RUN: llc -mtriple=riscv32 -mattr=+xvortex,+xvortextcu,+zfinx,+zhinx \
; RUN:   -riscv-vortex-max-regs=256 < %s \
; RUN:   | llvm-mc -triple=riscv32 -mattr=+xvortex,+xvortextcu,+zfinx,+zhinx \
; RUN:     -filetype=obj -o %t.asm.o
; RUN: llvm-objcopy -O binary --only-section=.text %t.direct.o %t.direct.bin
; RUN: llvm-objcopy -O binary --only-section=.text %t.asm.o %t.asm.bin
; RUN: cmp %t.direct.bin %t.asm.bin

; Without XVortexTCU the intrinsics do not select.
; NOTCU: LLVM ERROR: llvm.riscv.vx.tmem.ld needs the XVortexTCU extension (+xvortextcu)

; The TMEM transfer intrinsics move a register group: the rd field names the
; group's first register (windowed), rs2 holds the group size minus one
; (N - 1), and the group stays inside one window. The assembly prints N.

; The load's uops read the address one after another while they write the
; group, so the group is an early clobber: it never holds the address.
; MIR-LABEL: name: ld16
; MIR: early-clobber %{{[0-9]+}}:gprg16 = VX_TMEM_LD16
; CHECK-LABEL: ld16:
; The result is returned through memory: a0 is its address, a1 the TMEM one.
; CHECK:         vx_tmem_ld x{{(16|32|48|64|80|96|112|128|144|160|176|192|208|224|240)}}, a1, 16
define <16 x float> @ld16(i32 %addr) {
  %v = call <16 x float> @llvm.riscv.vx.tmem.ld.v16f32(i32 %addr, i32 0)
  ret <16 x float> %v
}

; CHECK-LABEL: ldf8:
; CHECK:         vx_tmem_ld.f x{{[0-9]+}}, a1, 8
define <8 x float> @ldf8(i32 %addr) {
  %v = call <8 x float> @llvm.riscv.vx.tmem.ld.v8f32(i32 %addr, i32 1)
  ret <8 x float> %v
}

; CHECK-LABEL: st32:
; CHECK:         vx_tmem_st x{{(32|64|96|128|160|192|224)}}, a0, 32
define void @st32(i32 %addr, <32 x float> %v) {
  call void @llvm.riscv.vx.tmem.st.v32f32(i32 %addr, <32 x float> %v, i32 0)
  ret void
}

; A load feeding a store needs no copies (the one-shot prefix gives the
; second rd field its window).
; CHECK-LABEL: roundtrip:
; CHECK:         vx_tmem_ld x[[R:[0-9]+]], a0, 16
; CHECK-NEXT:    vx_rpfx
; CHECK-NEXT:    vx_tmem_st x[[R]], a1, 16
define void @roundtrip(i32 %a, i32 %b) {
  %v = call <16 x float> @llvm.riscv.vx.tmem.ld.v16f32(i32 %a, i32 0)
  call void @llvm.riscv.vx.tmem.st.v16f32(i32 %b, <16 x float> %v, i32 0)
  ret void
}

; The UMMA control instructions take plain registers.
; CHECK-LABEL: ctl:
; CHECK:         vx_tmem_alloc [[T:[a-z0-9]+]], a0
; CHECK:         vx_tc_mma a3, a1, a2
; CHECK:         vx_tc_commit a4, a5
; CHECK:         vx_tc_cp a4, a5
; CHECK:         vx_tmem_dealloc [[T]], a0
define void @ctl(i32 %n, i32 %idesc, i32 %a, i32 %b, i32 %bar, i32 %ph) {
  %t = call i32 @llvm.riscv.vx.tmem.alloc.i32(i32 %n)
  call void @llvm.riscv.vx.tc.mma.i32(i32 %idesc, i32 %a, i32 %b)
  call void @llvm.riscv.vx.tc.commit.i32(i32 %bar, i32 %ph)
  call void @llvm.riscv.vx.tc.cp.i32(i32 %bar, i32 %ph)
  call void @llvm.riscv.vx.tmem.dealloc.i32(i32 %t, i32 %n)
  ret void
}

declare <16 x float> @llvm.riscv.vx.tmem.ld.v16f32(i32, i32)
declare <8 x float> @llvm.riscv.vx.tmem.ld.v8f32(i32, i32)
declare void @llvm.riscv.vx.tmem.st.v32f32(i32, <32 x float>, i32)
declare void @llvm.riscv.vx.tmem.st.v16f32(i32, <16 x float>, i32)
declare i32 @llvm.riscv.vx.tmem.alloc.i32(i32)
declare void @llvm.riscv.vx.tc.mma.i32(i32, i32, i32)
declare void @llvm.riscv.vx.tc.commit.i32(i32, i32)
declare void @llvm.riscv.vx.tc.cp.i32(i32, i32)
declare void @llvm.riscv.vx.tmem.dealloc.i32(i32, i32)
