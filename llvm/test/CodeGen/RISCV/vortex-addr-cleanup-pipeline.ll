; RUN: llc -mtriple=riscv32 -mattr=+m,+xvortex -riscv-vortex-max-regs=256 \
; RUN:   -debug-pass=Structure < %s -o /dev/null 2>&1 \
; RUN:   | FileCheck %s --check-prefix=ON
; RUN: llc -mtriple=riscv32 -mattr=+m,+xvortex -riscv-vortex-max-regs=256 \
; RUN:   -riscv-vortex-addr-cleanup=0 -debug-pass=Structure < %s -o /dev/null 2>&1 \
; RUN:   | FileCheck %s --check-prefix=OFF
; RUN: llc -mtriple=riscv32 -mattr=+m,+xvortex -riscv-vortex-max-regs=32 \
; RUN:   -riscv-vortex-addr-cleanup -debug-pass=Structure < %s -o /dev/null 2>&1 \
; RUN:   | FileCheck %s --check-prefix=OFF
; RUN: llc -O0 -mtriple=riscv32 -mattr=+m,+xvortex -riscv-vortex-max-regs=256 \
; RUN:   -riscv-vortex-addr-cleanup -debug-pass=Structure < %s -o /dev/null 2>&1 \
; RUN:   | FileCheck %s --check-prefix=OFF

; -riscv-vortex-addr-cleanup adds the straight-line address passes after the
; RISC-V IR preparation and before loop strength reduction, only with register
; windows and only when optimizing.

; ON:      RISC-V CodeGenPrepare
; ON-NEXT: Split GEPs to a variadic base and a constant offset for better CSE
; ON-NEXT: Scalar Evolution Analysis
; ON-NEXT: Straight line strength reduction
; ON-NEXT: Early CSE
; ON-NEXT: Scalar Evolution Analysis
; ON-NEXT: Nary reassociation
; ON-NEXT: Early CSE
; ON:      Loop Strength Reduction

; OFF-NOT: Split GEPs to a variadic base
; OFF-NOT: Straight line strength reduction
; OFF-NOT: Nary reassociation

define void @f() {
  ret void
}
