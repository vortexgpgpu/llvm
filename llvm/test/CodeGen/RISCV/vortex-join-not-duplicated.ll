; A divergent split is closed by exactly one vx_join. The first lane group to
; reach the join hands the warp to the other group, and only the last one
; carries on past it, with every lane; a copy of the join in each predecessor
; (early tail duplication of the join block) would give each group its own
; join, and the first group's lanes would never run what follows its copy --
; such as the reloads the register allocator puts there.
;
; The switch on a divergent value lowers to nested divergent branches; the
; inner join block is small enough for early tail duplication to copy it into
; both of its predecessors unless the join is marked not duplicable.
;
; RUN: llc -mtriple=riscv32 -mattr=+m,+a,+f,+xvortex,+zicond -O3 \
; RUN:   -vortex-divergence-max-bbs=65536 < %s | FileCheck %s --check-prefix=SPLIT
; RUN: llc -mtriple=riscv32 -mattr=+m,+a,+f,+xvortex,+zicond -O3 \
; RUN:   -vortex-divergence-max-bbs=65536 < %s | FileCheck %s --check-prefix=JOIN

; As many joins as splits.
; SPLIT-LABEL:   kernel_main:
; SPLIT-COUNT-2: vx_split
; SPLIT-NOT:     vx_split
; JOIN-LABEL:    kernel_main:
; JOIN-COUNT-2:  vx_join
; JOIN-NOT:      vx_join
define void @kernel_main(i32 %lane, ptr %p) {
entry:
  switch i32 %lane, label %common.ret [
    i32 0, label %b74
    i32 1, label %b5
    i32 3, label %b47
  ]

common.ret:
  ret void

b5:
  %v5 = load i64, ptr %p, align 8
  br label %common.ret

b47:
  %v47 = getelementptr i8, ptr %p, i32 4
  br label %common.ret

b74:
  %v74 = load i32, ptr %p, align 4
  br label %common.ret
}
