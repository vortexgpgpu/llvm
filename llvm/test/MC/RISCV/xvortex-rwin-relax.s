# RUN: llvm-mc -triple=riscv32 -mattr=+xvortex,+relax -filetype=obj %s \
# RUN:   | llvm-readobj -r - | FileCheck %s --check-prefix=WIN
# RUN: llvm-mc -triple=riscv32 -mattr=+xvortex,+relax -filetype=obj \
# RUN:   -riscv-vortex-max-regs=64 --defsym=NODIRECTIVE=1 %s \
# RUN:   | llvm-readobj -r - | FileCheck %s --check-prefix=WIN
# RUN: llvm-mc -triple=riscv32 -mattr=+xvortex,+relax -filetype=obj \
# RUN:   --defsym=NODIRECTIVE=1 %s \
# RUN:   | llvm-readobj -r - | FileCheck %s --check-prefix=NOWIN

# Window code (.vortex_max_regs or -riscv-vortex-max-regs above 32) lets the
# linker relax its calls and tail calls only: the hi/lo, PC-relative and
# TP-relative relocations carry no R_RISCV_RELAX, as their relaxed forms put gp
# or tp in a register field or delete an instruction a vx_rpfx may name.
# Without windows every relaxation stays.

.ifndef NODIRECTIVE
.vortex_max_regs 64
.endif

# WIN:      R_RISCV_CALL_PLT f 0x0
# WIN-NEXT: R_RISCV_RELAX - 0x0
# WIN-NEXT: R_RISCV_CALL_PLT f 0x0
# WIN-NEXT: R_RISCV_RELAX - 0x0
# WIN-NEXT: R_RISCV_HI20 g 0x0
# WIN-NEXT: R_RISCV_LO12_I g 0x0
# WIN-NEXT: R_RISCV_PCREL_HI20 g 0x0
# WIN-NEXT: R_RISCV_PCREL_LO12_I .Lpc 0x0
# WIN-NEXT: R_RISCV_TPREL_HI20 t 0x0
# WIN-NEXT: R_RISCV_TPREL_ADD t 0x0
# WIN-NEXT: R_RISCV_TPREL_LO12_S t 0x0
# WIN-NEXT: }

# NOWIN:      R_RISCV_CALL_PLT f 0x0
# NOWIN-NEXT: R_RISCV_RELAX - 0x0
# NOWIN-NEXT: R_RISCV_CALL_PLT f 0x0
# NOWIN-NEXT: R_RISCV_RELAX - 0x0
# NOWIN-NEXT: R_RISCV_HI20 g 0x0
# NOWIN-NEXT: R_RISCV_RELAX - 0x0
# NOWIN-NEXT: R_RISCV_LO12_I g 0x0
# NOWIN-NEXT: R_RISCV_RELAX - 0x0
# NOWIN-NEXT: R_RISCV_PCREL_HI20 g 0x0
# NOWIN-NEXT: R_RISCV_RELAX - 0x0
# NOWIN-NEXT: R_RISCV_PCREL_LO12_I .Lpc 0x0
# NOWIN-NEXT: R_RISCV_RELAX - 0x0
# NOWIN-NEXT: R_RISCV_TPREL_HI20 t 0x0
# NOWIN-NEXT: R_RISCV_RELAX - 0x0
# NOWIN-NEXT: R_RISCV_TPREL_ADD t 0x0
# NOWIN-NEXT: R_RISCV_RELAX - 0x0
# NOWIN-NEXT: R_RISCV_TPREL_LO12_S t 0x0
# NOWIN-NEXT: R_RISCV_RELAX - 0x0
# NOWIN-NEXT: }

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
