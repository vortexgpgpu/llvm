# REQUIRES: riscv
# RUN: rm -rf %t && split-file %s %t && cd %t

## Vortex register-window code (.vortex_max_regs above 32) carries
## R_RISCV_RELAX on its calls only: the linker turns them into jal, and leaves
## the hi/lo, PC-relative and TP-relative sequences as they are, even where
## gp and tp are in reach, since their relaxed forms write gp or tp into a
## register field that may be under a nonzero window.

# RUN: llvm-mc -filetype=obj -triple=riscv32-unknown-elf -mattr=+xvortex,+relax a.s -o a.o
# RUN: ld.lld --relax-gp --undefined=__global_pointer$ a.o lds -o a
# RUN: llvm-objdump -d -M no-aliases --no-show-raw-insn a | FileCheck %s

# CHECK-LABEL: <_start>:
# CHECK-NEXT:    jal ra, {{.*}} <f>
# CHECK-NEXT:    jal zero, {{.*}} <f>
# CHECK-NEXT:    lui a0, 0x200
# CHECK-NEXT:    lw a0, 0x0(a0)
# CHECK-EMPTY:
# CHECK-NEXT:  <.Lpc>:
# CHECK-NEXT:    auipc a1, 0x200
# CHECK-NEXT:    lw a1, -0x10(a1)
# CHECK-NEXT:    lui a2, 0x0
# CHECK-NEXT:    add a2, a2, tp
# CHECK-NEXT:    sw a0, 0x0(a2)
# CHECK-LABEL: <f>:

#--- a.s
.vortex_max_regs 64
.global _start
_start:
  call f
  tail f
  lui a0, %hi(g)
  lw a0, %lo(g)(a0)
.Lpc:
  auipc a1, %pcrel_hi(g)
  lw a1, %pcrel_lo(.Lpc)(a1)
  lui a2, %tprel_hi(t)
  add a2, a2, tp, %tprel_add(t)
  sw a0, %tprel_lo(t)(a2)
f:
  ret

.section .sdata,"aw"
g: .word 1

.section .tbss,"awT",@nobits
t: .word 0

#--- lds
SECTIONS {
  .text : { *(.text) }
  .sdata 0x200000 : { *(.sdata) }
  .tbss : { *(.tbss) }
}
