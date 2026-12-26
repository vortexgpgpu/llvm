; RUN: llc -mtriple=riscv32 -mattr=+m,+zfinx,+xvortex \
; RUN:   -riscv-vortex-max-regs=256 \
; RUN:   -verify-machineinstrs < %s | FileCheck %s --check-prefix=ON

; An inline asm runs in window 0, so a "cg" group operand is one of window 0
; also when the register groups may take the tuples above x31. With the
; tuples, Zfinx binds an f32 group to a GPR group (without them the f32
; vector types are not legal under Zfinx).

define void @asm_group(ptr %p) {
; ON-LABEL: asm_group:
; ON:         #APP
; ON-NEXT:    # {{(a[0-7]|t[0-6]|s[0-9]+|tp|gp|zero) (a[0-7]|t[0-6]|s[0-9]+|tp|gp|zero)$}}
; ON-NEXT:    #NO_APP
  %v = load <4 x float>, ptr %p, align 4
  %r = call <4 x float> asm sideeffect "# $0 $1", "=^cg,^cg"(<4 x float> %v)
  store <4 x float> %r, ptr %p, align 4
  ret void
}

