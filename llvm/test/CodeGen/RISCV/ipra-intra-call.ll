; RUN: llc -mtriple=riscv32 -enable-ipra < %s | FileCheck %s
; RUN: llc -mtriple=riscv32 -enable-ipra -enable-machine-outliner=always < %s \
; RUN:   | FileCheck %s --check-prefixes=CHECK,ALWAYS
; RUN: llc -mtriple=riscv32 -enable-ipra -print-regusage -o /dev/null < %s 2>&1 \
; RUN:   | FileCheck %s --check-prefix=X6
; RUN: llc -mtriple=riscv64 -enable-ipra -print-regusage -o /dev/null < %s 2>&1 \
; RUN:   | FileCheck %s --check-prefix=X6
; RUN: llc -mtriple=riscv32 -mattr=+experimental-zicfilp -enable-ipra \
; RUN:   -print-regusage -o /dev/null < %s 2>&1 | FileCheck %s --check-prefix=X7

; With interprocedural register allocation a caller keeps values in the
; registers a callee is reported not to clobber. Two registers a call can
; clobber are defined by no instruction of the callee when its clobbers are
; collected: the register a tail call expands through (t1, or t2 with Zicfilp),
; reported for functions with a tail call, and t0, which links the calls the
; machine outliner inserts afterwards, reported (with the tail-call register)
; for the minsize functions it outlines from by default. Under IPRA it outlines
; from no other function, even when told to outline from all: with
; -enable-machine-outliner=always, @plain_1 and @plain_2 keep their common code,
; and they report neither register.
; Otherwise @top keeps values in t0 or t1 across its calls.

; X6-DAG: tail_g Clobbered Registers: $x6 $x11 {{.*}}
; X6-DAG: outlined_1 Clobbered Registers: $x5 $x6 $x11 {{.*}}
; X6-DAG: plain_1 Clobbered Registers: $x11 {{.*}}
; X7-DAG: tail_g Clobbered Registers: $x7 $x11 {{.*}}
; X7-DAG: outlined_1 Clobbered Registers: $x5 $x7 $x11 {{.*}}
; X7-DAG: plain_1 Clobbered Registers: $x11 {{.*}}

; CHECK-LABEL: tail_g:
; CHECK:         tail g
; CHECK-LABEL: outlined_1:
; CHECK:         call t0, OUTLINED_FUNCTION_0
; ALWAYS-LABEL:  plain_1:
; ALWAYS-NOT:    OUTLINED
; ALWAYS:        ret
; CHECK-LABEL: top:
; CHECK-NOT:     {{[[:space:]]t[01],}}
; CHECK:         ret

define internal void @g(ptr %p) noinline nounwind {
  store i32 1, ptr %p
  ret void
}

define internal void @tail_g(ptr %p) noinline nounwind {
  tail call void @g(ptr %p)
  ret void
}

; Two minsize functions with a common sequence, which the outliner moves out.
define internal void @outlined_1(ptr %q) noinline nounwind minsize {
  %s0_0 = getelementptr i32, ptr %q, i32 0
  store volatile i32 3, ptr %s0_0
  %s0_1 = getelementptr i32, ptr %q, i32 1
  store volatile i32 10, ptr %s0_1
  %s0_2 = getelementptr i32, ptr %q, i32 2
  store volatile i32 17, ptr %s0_2
  %s0_3 = getelementptr i32, ptr %q, i32 3
  store volatile i32 24, ptr %s0_3
  %s0_4 = getelementptr i32, ptr %q, i32 4
  store volatile i32 31, ptr %s0_4
  %s0_5 = getelementptr i32, ptr %q, i32 5
  store volatile i32 38, ptr %s0_5
  %s0_6 = getelementptr i32, ptr %q, i32 6
  store volatile i32 45, ptr %s0_6
  %s0_7 = getelementptr i32, ptr %q, i32 7
  store volatile i32 52, ptr %s0_7
  store volatile i32 99, ptr %q
  ret void
}

define internal void @outlined_2(ptr %q) noinline nounwind minsize {
  %s1_0 = getelementptr i32, ptr %q, i32 0
  store volatile i32 3, ptr %s1_0
  %s1_1 = getelementptr i32, ptr %q, i32 1
  store volatile i32 10, ptr %s1_1
  %s1_2 = getelementptr i32, ptr %q, i32 2
  store volatile i32 17, ptr %s1_2
  %s1_3 = getelementptr i32, ptr %q, i32 3
  store volatile i32 24, ptr %s1_3
  %s1_4 = getelementptr i32, ptr %q, i32 4
  store volatile i32 31, ptr %s1_4
  %s1_5 = getelementptr i32, ptr %q, i32 5
  store volatile i32 38, ptr %s1_5
  %s1_6 = getelementptr i32, ptr %q, i32 6
  store volatile i32 45, ptr %s1_6
  %s1_7 = getelementptr i32, ptr %q, i32 7
  store volatile i32 52, ptr %s1_7
  store volatile i32 77, ptr %q
  ret void
}

; The same without minsize.
define internal void @plain_1(ptr %q) noinline nounwind {
  %s2_0 = getelementptr i32, ptr %q, i32 0
  store volatile i32 3, ptr %s2_0
  %s2_1 = getelementptr i32, ptr %q, i32 1
  store volatile i32 10, ptr %s2_1
  %s2_2 = getelementptr i32, ptr %q, i32 2
  store volatile i32 17, ptr %s2_2
  %s2_3 = getelementptr i32, ptr %q, i32 3
  store volatile i32 24, ptr %s2_3
  %s2_4 = getelementptr i32, ptr %q, i32 4
  store volatile i32 31, ptr %s2_4
  %s2_5 = getelementptr i32, ptr %q, i32 5
  store volatile i32 38, ptr %s2_5
  %s2_6 = getelementptr i32, ptr %q, i32 6
  store volatile i32 45, ptr %s2_6
  %s2_7 = getelementptr i32, ptr %q, i32 7
  store volatile i32 52, ptr %s2_7
  store volatile i32 55, ptr %q
  ret void
}

define internal void @plain_2(ptr %q) noinline nounwind {
  %s3_0 = getelementptr i32, ptr %q, i32 0
  store volatile i32 3, ptr %s3_0
  %s3_1 = getelementptr i32, ptr %q, i32 1
  store volatile i32 10, ptr %s3_1
  %s3_2 = getelementptr i32, ptr %q, i32 2
  store volatile i32 17, ptr %s3_2
  %s3_3 = getelementptr i32, ptr %q, i32 3
  store volatile i32 24, ptr %s3_3
  %s3_4 = getelementptr i32, ptr %q, i32 4
  store volatile i32 31, ptr %s3_4
  %s3_5 = getelementptr i32, ptr %q, i32 5
  store volatile i32 38, ptr %s3_5
  %s3_6 = getelementptr i32, ptr %q, i32 6
  store volatile i32 45, ptr %s3_6
  %s3_7 = getelementptr i32, ptr %q, i32 7
  store volatile i32 52, ptr %s3_7
  store volatile i32 33, ptr %q
  ret void
}

define void @top(ptr %p) nounwind {
  %v0 = load volatile i32, ptr %p
  %v1 = load volatile i32, ptr %p
  %v2 = load volatile i32, ptr %p
  %v3 = load volatile i32, ptr %p
  %v4 = load volatile i32, ptr %p
  %v5 = load volatile i32, ptr %p
  %v6 = load volatile i32, ptr %p
  %v7 = load volatile i32, ptr %p
  %v8 = load volatile i32, ptr %p
  %v9 = load volatile i32, ptr %p
  %v10 = load volatile i32, ptr %p
  %v11 = load volatile i32, ptr %p
  %v12 = load volatile i32, ptr %p
  %v13 = load volatile i32, ptr %p
  %v14 = load volatile i32, ptr %p
  %v15 = load volatile i32, ptr %p
  %v16 = load volatile i32, ptr %p
  %v17 = load volatile i32, ptr %p
  %v18 = load volatile i32, ptr %p
  %v19 = load volatile i32, ptr %p
  %v20 = load volatile i32, ptr %p
  %v21 = load volatile i32, ptr %p
  %v22 = load volatile i32, ptr %p
  %v23 = load volatile i32, ptr %p
  %v24 = load volatile i32, ptr %p
  %v25 = load volatile i32, ptr %p
  call void @tail_g(ptr %p)
  call void @outlined_1(ptr %p)
  call void @outlined_2(ptr %p)
  call void @plain_1(ptr %p)
  call void @plain_2(ptr %p)
  store volatile i32 %v0, ptr %p
  store volatile i32 %v1, ptr %p
  store volatile i32 %v2, ptr %p
  store volatile i32 %v3, ptr %p
  store volatile i32 %v4, ptr %p
  store volatile i32 %v5, ptr %p
  store volatile i32 %v6, ptr %p
  store volatile i32 %v7, ptr %p
  store volatile i32 %v8, ptr %p
  store volatile i32 %v9, ptr %p
  store volatile i32 %v10, ptr %p
  store volatile i32 %v11, ptr %p
  store volatile i32 %v12, ptr %p
  store volatile i32 %v13, ptr %p
  store volatile i32 %v14, ptr %p
  store volatile i32 %v15, ptr %p
  store volatile i32 %v16, ptr %p
  store volatile i32 %v17, ptr %p
  store volatile i32 %v18, ptr %p
  store volatile i32 %v19, ptr %p
  store volatile i32 %v20, ptr %p
  store volatile i32 %v21, ptr %p
  store volatile i32 %v22, ptr %p
  store volatile i32 %v23, ptr %p
  store volatile i32 %v24, ptr %p
  store volatile i32 %v25, ptr %p
  ret void
}
