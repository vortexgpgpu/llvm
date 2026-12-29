; RUN: llc -mtriple=riscv64 -mattr=+m,+xvortex,+xvortextcu,+zdinx \
; RUN:   -riscv-vortex-max-regs=64 -verify-machineinstrs < %s | FileCheck %s

; The UMMA scalar operations read the low 32 bits of their operands, so the
; zero extension of a 32-bit value to XLen, which the builtins emit, is not
; computed: no slli/srli pair or mask before the instruction, and an offset
; folds into the value it is added to.

; CHECK-LABEL: mma:
; CHECK-NOT:     slli
; CHECK-NOT:     srli
; CHECK:         or [[D:[a-z0-9]+]], a1, a2
; CHECK-NEXT:    vx_tc_mma a3, a0, [[D]]
; CHECK-NEXT:    ret
define void @mma(i32 %idesc, i32 %a, i32 %flag, i32 %b) {
  %d = or i32 %a, %flag
  %i = zext i32 %idesc to i64
  %x = zext i32 %d to i64
  %y = zext i32 %b to i64
  call void @llvm.riscv.vx.tc.mma.i64(i64 %i, i64 %x, i64 %y)
  ret void
}

; CHECK-LABEL: commit:
; CHECK-NOT:     slli
; CHECK-NOT:     srli
; CHECK:         ori [[B:[a-z0-9]+]], a0, 512
; CHECK-NEXT:    vx_tc_commit [[B]], a1
; CHECK-NEXT:    ret
define void @commit(i32 %bar, i32 %count) {
  %b = or i32 %bar, 512
  %x = zext i32 %b to i64
  %y = zext i32 %count to i64
  call void @llvm.riscv.vx.tc.commit.i64(i64 %x, i64 %y)
  ret void
}

; CHECK-LABEL: cp:
; CHECK-NOT:     slli
; CHECK-NOT:     srli
; CHECK-NOT:     and
; CHECK:         addi [[S:[a-z0-9]+]], a1, 128
; CHECK-NEXT:    vx_tc_cp a0, [[S]]
; CHECK-NEXT:    ret
define void @cp(i32 %w, i32 %src) {
  %s = add i32 %src, 128
  %x = zext i32 %w to i64
  %y = zext i32 %s to i64
  call void @llvm.riscv.vx.tc.cp.i64(i64 %x, i64 %y)
  ret void
}

; CHECK-LABEL: alloc:
; CHECK-NOT:     slli
; CHECK-NOT:     srli
; CHECK:         vx_tmem_alloc a0, a0
; CHECK-NOT:     slli
; CHECK-NOT:     srli
; CHECK:         vx_tmem_dealloc a0, a1
define i32 @alloc(i32 %n, i32 %m) {
  %x = zext i32 %n to i64
  %c = call i64 @llvm.riscv.vx.tmem.alloc.i64(i64 %x)
  %t = trunc i64 %c to i32
  %y = zext i32 %m to i64
  %z = zext i32 %t to i64
  call void @llvm.riscv.vx.tmem.dealloc.i64(i64 %z, i64 %y)
  ret i32 %t
}
