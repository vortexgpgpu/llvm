# REQUIRES: riscv
## RV32 keeps a relocation addend as a sign-extended 64-bit value. The written
## 32-bit addend of a R_RISCV_RELATIVE must read back the same way, or
## --check-dynamic-relocations (the default with assertions) reports an
## internal error for any target address at or above 2 GiB.

# RUN: llvm-mc -filetype=obj -triple=riscv32 %s -o %t.o
# RUN: ld.lld %t.o -pie --image-base=0x80000000 --apply-dynamic-relocs \
# RUN:   --check-dynamic-relocations -o %t 2>&1 | FileCheck %s --allow-empty --check-prefix=NOERR
# RUN: llvm-readobj -r %t | FileCheck %s --check-prefix=RELOC
# RUN: llvm-readelf -x .data %t | FileCheck %s --check-prefix=DATA

# NOERR-NOT: internal linker error

# RELOC:      .rela.dyn {
# RELOC-NEXT:   0x800031E8 R_RISCV_RELATIVE - 0x800031E8
# RELOC-NEXT: }

## The applied addend is the 32-bit address of b.
# DATA: Hex dump of section '.data':
# DATA-NEXT: 0x800031e8 e8310080

.globl _start
_start:
  ret

.data
b:
.long b
