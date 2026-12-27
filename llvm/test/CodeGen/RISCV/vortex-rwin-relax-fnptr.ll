; RUN: llc -code-model=medium -riscv-vortex-max-regs=64 -filetype=obj < %s \
; RUN:   | llvm-readobj -r - | FileCheck %s

; The module has no relax feature (llc without -mattr, or an LTO link) while
; the functions have it. Window code keeps R_RISCV_RELAX on its calls only,
; and the linker shrinks them, so every other PC-relative fixup must stay a
; relocation: the address of the local @cb, resolved by the assembler, would
; miss it by the bytes the relaxed calls before it lose.

; CHECK-LABEL: Section ({{.*}}) .rela.text {
; CHECK:       R_RISCV_CALL_PLT ext 0x0
; CHECK-NEXT:  R_RISCV_RELAX - 0x0
; CHECK:       R_RISCV_PCREL_HI20 cb 0x0
; CHECK-NEXT:  R_RISCV_PCREL_LO12_I .Lpcrel_hi0 0x0
; CHECK-NEXT:  R_RISCV_CALL_PLT take 0x0
; CHECK-NEXT:  R_RISCV_RELAX - 0x0
; CHECK-NEXT:  }

target triple = "riscv32-unknown-elf"

declare void @ext(i32)
declare void @take(ptr)

define internal void @cb(i32 %x) #0 {
  call void @ext(i32 %x)
  ret void
}

define void @k() #0 {
  call void @ext(i32 1)
  call void @ext(i32 2)
  call void @take(ptr @cb)
  ret void
}

attributes #0 = { nounwind "target-features"="+m,+relax,+xvortex,-c" }
