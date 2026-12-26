; RUN: llc -mtriple=riscv32 -mattr=+m,+xvortex -riscv-vortex-max-regs=64 \
; RUN:   -riscv-vortex-ipra < %s | FileCheck %s
; RUN: llc -mtriple=riscv32 -mattr=+m,+xvortex -riscv-vortex-max-regs=64 \
; RUN:   -riscv-vortex-ipra=0 \
; RUN:   < %s | FileCheck %s --check-prefix=NOIPRA
; RUN: llc -mtriple=riscv32 -mattr=+m,+xvortex -riscv-vortex-ipra \
; RUN:   < %s | FileCheck %s --check-prefix=NOIPRA

; x32 and up are caller-saved, so 20 values live across a call fill s0-s11 and
; spill the rest. With -riscv-vortex-ipra the call to @leaf, compiled earlier
; in the module, clobbers only what @leaf uses: the values stay in a2-t6 and
; x32 up, and the caller saves only ra. Without windows the option is off.

; CHECK-LABEL: caller:
; CHECK:         sw ra, 12(sp)
; CHECK-NOT:     (sp)
; CHECK:         call leaf
; CHECK-NOT:     sw {{.*}}(sp)
; CHECK:         lw ra, 12(sp)
; CHECK-NOT:     (sp)
; CHECK:         ret

; NOIPRA-LABEL: caller:
; NOIPRA:         sw s11, {{[0-9]+}}(sp)
; NOIPRA:         sw a0, {{[0-9]+}}(sp) # 4-byte Folded Spill
; NOIPRA:         call leaf
; NOIPRA:         lw {{.*}}(sp) # 4-byte Folded Reload

; 20 values stay live across a call to a small function of the same module.
define internal i32 @leaf(i32 %x) noinline {
  %y = mul i32 %x, %x
  ret i32 %y
}

define i32 @caller(ptr %p) {
  %a0 = load volatile i32, ptr %p
  %a1 = load volatile i32, ptr %p
  %a2 = load volatile i32, ptr %p
  %a3 = load volatile i32, ptr %p
  %a4 = load volatile i32, ptr %p
  %a5 = load volatile i32, ptr %p
  %a6 = load volatile i32, ptr %p
  %a7 = load volatile i32, ptr %p
  %a8 = load volatile i32, ptr %p
  %a9 = load volatile i32, ptr %p
  %b0 = load volatile i32, ptr %p
  %b1 = load volatile i32, ptr %p
  %b2 = load volatile i32, ptr %p
  %b3 = load volatile i32, ptr %p
  %b4 = load volatile i32, ptr %p
  %b5 = load volatile i32, ptr %p
  %b6 = load volatile i32, ptr %p
  %b7 = load volatile i32, ptr %p
  %b8 = load volatile i32, ptr %p
  %b9 = load volatile i32, ptr %p
  %c = call i32 @leaf(i32 %a0)
  store volatile i32 %a0, ptr %p
  store volatile i32 %a1, ptr %p
  store volatile i32 %a2, ptr %p
  store volatile i32 %a3, ptr %p
  store volatile i32 %a4, ptr %p
  store volatile i32 %a5, ptr %p
  store volatile i32 %a6, ptr %p
  store volatile i32 %a7, ptr %p
  store volatile i32 %a8, ptr %p
  store volatile i32 %a9, ptr %p
  store volatile i32 %b0, ptr %p
  store volatile i32 %b1, ptr %p
  store volatile i32 %b2, ptr %p
  store volatile i32 %b3, ptr %p
  store volatile i32 %b4, ptr %p
  store volatile i32 %b5, ptr %p
  store volatile i32 %b6, ptr %p
  store volatile i32 %b7, ptr %p
  store volatile i32 %b8, ptr %p
  store volatile i32 %b9, ptr %p
  ret i32 %c
}
