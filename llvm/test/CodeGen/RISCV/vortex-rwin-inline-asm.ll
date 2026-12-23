; RUN: llc -mtriple=riscv32 -mattr=+xvortex,+zfinx,+zhinx -riscv-vortex-max-regs=64 \
; RUN:   -verify-machineinstrs < %s | FileCheck %s
; RUN: llc -mtriple=riscv32 -mattr=+xvortex,+zfinx,+zhinx -riscv-vortex-max-regs=64 \
; RUN:   -stop-after=finalize-isel < %s | FileCheck %s --check-prefix=MIR

; A register pinned to x32 and up may be an inline asm operand as long as the
; text does not print it (the Vortex intrinsics name x0 under a one-shot
; vx_rpfx that moves the field to window 1). The copies around the asm get
; their windows; the asm itself runs with the windows zero.

; CHECK-LABEL: pinned:
; CHECK:         vx_rpfx 1, 0, 0, 0
; CHECK-NEXT:    addi x32, a0, 1
; CHECK-NEXT:    #APP
; CHECK-NEXT:    vx_rpfx 1, 0, 0, 0
; CHECK-NEXT:    li zero, 2
; CHECK-NEXT:    #NO_APP
; CHECK-NEXT:    vx_rpfx 0, 1, 0, 0
; CHECK-NEXT:    mv a0, x32
define i32 @pinned(i32 %a) {
  %b = add i32 %a, 1
  %v = call i32 asm sideeffect "vx_rpfx 1, 0, 0, 0\0A\09addi x0, x0, 2", "={x32},{x32}"(i32 %b)
  ret i32 %v
}

; The generic "r" constraint, and a memory operand's base, stay in x0..x31.
; CHECK-LABEL: generic:
; CHECK:         #APP
; CHECK-NEXT:    lw {{[ast][0-9]+}}, 0({{[ast][0-9]+}})
; CHECK-NEXT:    #NO_APP
define i32 @generic(ptr %p) {
  %v = call i32 asm sideeffect "lw $0, $1", "=r,*m"(ptr elementtype(i32) %p)
  ret i32 %v
}

; f16 and f32 under Zhinx/Zfinx: the "r" class also stays in x0..x31.
; CHECK-LABEL: fp:
; CHECK:         #APP
; CHECK-NEXT:    fadd.s {{[ast][0-9]+}}, {{[ast][0-9]+}}, {{[ast][0-9]+}}
; CHECK-NEXT:    #NO_APP
define float @fp(float %a, float %b) {
  %v = call float asm "fadd.s $0, $1, $2", "=r,r,r"(float %a, float %b)
  ret float %v
}

; Under Zhinx the f16 "r" class must also leave out x32 and up: the text that
; prints the operand is assembled in window zero.
; MIR-LABEL: name: fph
; MIR:         INLINEASM &"fadd.h $0, $1, $1", {{.*}}regdef:GPRF16LoNoX0 */, def %{{[0-9]+}}, {{[0-9]+}} /* reguse:GPRF16LoNoX0
define half @fph(half %a) {
  %v = call half asm "fadd.h $0, $1, $1", "=r,r"(half %a)
  ret half %v
}
