; RUN: llc -mtriple=riscv32 -mattr=+xvortex,+relax -riscv-vortex-max-regs=64 \
; RUN:   < %s | FileCheck %s --check-prefix=WIN
; RUN: llc -mtriple=riscv32 -mattr=+xvortex,+relax -riscv-vortex-max-regs=64 \
; RUN:   -filetype=obj < %s | llvm-readobj -r - | FileCheck %s --check-prefix=OBJ
; RUN: llc -mtriple=riscv32 -mattr=+xvortextcu,+zfinx,+relax \
; RUN:   -riscv-vortex-max-regs=64 -filetype=obj < %s \
; RUN:   | llvm-readobj -r - | FileCheck %s --check-prefix=OBJ
; RUN: llc -mtriple=riscv32 -mattr=+xvortex,+relax -filetype=obj < %s \
; RUN:   | llvm-readobj -r - | FileCheck %s --check-prefix=OBJRELAX
; RUN: llc -mtriple=riscv32 -mattr=+xvortex,+relax < %s \
; RUN:   | FileCheck %s --check-prefix=NOWIN
; RUN: llc -mtriple=riscv32 -mattr=+relax -riscv-vortex-max-regs=64 < %s \
; RUN:   | FileCheck %s --check-prefix=NOWIN

; The linker must not rewrite window code, so linker relaxation is off with
; windows, in the object and in the assembly (which may be assembled again),
; also where XVortex is implied (+xvortextcu).
; WIN: .option norelax
; OBJ-NOT: R_RISCV_RELAX
; OBJRELAX: R_RISCV_RELAX
; NOWIN-NOT: .option norelax

@g = external global i32
declare i32 @ext(i32)
define i32 @f(i32 %a) {
  %v = load i32, ptr @g
  %s = add i32 %a, %v
  %r = call i32 @ext(i32 %s)
  ret i32 %r
}
