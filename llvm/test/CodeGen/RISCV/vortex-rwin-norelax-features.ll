; RUN: llc -riscv-vortex-max-regs=64 -filetype=obj < %s \
; RUN:   | llvm-readobj -r - | FileCheck %s

; With an empty TargetMachine feature string, as in a link-time optimization,
; each function's own features decide: window code relaxes only its calls,
; whether it names XVortex or a feature that implies it; window code with
; compressed instructions carries no R_RISCV_RELAX; a function without XVortex
; keeps every linker relaxation.

; CHECK-LABEL: Section ({{.*}}) .rela.text.vx {
; CHECK:         R_RISCV_HI20 v 0x0
; CHECK-NEXT:    R_RISCV_LO12_I v 0x0
; CHECK-NEXT:    R_RISCV_CALL_PLT g 0x0
; CHECK-NEXT:    R_RISCV_RELAX - 0x0
; CHECK-NEXT:  }
; CHECK-LABEL: Section ({{.*}}) .rela.text.tcu {
; CHECK:         R_RISCV_HI20 v 0x0
; CHECK-NEXT:    R_RISCV_LO12_I v 0x0
; CHECK-NEXT:    R_RISCV_CALL_PLT g 0x0
; CHECK-NEXT:    R_RISCV_RELAX - 0x0
; CHECK-NEXT:  }
; CHECK-LABEL: Section ({{.*}}) .rela.text.rvc {
; CHECK-NOT:     R_RISCV_RELAX
; CHECK:       }
; CHECK-LABEL: Section ({{.*}}) .rela.text.plain {
; CHECK:         R_RISCV_HI20 v 0x0
; CHECK-NEXT:    R_RISCV_RELAX - 0x0
; CHECK:       }

target triple = "riscv32-unknown-elf"

@v = external global i32
declare void @g(i32)

define void @vx() "target-features"="+relax,+xvortex,+zfinx" section ".text.vx" {
  %x = load i32, ptr @v
  call void @g(i32 %x)
  ret void
}

define void @tcu() "target-features"="+relax,+xvortextcu,+zfinx" section ".text.tcu" {
  %x = load i32, ptr @v
  call void @g(i32 %x)
  ret void
}

define void @rvc() "target-features"="+relax,+xvortex,+zfinx,+c" section ".text.rvc" {
  %x = load i32, ptr @v
  call void @g(i32 %x)
  ret void
}

define void @plain() "target-features"="+relax" section ".text.plain" {
  %x = load i32, ptr @v
  call void @g(i32 %x)
  ret void
}
