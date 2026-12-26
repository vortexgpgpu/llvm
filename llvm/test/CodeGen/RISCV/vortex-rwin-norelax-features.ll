; RUN: llc -riscv-vortex-max-regs=64 -filetype=obj < %s \
; RUN:   | llvm-readobj -r - | FileCheck %s

; With an empty TargetMachine feature string, as in a link-time optimization,
; each function's own features decide: window code carries no R_RISCV_RELAX,
; whether it names XVortex or a feature that implies it, while a function
; without XVortex keeps linker relaxation.

; CHECK-LABEL: Section ({{.*}}) .rela.text.vx {
; CHECK-NOT:     R_RISCV_RELAX
; CHECK:       }
; CHECK-LABEL: Section ({{.*}}) .rela.text.tcu {
; CHECK-NOT:     R_RISCV_RELAX
; CHECK:       }
; CHECK-LABEL: Section ({{.*}}) .rela.text.plain {
; CHECK:         R_RISCV_RELAX
; CHECK:       }

target triple = "riscv32-unknown-elf"

declare void @g()

define void @vx() "target-features"="+relax,+xvortex,+zfinx" section ".text.vx" {
  call void @g()
  ret void
}

define void @tcu() "target-features"="+relax,+xvortextcu,+zfinx" section ".text.tcu" {
  call void @g()
  ret void
}

define void @plain() "target-features"="+relax" section ".text.plain" {
  call void @g()
  ret void
}
