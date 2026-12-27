; RUN: llc -mtriple=riscv32 -mattr=+xvortex,+m,+relax -riscv-vortex-max-regs=64 \
; RUN:   -filetype=obj < %s | llvm-readobj -r - | FileCheck %s --check-prefix=OBJ
; RUN: llc -mtriple=riscv32 -mattr=+xvortex,+m,+relax -riscv-vortex-max-regs=64 \
; RUN:   < %s | llvm-mc -triple=riscv32 -mattr=+xvortex,+m,+relax -filetype=obj \
; RUN:   | llvm-readobj -r - | FileCheck %s --check-prefix=ASM
; RUN: llc -mtriple=riscv32 -mattr=+xvortex,+m,+c,+relax \
; RUN:   -riscv-vortex-max-regs=64 -filetype=obj < %s \
; RUN:   | llvm-readobj -r - | FileCheck %s --check-prefix=RVC

; Window code keeps the linker relaxation of a TP-relative access (the lui and
; the add deleted, tp written into the base field of the %tprel_lo load or
; store) where code generation checked it: no vx_rpfx names the lui or the
; add, and every %tprel_lo base is one of x0..x31, so tp lands in window 0.
; A function with inline asm keeps all of its accesses. Assembly does not
; show the check, so assembling the text output again relaxes none, and with
; compressed instructions nothing is relaxed.

; OBJ-LABEL: Section ({{.*}}) .rela.text {
; OBJ:      R_RISCV_TPREL_HI20 t 0x0
; OBJ-NEXT: R_RISCV_RELAX - 0x0
; OBJ-NEXT: R_RISCV_TPREL_ADD t 0x0
; OBJ-NEXT: R_RISCV_RELAX - 0x0
; OBJ-NEXT: R_RISCV_TPREL_LO12_I t 0x0
; OBJ-NEXT: R_RISCV_RELAX - 0x0
; OBJ:      R_RISCV_TPREL_HI20 t 0x0
; OBJ-NEXT: R_RISCV_RELAX - 0x0
; OBJ-NEXT: R_RISCV_TPREL_ADD t 0x0
; OBJ-NEXT: R_RISCV_RELAX - 0x0
; OBJ-NEXT: R_RISCV_TPREL_LO12_I t 0x0
; OBJ-NEXT: R_RISCV_RELAX - 0x0
; OBJ-NEXT: R_RISCV_TPREL_LO12_S t 0x0
; OBJ-NEXT: R_RISCV_RELAX - 0x0
; OBJ:      R_RISCV_TPREL_HI20 u 0x0
; OBJ-NEXT: R_RISCV_TPREL_ADD u 0x0
; OBJ-NEXT: R_RISCV_TPREL_LO12_I u 0x0
; OBJ-NEXT: }

; ASM-LABEL: Section ({{.*}}) .rela.text {
; ASM:       R_RISCV_TPREL_HI20 t 0x0
; ASM-NOT:   R_RISCV_RELAX
; ASM:       }

; RVC-NOT: R_RISCV_RELAX

@t = thread_local(localexec) global i32 0
@u = thread_local(localexec) global i32 0

define i32 @get() {
  %v = load i32, ptr @t
  ret i32 %v
}

define void @inc(i32 %a) {
  %v = load i32, ptr @t
  %s = add i32 %v, %a
  store i32 %s, ptr @t
  ret void
}

define i32 @asm(i32 %a) {
  %v = load i32, ptr @u
  %r = call i32 asm "addi $0, $1, 1", "=r,r"(i32 %v)
  ret i32 %r
}
