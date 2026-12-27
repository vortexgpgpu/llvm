; RUN: llc -mtriple=riscv32 -mattr=+xvortex,+relax -riscv-vortex-max-regs=64 \
; RUN:   < %s | FileCheck %s --check-prefix=WIN
; RUN: llc -mtriple=riscv32 -mattr=+xvortex,+relax -riscv-vortex-max-regs=64 \
; RUN:   -filetype=obj < %s | llvm-readobj -r - | FileCheck %s --check-prefix=OBJ
; RUN: llc -mtriple=riscv32 -mattr=+xvortextcu,+zfinx,+relax \
; RUN:   -riscv-vortex-max-regs=64 -filetype=obj < %s \
; RUN:   | llvm-readobj -r - | FileCheck %s --check-prefix=OBJ
; RUN: llc -mtriple=riscv32 -mattr=+xvortex,+relax -riscv-vortex-max-regs=64 \
; RUN:   < %s | llvm-mc -triple=riscv32 -mattr=+xvortex,+relax -filetype=obj \
; RUN:   | llvm-readobj -r - | FileCheck %s --check-prefix=OBJ
; RUN: llc -mtriple=riscv32 -mattr=+xvortex,+c,+relax -riscv-vortex-max-regs=64 \
; RUN:   < %s | FileCheck %s --check-prefix=WINRVC
; RUN: llc -mtriple=riscv32 -mattr=+xvortex,+c,+relax -riscv-vortex-max-regs=64 \
; RUN:   -filetype=obj < %s | llvm-readobj -r - | FileCheck %s --check-prefix=OBJRVC
; RUN: llc -mtriple=riscv32 -mattr=+xvortex,+relax -filetype=obj < %s \
; RUN:   | llvm-readobj -r - | FileCheck %s --check-prefix=OBJRELAX
; RUN: llc -mtriple=riscv32 -mattr=+xvortex,+relax < %s \
; RUN:   | FileCheck %s --check-prefix=NOWIN
; RUN: llc -mtriple=riscv32 -mattr=+relax -riscv-vortex-max-regs=64 < %s \
; RUN:   | FileCheck %s --check-prefix=NOWIN

; Window code lets the linker relax its calls (they run in window 0, and the
; window placement counts them as the jal they become) and nothing else: a
; relaxed hi/lo pair would put gp in a field whose window may be nonzero. The
; object streamer marks only the call relaxable, in the object and when the
; assembly (which names .vortex_max_regs) is assembled again, also where
; XVortex is implied (+xvortextcu). With compressed instructions a call could
; become a 2-byte c.jal and misalign the code after it, so nothing is relaxed.
; WIN-NOT: .option norelax
; WIN: .vortex_max_regs 64
; OBJ:      R_RISCV_HI20 g 0x0
; OBJ-NEXT: R_RISCV_LO12_I g 0x0
; OBJ-NEXT: R_RISCV_CALL_PLT ext 0x0
; OBJ-NEXT: R_RISCV_RELAX - 0x0
; OBJ-NOT:  R_RISCV_RELAX
; WINRVC: .option norelax
; OBJRVC-NOT: R_RISCV_RELAX
; OBJRELAX:      R_RISCV_HI20 g 0x0
; OBJRELAX-NEXT: R_RISCV_RELAX - 0x0
; OBJRELAX-NEXT: R_RISCV_LO12_I g 0x0
; OBJRELAX-NEXT: R_RISCV_RELAX - 0x0
; OBJRELAX-NEXT: R_RISCV_CALL_PLT ext 0x0
; OBJRELAX-NEXT: R_RISCV_RELAX - 0x0
; NOWIN-NOT: .option norelax

@g = external global i32
declare i32 @ext(i32)
define i32 @f(i32 %a) {
  %v = load i32, ptr @g
  %s = add i32 %a, %v
  %r = call i32 @ext(i32 %s)
  ret i32 %r
}
