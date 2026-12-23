; RUN: llc -mtriple=riscv32 -mattr=+xvortex -riscv-vortex-max-regs=64 \
; RUN:   -stop-after=finalize-isel < %s | FileCheck %s
; RUN: llc -mtriple=riscv32 -mattr=+xvortex -riscv-vortex-max-regs=64 \
; RUN:   -verify-machineinstrs < %s | FileCheck %s --check-prefix=ASM

; The target of an indirect call is read with the windows zero, so it is kept
; in x0..x31 (`jalr x40` would be encoded as `jalr x8`).

; CHECK-LABEL: name: icall
; CHECK: registers:
; CHECK-NEXT: - { id: 0, class: gprjalr_and_gprlo,
; CHECK: PseudoCALLIndirect %0

; ASM-LABEL: icall:
; ASM: jalr {{a|t|s|ra}}
define i32 @icall(ptr %f, i32 %a) {
  %r = call i32 %f(i32 %a)
  ret i32 %r
}
