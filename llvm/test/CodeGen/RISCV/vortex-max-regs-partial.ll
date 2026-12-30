;; RUN: rm -rf %t && split-file %s %t
;; RUN: llc -mtriple=riscv32 -mattr=+xvortex -riscv-vortex-max-regs=40 \
;; RUN:   %t/pressure.ll -o - | FileCheck %s --check-prefix=R40
;; RUN: llc -mtriple=riscv32 -mattr=+xvortex -riscv-vortex-max-regs=44 \
;; RUN:   %t/pressure.ll -o - | FileCheck %s --check-prefix=R44
;; RUN: llc -mtriple=riscv64 -mattr=+xvortex -riscv-vortex-max-regs=44 \
;; RUN:   %t/pressure.ll -o - | FileCheck %s --check-prefix=R44
;; RUN: llc -mtriple=riscv32 -mattr=+xvortex -riscv-vortex-max-regs=40 \
;; RUN:   %t/pressure.ll -filetype=obj -o %t/p40.o
;; RUN: llvm-readobj -x .note.vortex %t/p40.o | FileCheck %s --check-prefix=N40
;; RUN: llc -mtriple=riscv32 -mattr=+xvortex -riscv-vortex-max-regs=44 \
;; RUN:   %t/pressure.ll -filetype=obj -o %t/p44.o
;; RUN: llvm-readobj -x .note.vortex %t/p44.o | FileCheck %s --check-prefix=N44
;; RUN: llc -mtriple=riscv32 -mattr=+xvortex -riscv-vortex-max-regs=64 \
;; RUN:   -start-before=riscv-vortex-reg-window %t/x40.mir -filetype=obj \
;; RUN:   -o %t/x40.o
;; RUN: llvm-readobj -x .note.vortex %t/x40.o | FileCheck %s --check-prefix=N41
;; RUN: llc -mtriple=riscv32 -mattr=+xvortex -riscv-vortex-max-regs=40 \
;; RUN:   %t/asm.ll -filetype=obj -o %t/asm.o
;; RUN: llvm-readobj -x .note.vortex %t/asm.o | FileCheck %s --check-prefix=ASM
;; RUN: not llc -mtriple=riscv32 -mattr=+xvortex -riscv-vortex-max-regs=42 \
;; RUN:   %t/pressure.ll -o /dev/null 2>&1 | FileCheck %s --check-prefix=BAD

;; -riscv-vortex-max-regs takes any multiple of 4 from 32 to 256. Above a
;; multiple of 32 the last window is partly used: register allocation never
;; reaches the registers from the count up, and .note.vortex (version 2)
;; records the registers the code names exactly (the highest plus one), so
;; that the loader gives a warp only those. Inline asm, whose text runs with
;; the windows at zero, counts the whole window of any register above x31 it
;; names, and the registers built for grow to match.

; R40-NOT: {{[[:<:]]x(4[0-9]|[5-9][0-9]|[1-9][0-9][0-9])[[:>:]]}}
; R44-NOT: {{[[:<:]]x(4[4-9]|[5-9][0-9]|[1-9][0-9][0-9])[[:>:]]}}

;;                version  named    built for
; N40: 0x00000010 65780000 02000000 28000000 28000000
; N44: 0x00000010 65780000 02000000 2c000000 2c000000
; N41: 0x00000010 65780000 02000000 29000000 40000000
; ASM: 0x00000010 65780000 02000000 40000000 40000000

; BAD: -riscv-vortex-max-regs must be a multiple of 4 from 32 to 256
; BAD-NOT: Stack dump

;--- pressure.ll
;; 48 values live at once.
define void @p(ptr %a, ptr %b) {
  %g0 = getelementptr i32, ptr %a, i32 0
  %v0 = load volatile i32, ptr %g0
  %g1 = getelementptr i32, ptr %a, i32 1
  %v1 = load volatile i32, ptr %g1
  %g2 = getelementptr i32, ptr %a, i32 2
  %v2 = load volatile i32, ptr %g2
  %g3 = getelementptr i32, ptr %a, i32 3
  %v3 = load volatile i32, ptr %g3
  %g4 = getelementptr i32, ptr %a, i32 4
  %v4 = load volatile i32, ptr %g4
  %g5 = getelementptr i32, ptr %a, i32 5
  %v5 = load volatile i32, ptr %g5
  %g6 = getelementptr i32, ptr %a, i32 6
  %v6 = load volatile i32, ptr %g6
  %g7 = getelementptr i32, ptr %a, i32 7
  %v7 = load volatile i32, ptr %g7
  %g8 = getelementptr i32, ptr %a, i32 8
  %v8 = load volatile i32, ptr %g8
  %g9 = getelementptr i32, ptr %a, i32 9
  %v9 = load volatile i32, ptr %g9
  %g10 = getelementptr i32, ptr %a, i32 10
  %v10 = load volatile i32, ptr %g10
  %g11 = getelementptr i32, ptr %a, i32 11
  %v11 = load volatile i32, ptr %g11
  %g12 = getelementptr i32, ptr %a, i32 12
  %v12 = load volatile i32, ptr %g12
  %g13 = getelementptr i32, ptr %a, i32 13
  %v13 = load volatile i32, ptr %g13
  %g14 = getelementptr i32, ptr %a, i32 14
  %v14 = load volatile i32, ptr %g14
  %g15 = getelementptr i32, ptr %a, i32 15
  %v15 = load volatile i32, ptr %g15
  %g16 = getelementptr i32, ptr %a, i32 16
  %v16 = load volatile i32, ptr %g16
  %g17 = getelementptr i32, ptr %a, i32 17
  %v17 = load volatile i32, ptr %g17
  %g18 = getelementptr i32, ptr %a, i32 18
  %v18 = load volatile i32, ptr %g18
  %g19 = getelementptr i32, ptr %a, i32 19
  %v19 = load volatile i32, ptr %g19
  %g20 = getelementptr i32, ptr %a, i32 20
  %v20 = load volatile i32, ptr %g20
  %g21 = getelementptr i32, ptr %a, i32 21
  %v21 = load volatile i32, ptr %g21
  %g22 = getelementptr i32, ptr %a, i32 22
  %v22 = load volatile i32, ptr %g22
  %g23 = getelementptr i32, ptr %a, i32 23
  %v23 = load volatile i32, ptr %g23
  %g24 = getelementptr i32, ptr %a, i32 24
  %v24 = load volatile i32, ptr %g24
  %g25 = getelementptr i32, ptr %a, i32 25
  %v25 = load volatile i32, ptr %g25
  %g26 = getelementptr i32, ptr %a, i32 26
  %v26 = load volatile i32, ptr %g26
  %g27 = getelementptr i32, ptr %a, i32 27
  %v27 = load volatile i32, ptr %g27
  %g28 = getelementptr i32, ptr %a, i32 28
  %v28 = load volatile i32, ptr %g28
  %g29 = getelementptr i32, ptr %a, i32 29
  %v29 = load volatile i32, ptr %g29
  %g30 = getelementptr i32, ptr %a, i32 30
  %v30 = load volatile i32, ptr %g30
  %g31 = getelementptr i32, ptr %a, i32 31
  %v31 = load volatile i32, ptr %g31
  %g32 = getelementptr i32, ptr %a, i32 32
  %v32 = load volatile i32, ptr %g32
  %g33 = getelementptr i32, ptr %a, i32 33
  %v33 = load volatile i32, ptr %g33
  %g34 = getelementptr i32, ptr %a, i32 34
  %v34 = load volatile i32, ptr %g34
  %g35 = getelementptr i32, ptr %a, i32 35
  %v35 = load volatile i32, ptr %g35
  %g36 = getelementptr i32, ptr %a, i32 36
  %v36 = load volatile i32, ptr %g36
  %g37 = getelementptr i32, ptr %a, i32 37
  %v37 = load volatile i32, ptr %g37
  %g38 = getelementptr i32, ptr %a, i32 38
  %v38 = load volatile i32, ptr %g38
  %g39 = getelementptr i32, ptr %a, i32 39
  %v39 = load volatile i32, ptr %g39
  %g40 = getelementptr i32, ptr %a, i32 40
  %v40 = load volatile i32, ptr %g40
  %g41 = getelementptr i32, ptr %a, i32 41
  %v41 = load volatile i32, ptr %g41
  %g42 = getelementptr i32, ptr %a, i32 42
  %v42 = load volatile i32, ptr %g42
  %g43 = getelementptr i32, ptr %a, i32 43
  %v43 = load volatile i32, ptr %g43
  %g44 = getelementptr i32, ptr %a, i32 44
  %v44 = load volatile i32, ptr %g44
  %g45 = getelementptr i32, ptr %a, i32 45
  %v45 = load volatile i32, ptr %g45
  %g46 = getelementptr i32, ptr %a, i32 46
  %v46 = load volatile i32, ptr %g46
  %g47 = getelementptr i32, ptr %a, i32 47
  %v47 = load volatile i32, ptr %g47
  %h0 = getelementptr i32, ptr %b, i32 0
  store volatile i32 %v47, ptr %h0
  %h1 = getelementptr i32, ptr %b, i32 1
  store volatile i32 %v46, ptr %h1
  %h2 = getelementptr i32, ptr %b, i32 2
  store volatile i32 %v45, ptr %h2
  %h3 = getelementptr i32, ptr %b, i32 3
  store volatile i32 %v44, ptr %h3
  %h4 = getelementptr i32, ptr %b, i32 4
  store volatile i32 %v43, ptr %h4
  %h5 = getelementptr i32, ptr %b, i32 5
  store volatile i32 %v42, ptr %h5
  %h6 = getelementptr i32, ptr %b, i32 6
  store volatile i32 %v41, ptr %h6
  %h7 = getelementptr i32, ptr %b, i32 7
  store volatile i32 %v40, ptr %h7
  %h8 = getelementptr i32, ptr %b, i32 8
  store volatile i32 %v39, ptr %h8
  %h9 = getelementptr i32, ptr %b, i32 9
  store volatile i32 %v38, ptr %h9
  %h10 = getelementptr i32, ptr %b, i32 10
  store volatile i32 %v37, ptr %h10
  %h11 = getelementptr i32, ptr %b, i32 11
  store volatile i32 %v36, ptr %h11
  %h12 = getelementptr i32, ptr %b, i32 12
  store volatile i32 %v35, ptr %h12
  %h13 = getelementptr i32, ptr %b, i32 13
  store volatile i32 %v34, ptr %h13
  %h14 = getelementptr i32, ptr %b, i32 14
  store volatile i32 %v33, ptr %h14
  %h15 = getelementptr i32, ptr %b, i32 15
  store volatile i32 %v32, ptr %h15
  %h16 = getelementptr i32, ptr %b, i32 16
  store volatile i32 %v31, ptr %h16
  %h17 = getelementptr i32, ptr %b, i32 17
  store volatile i32 %v30, ptr %h17
  %h18 = getelementptr i32, ptr %b, i32 18
  store volatile i32 %v29, ptr %h18
  %h19 = getelementptr i32, ptr %b, i32 19
  store volatile i32 %v28, ptr %h19
  %h20 = getelementptr i32, ptr %b, i32 20
  store volatile i32 %v27, ptr %h20
  %h21 = getelementptr i32, ptr %b, i32 21
  store volatile i32 %v26, ptr %h21
  %h22 = getelementptr i32, ptr %b, i32 22
  store volatile i32 %v25, ptr %h22
  %h23 = getelementptr i32, ptr %b, i32 23
  store volatile i32 %v24, ptr %h23
  %h24 = getelementptr i32, ptr %b, i32 24
  store volatile i32 %v23, ptr %h24
  %h25 = getelementptr i32, ptr %b, i32 25
  store volatile i32 %v22, ptr %h25
  %h26 = getelementptr i32, ptr %b, i32 26
  store volatile i32 %v21, ptr %h26
  %h27 = getelementptr i32, ptr %b, i32 27
  store volatile i32 %v20, ptr %h27
  %h28 = getelementptr i32, ptr %b, i32 28
  store volatile i32 %v19, ptr %h28
  %h29 = getelementptr i32, ptr %b, i32 29
  store volatile i32 %v18, ptr %h29
  %h30 = getelementptr i32, ptr %b, i32 30
  store volatile i32 %v17, ptr %h30
  %h31 = getelementptr i32, ptr %b, i32 31
  store volatile i32 %v16, ptr %h31
  %h32 = getelementptr i32, ptr %b, i32 32
  store volatile i32 %v15, ptr %h32
  %h33 = getelementptr i32, ptr %b, i32 33
  store volatile i32 %v14, ptr %h33
  %h34 = getelementptr i32, ptr %b, i32 34
  store volatile i32 %v13, ptr %h34
  %h35 = getelementptr i32, ptr %b, i32 35
  store volatile i32 %v12, ptr %h35
  %h36 = getelementptr i32, ptr %b, i32 36
  store volatile i32 %v11, ptr %h36
  %h37 = getelementptr i32, ptr %b, i32 37
  store volatile i32 %v10, ptr %h37
  %h38 = getelementptr i32, ptr %b, i32 38
  store volatile i32 %v9, ptr %h38
  %h39 = getelementptr i32, ptr %b, i32 39
  store volatile i32 %v8, ptr %h39
  %h40 = getelementptr i32, ptr %b, i32 40
  store volatile i32 %v7, ptr %h40
  %h41 = getelementptr i32, ptr %b, i32 41
  store volatile i32 %v6, ptr %h41
  %h42 = getelementptr i32, ptr %b, i32 42
  store volatile i32 %v5, ptr %h42
  %h43 = getelementptr i32, ptr %b, i32 43
  store volatile i32 %v4, ptr %h43
  %h44 = getelementptr i32, ptr %b, i32 44
  store volatile i32 %v3, ptr %h44
  %h45 = getelementptr i32, ptr %b, i32 45
  store volatile i32 %v2, ptr %h45
  %h46 = getelementptr i32, ptr %b, i32 46
  store volatile i32 %v1, ptr %h46
  %h47 = getelementptr i32, ptr %b, i32 47
  store volatile i32 %v0, ptr %h47
  ret void
}

;--- x40.mir
--- |
  define void @f() { ret void }
...
---
name: f
tracksRegLiveness: true
body: |
  bb.0:
    liveins: $x10
    $x40 = ADD $x10, $x10
    $x10 = ADD $x40, $x10
    PseudoRET implicit $x10
...

;--- asm.ll
define void @g() {
  call void asm sideeffect "vx_rpfx 1, 0, 0, 0\0Aaddi x33, x0, 1", ""()
  ret void
}
