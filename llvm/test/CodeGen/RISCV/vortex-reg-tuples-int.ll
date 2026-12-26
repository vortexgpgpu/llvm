; RUN: llc -mtriple=riscv32 -mattr=+m,+xvortex -riscv-vortex-max-regs=32 \
; RUN:   -stop-after=finalize-isel < %s | FileCheck %s --check-prefix=OFF
; RUN: llc -mtriple=riscv32 -mattr=+m,+xvortex -riscv-vortex-max-regs=256 \
; RUN:   -stop-after=finalize-isel < %s | FileCheck %s --check-prefix=ON

; Integer vectors take the register tuples of every window with register
; windows; without windows they keep to the window-0 groups.

define void @add2(ptr %p) {
; OFF-LABEL: name: add2
; OFF: :gprpair{{[a-z0-9]*}} = REG_SEQUENCE
;
; ON-LABEL: name: add2
; ON: :gprg2{{[a-z0-9_]*}} = REG_SEQUENCE
  %v = load <2 x i32>, ptr %p
  %w = add <2 x i32> %v, %v
  store <2 x i32> %w, ptr %p
  ret void
}

define void @add4(ptr %p) {
; OFF-LABEL: name: add4
; OFF: :gprg4lo = REG_SEQUENCE
;
; ON-LABEL: name: add4
; ON: :gprg4 = REG_SEQUENCE
  %v = load <4 x i32>, ptr %p
  %w = add <4 x i32> %v, %v
  store <4 x i32> %w, ptr %p
  ret void
}

define void @add8(ptr %p) {
; OFF-LABEL: name: add8
; OFF: :gprg8lo = REG_SEQUENCE
;
; ON-LABEL: name: add8
; ON: :gprg8 = REG_SEQUENCE
  %v = load <8 x i32>, ptr %p
  %w = add <8 x i32> %v, %v
  store <8 x i32> %w, ptr %p
  ret void
}
