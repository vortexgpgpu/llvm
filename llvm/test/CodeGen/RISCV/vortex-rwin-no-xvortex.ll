; RUN: llc -mtriple=riscv32 -riscv-vortex-max-regs=64 -verify-machineinstrs < %s \
; RUN:   | FileCheck %s --check-prefix=PLAIN
; RUN: llc -mtriple=riscv32 -mattr=+xvortex -riscv-vortex-max-regs=64 \
; RUN:   -verify-machineinstrs < %s | FileCheck %s --check-prefix=VX

; -riscv-vortex-max-regs is a Vortex option: a target without XVortex keeps
; its 32 registers and spills, instead of naming registers its hardware does
; not have.

; PLAIN-LABEL: press:
; PLAIN-NOT:     vx_rwin
; PLAIN-NOT:     vx_rpfx
; PLAIN-NOT:     {{x(3[2-9]|[4-9][0-9])}}
; PLAIN:         sw {{.*}}Spill
; PLAIN-NOT:     vx_rwin
; PLAIN-NOT:     vx_rpfx
; PLAIN-NOT:     {{x(3[2-9]|[4-9][0-9])}}
; PLAIN:         ret

; VX-LABEL: press:
; VX:            vx_r{{win|pfx}}
; VX-NOT:        Spill
; VX:            ret

define void @press(ptr %p) {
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
  %a10 = load volatile i32, ptr %p
  %a11 = load volatile i32, ptr %p
  %a12 = load volatile i32, ptr %p
  %a13 = load volatile i32, ptr %p
  %a14 = load volatile i32, ptr %p
  %a15 = load volatile i32, ptr %p
  %a16 = load volatile i32, ptr %p
  %a17 = load volatile i32, ptr %p
  %a18 = load volatile i32, ptr %p
  %a19 = load volatile i32, ptr %p
  %a20 = load volatile i32, ptr %p
  %a21 = load volatile i32, ptr %p
  %a22 = load volatile i32, ptr %p
  %a23 = load volatile i32, ptr %p
  %a24 = load volatile i32, ptr %p
  %a25 = load volatile i32, ptr %p
  %a26 = load volatile i32, ptr %p
  %a27 = load volatile i32, ptr %p
  %a28 = load volatile i32, ptr %p
  %a29 = load volatile i32, ptr %p
  %a30 = load volatile i32, ptr %p
  %a31 = load volatile i32, ptr %p
  %a32 = load volatile i32, ptr %p
  %a33 = load volatile i32, ptr %p
  %a34 = load volatile i32, ptr %p
  %a35 = load volatile i32, ptr %p
  %a36 = load volatile i32, ptr %p
  %a37 = load volatile i32, ptr %p
  %a38 = load volatile i32, ptr %p
  %a39 = load volatile i32, ptr %p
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
  store volatile i32 %a10, ptr %p
  store volatile i32 %a11, ptr %p
  store volatile i32 %a12, ptr %p
  store volatile i32 %a13, ptr %p
  store volatile i32 %a14, ptr %p
  store volatile i32 %a15, ptr %p
  store volatile i32 %a16, ptr %p
  store volatile i32 %a17, ptr %p
  store volatile i32 %a18, ptr %p
  store volatile i32 %a19, ptr %p
  store volatile i32 %a20, ptr %p
  store volatile i32 %a21, ptr %p
  store volatile i32 %a22, ptr %p
  store volatile i32 %a23, ptr %p
  store volatile i32 %a24, ptr %p
  store volatile i32 %a25, ptr %p
  store volatile i32 %a26, ptr %p
  store volatile i32 %a27, ptr %p
  store volatile i32 %a28, ptr %p
  store volatile i32 %a29, ptr %p
  store volatile i32 %a30, ptr %p
  store volatile i32 %a31, ptr %p
  store volatile i32 %a32, ptr %p
  store volatile i32 %a33, ptr %p
  store volatile i32 %a34, ptr %p
  store volatile i32 %a35, ptr %p
  store volatile i32 %a36, ptr %p
  store volatile i32 %a37, ptr %p
  store volatile i32 %a38, ptr %p
  store volatile i32 %a39, ptr %p
  ret void
}
