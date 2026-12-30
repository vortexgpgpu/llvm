; RUN: rm -rf %t && split-file %s %t
; RUN: llc -mtriple=riscv32 -mattr=+xvortex -riscv-vortex-max-regs=64 \
; RUN:   -start-before=riscv-vortex-reg-window %t/regs.mir -o %t/regs.s
; RUN: FileCheck %s --check-prefix=ASM < %t/regs.s
; RUN: llvm-mc -triple=riscv32 -mattr=+xvortex -filetype=obj %t/regs.s \
; RUN:   -o %t/regs-mc.o
; RUN: llvm-readobj -x .note.vortex %t/regs-mc.o | FileCheck %s --check-prefix=REGS
; RUN: llc -mtriple=riscv32 -mattr=+xvortex -riscv-vortex-max-regs=64 \
; RUN:   -start-before=riscv-vortex-reg-window %t/regs.mir -filetype=obj \
; RUN:   -o %t/regs.o
; RUN: llvm-readobj -x .note.vortex %t/regs.o | FileCheck %s --check-prefix=EXACT
; RUN: llc -mtriple=riscv32 -mattr=+xvortex -riscv-vortex-max-regs=256 \
; RUN:   %t/asm.ll -filetype=obj -o %t/asm.o
; RUN: llvm-readobj -x .note.vortex %t/asm.o | FileCheck %s --check-prefix=INLINE
; RUN: llc -mtriple=riscv32 -mattr=+xvortex -riscv-vortex-max-regs=64 \
; RUN:   %t/modasm.ll -filetype=obj -o %t/modasm.o
; RUN: llvm-readobj -x .note.vortex %t/modasm.o | FileCheck %s --check-prefix=MODASM
; RUN: llc -mtriple=riscv32 -mattr=+xvortex -riscv-vortex-max-regs=64 \
; RUN:   %t/insn.ll -filetype=obj -o %t/insn.o
; RUN: llvm-readobj -x .note.vortex %t/insn.o | FileCheck %s --check-prefix=INSN
; RUN: llc -mtriple=riscv32 -mattr=+xvortex -riscv-vortex-max-regs=64 \
; RUN:   %t/upper.ll -filetype=obj -o %t/upper.o
; RUN: llvm-readobj -x .note.vortex %t/upper.o | FileCheck %s --check-prefix=UPPER
; RUN: llc -mtriple=riscv32 -riscv-vortex-max-regs=64 %t/fnattr.ll \
; RUN:   -filetype=obj -o %t/fnattr.o
; RUN: llvm-readobj -x .note.vortex %t/fnattr.o | FileCheck %s --check-prefix=REGS
; RUN: llc -mtriple=riscv32 -mattr=+xvortex -riscv-vortex-max-regs=64 \
; RUN:   %t/plain.ll -filetype=obj -o %t/plain64.o
; RUN: llvm-readobj -x .note.vortex %t/plain64.o \
; RUN:   | FileCheck %s --check-prefix=PLAIN64
; RUN: llc -mtriple=riscv32 -mattr=+xvortex %t/plain.ll -filetype=obj \
; RUN:   -o %t/plain32.o
; RUN: llvm-readelf -S %t/plain32.o | FileCheck %s --check-prefix=NONOTE
; RUN: llc -mtriple=riscv64 -mattr=+xvortex -riscv-vortex-max-regs=64 \
; RUN:   %t/plain.ll -filetype=obj -o %t/plain-rv64.o
; RUN: llvm-readobj -x .note.vortex %t/plain-rv64.o \
; RUN:   | FileCheck %s --check-prefix=PLAIN64
; RUN: llc -mtriple=riscv32 -mattr=+xvortex -riscv-vortex-max-regs=256 \
; RUN:   %t/plain.ll -o %t/plain256.s
; RUN: FileCheck %s --check-prefix=ASM256 < %t/plain256.s
; RUN: llvm-mc -triple=riscv32 -mattr=+xvortex -filetype=obj %t/plain256.s \
; RUN:   -o %t/plain256.o
; RUN: llvm-readobj -x .note.vortex %t/plain256.o \
; RUN:   | FileCheck %s --check-prefix=PLAIN256

; The .note.vortex note (version 2) records the registers per thread the code
; names (the highest register an instruction names plus one, and 32 per
; window for a window write the compiler did not emit or a register inline
; asm names) and the register count it was built for, so that the loader can
; refuse code a device cannot run and give a warp only the registers it
; needs. Code that names only x0..x31 and was
; built for 32 registers has none. The object streamer computes it from the
; instructions it encodes, so inline asm, module asm, `.insn` and upper-case
; mnemonics count, and an assembly file gets it when it is assembled: the
; assembly itself carries no note, only the registers built for
; (.vortex_max_regs).

; ASM: .vortex_max_regs 64
; ASM-NOT: .note.vortex
; ASM256: .vortex_max_regs 256

;                namesz   descsz   type     "Vort"
; REGS:    0x00000000 07000000 0c000000 01000000 566f7274
;                "ex\0\0" version  named    built for
; REGS-NEXT: 0x00000010 65780000 02000000 40000000 40000000

; Straight to an object, the compiler's window writes add nothing to the
; registers its instructions name: x40 and x41, so 42. Through assembly text
; (above) the assembler cannot tell the compiler's window writes from any
; other, so it counts their whole window: 64.
; EXACT:      0x00000000 07000000 0c000000 01000000 566f7274
; EXACT-NEXT: 0x00000010 65780000 02000000 2a000000 40000000

; INLINE:  0x00000010 65780000 02000000 80000000 00010000

; Module asm writes window 7, more than the 64 registers built for.
; MODASM:  0x00000010 65780000 02000000 00010000 00010000
; INSN:    0x00000010 65780000 02000000 80000000 80000000
; UPPER:   0x00000010 65780000 02000000 c0000000 c0000000

; PLAIN64: 0x00000010 65780000 02000000 20000000 40000000
; PLAIN256: 0x00000010 65780000 02000000 20000000 00010000

; NONOTE-NOT: .note.vortex

;--- regs.mir
--- |
  define void @f() { ret void }
...
---
name: f
tracksRegLiveness: true
body: |
  bb.0:
    liveins: $x10, $x41
    $x40 = ADD $x41, $x10
    $x10 = ADD $x40, $x10
    PseudoRET implicit $x10
...

;--- asm.ll
define void @g() {
  call void asm sideeffect "vx_rwin 3, 0, 0, 0\0Avx_rwin 0, 0, 0, 0", ""()
  ret void
}

;--- plain.ll
define i32 @h(i32 %a, i32 %b) {
  %c = add i32 %a, %b
  ret i32 %c
}

;--- modasm.ll
module asm "  .text"
module asm "  vx_rwin 7, 7, 7, 7"
module asm "  addi x5, x5, 1"
module asm "  vx_rwin 0, 0, 0, 0"
define void @m() {
  ret void
}

;--- insn.ll
; vx_rwin 3, 0, 0, 0 written as .insn
define void @insn() {
  call void asm sideeffect ".insn r 0x5B, 0, 1, x3, x0, x0\0A\09addi x1, x0, 7\0A\09.insn r 0x5B, 0, 1, x0, x0, x0", ""()
  ret void
}

;--- upper.ll
define void @upper() {
  call void asm sideeffect "VX_RWIN 5, 0, 0, 0\0A\09VX_RWIN 0, 0, 0, 0", ""()
  ret void
}

;--- fnattr.ll
; XVortex only in the function's features (as under LTO).
define i32 @k(i32 %a) "target-features"="+xvortex" {
  %b = call i32 asm sideeffect "vx_rwin 1, 1, 0, 0\0A\09add x40, x41, x0\0A\09vx_rwin 0, 0, 0, 0\0A\09mv $0, $1", "=r,r"(i32 %a)
  ret i32 %b
}
