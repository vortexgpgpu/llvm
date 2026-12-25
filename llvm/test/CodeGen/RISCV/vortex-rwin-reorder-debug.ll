; RUN: llc -mtriple=riscv32 -mattr=+m,+xvortex -O3 -riscv-vortex-max-regs=64 \
; RUN:   -riscv-vortex-rwin-reorder-latency -filetype=obj < %s -o %t.o
; RUN: llvm-objdump -d --no-show-raw-insn %t.o > %t.nodbg
; RUN: opt -passes=debugify < %s | llc -mtriple=riscv32 -mattr=+m,+xvortex \
; RUN:   -O3 -riscv-vortex-max-regs=64 -riscv-vortex-rwin-reorder-latency \
; RUN:   -filetype=obj -o %t.o
; RUN: llvm-objdump -d --no-show-raw-insn %t.o > %t.dbg
; RUN: diff %t.nodbg %t.dbg
; RUN: llc -mtriple=riscv32 -mattr=+m,+xvortex -O3 -riscv-vortex-max-regs=64 \
; RUN:   -riscv-vortex-rwin-reorder -filetype=obj < %s -o %t.o
; RUN: llvm-objdump -d --no-show-raw-insn %t.o > %t.nodbg
; RUN: opt -passes=debugify < %s | llc -mtriple=riscv32 -mattr=+m,+xvortex \
; RUN:   -O3 -riscv-vortex-max-regs=64 -riscv-vortex-rwin-reorder \
; RUN:   -filetype=obj -o %t.o
; RUN: llvm-objdump -d --no-show-raw-insn %t.o > %t.dbg
; RUN: diff %t.nodbg %t.dbg

; The window reorder (-riscv-vortex-rwin-reorder, and with the latency rule
; -riscv-vortex-rwin-reorder-latency) orders each region of a block itself.
; A debug value is not an instruction: it must not split a region, or -g
; would change the code. Here debugify puts a debug value after every
; instruction of 40 independent load, multiply, add and store chains; the
; code must be the same as without them.

define void @chains(ptr noalias %out, ptr noalias readonly %in) {
entry:
  %p0 = getelementptr inbounds i32, ptr %in, i32 0
  %v0 = load i32, ptr %p0, align 4
  %p1 = getelementptr inbounds i32, ptr %in, i32 1
  %v1 = load i32, ptr %p1, align 4
  %p2 = getelementptr inbounds i32, ptr %in, i32 2
  %v2 = load i32, ptr %p2, align 4
  %p3 = getelementptr inbounds i32, ptr %in, i32 3
  %v3 = load i32, ptr %p3, align 4
  %p4 = getelementptr inbounds i32, ptr %in, i32 4
  %v4 = load i32, ptr %p4, align 4
  %p5 = getelementptr inbounds i32, ptr %in, i32 5
  %v5 = load i32, ptr %p5, align 4
  %p6 = getelementptr inbounds i32, ptr %in, i32 6
  %v6 = load i32, ptr %p6, align 4
  %p7 = getelementptr inbounds i32, ptr %in, i32 7
  %v7 = load i32, ptr %p7, align 4
  %p8 = getelementptr inbounds i32, ptr %in, i32 8
  %v8 = load i32, ptr %p8, align 4
  %p9 = getelementptr inbounds i32, ptr %in, i32 9
  %v9 = load i32, ptr %p9, align 4
  %p10 = getelementptr inbounds i32, ptr %in, i32 10
  %v10 = load i32, ptr %p10, align 4
  %p11 = getelementptr inbounds i32, ptr %in, i32 11
  %v11 = load i32, ptr %p11, align 4
  %p12 = getelementptr inbounds i32, ptr %in, i32 12
  %v12 = load i32, ptr %p12, align 4
  %p13 = getelementptr inbounds i32, ptr %in, i32 13
  %v13 = load i32, ptr %p13, align 4
  %p14 = getelementptr inbounds i32, ptr %in, i32 14
  %v14 = load i32, ptr %p14, align 4
  %p15 = getelementptr inbounds i32, ptr %in, i32 15
  %v15 = load i32, ptr %p15, align 4
  %p16 = getelementptr inbounds i32, ptr %in, i32 16
  %v16 = load i32, ptr %p16, align 4
  %p17 = getelementptr inbounds i32, ptr %in, i32 17
  %v17 = load i32, ptr %p17, align 4
  %p18 = getelementptr inbounds i32, ptr %in, i32 18
  %v18 = load i32, ptr %p18, align 4
  %p19 = getelementptr inbounds i32, ptr %in, i32 19
  %v19 = load i32, ptr %p19, align 4
  %p20 = getelementptr inbounds i32, ptr %in, i32 20
  %v20 = load i32, ptr %p20, align 4
  %p21 = getelementptr inbounds i32, ptr %in, i32 21
  %v21 = load i32, ptr %p21, align 4
  %p22 = getelementptr inbounds i32, ptr %in, i32 22
  %v22 = load i32, ptr %p22, align 4
  %p23 = getelementptr inbounds i32, ptr %in, i32 23
  %v23 = load i32, ptr %p23, align 4
  %p24 = getelementptr inbounds i32, ptr %in, i32 24
  %v24 = load i32, ptr %p24, align 4
  %p25 = getelementptr inbounds i32, ptr %in, i32 25
  %v25 = load i32, ptr %p25, align 4
  %p26 = getelementptr inbounds i32, ptr %in, i32 26
  %v26 = load i32, ptr %p26, align 4
  %p27 = getelementptr inbounds i32, ptr %in, i32 27
  %v27 = load i32, ptr %p27, align 4
  %p28 = getelementptr inbounds i32, ptr %in, i32 28
  %v28 = load i32, ptr %p28, align 4
  %p29 = getelementptr inbounds i32, ptr %in, i32 29
  %v29 = load i32, ptr %p29, align 4
  %p30 = getelementptr inbounds i32, ptr %in, i32 30
  %v30 = load i32, ptr %p30, align 4
  %p31 = getelementptr inbounds i32, ptr %in, i32 31
  %v31 = load i32, ptr %p31, align 4
  %p32 = getelementptr inbounds i32, ptr %in, i32 32
  %v32 = load i32, ptr %p32, align 4
  %p33 = getelementptr inbounds i32, ptr %in, i32 33
  %v33 = load i32, ptr %p33, align 4
  %p34 = getelementptr inbounds i32, ptr %in, i32 34
  %v34 = load i32, ptr %p34, align 4
  %p35 = getelementptr inbounds i32, ptr %in, i32 35
  %v35 = load i32, ptr %p35, align 4
  %p36 = getelementptr inbounds i32, ptr %in, i32 36
  %v36 = load i32, ptr %p36, align 4
  %p37 = getelementptr inbounds i32, ptr %in, i32 37
  %v37 = load i32, ptr %p37, align 4
  %p38 = getelementptr inbounds i32, ptr %in, i32 38
  %v38 = load i32, ptr %p38, align 4
  %p39 = getelementptr inbounds i32, ptr %in, i32 39
  %v39 = load i32, ptr %p39, align 4
  %m0 = mul i32 %v0, %v3
  %m1 = mul i32 %v1, %v10
  %m2 = mul i32 %v2, %v17
  %m3 = mul i32 %v3, %v24
  %m4 = mul i32 %v4, %v31
  %m5 = mul i32 %v5, %v38
  %m6 = mul i32 %v6, %v5
  %m7 = mul i32 %v7, %v12
  %m8 = mul i32 %v8, %v19
  %m9 = mul i32 %v9, %v26
  %m10 = mul i32 %v10, %v33
  %m11 = mul i32 %v11, %v0
  %m12 = mul i32 %v12, %v7
  %m13 = mul i32 %v13, %v14
  %m14 = mul i32 %v14, %v21
  %m15 = mul i32 %v15, %v28
  %m16 = mul i32 %v16, %v35
  %m17 = mul i32 %v17, %v2
  %m18 = mul i32 %v18, %v9
  %m19 = mul i32 %v19, %v16
  %m20 = mul i32 %v20, %v23
  %m21 = mul i32 %v21, %v30
  %m22 = mul i32 %v22, %v37
  %m23 = mul i32 %v23, %v4
  %m24 = mul i32 %v24, %v11
  %m25 = mul i32 %v25, %v18
  %m26 = mul i32 %v26, %v25
  %m27 = mul i32 %v27, %v32
  %m28 = mul i32 %v28, %v39
  %m29 = mul i32 %v29, %v6
  %m30 = mul i32 %v30, %v13
  %m31 = mul i32 %v31, %v20
  %m32 = mul i32 %v32, %v27
  %m33 = mul i32 %v33, %v34
  %m34 = mul i32 %v34, %v1
  %m35 = mul i32 %v35, %v8
  %m36 = mul i32 %v36, %v15
  %m37 = mul i32 %v37, %v22
  %m38 = mul i32 %v38, %v29
  %m39 = mul i32 %v39, %v36
  %a0 = add i32 %m0, %v5
  %a1 = add i32 %m1, %v16
  %a2 = add i32 %m2, %v27
  %a3 = add i32 %m3, %v38
  %a4 = add i32 %m4, %v9
  %a5 = add i32 %m5, %v20
  %a6 = add i32 %m6, %v31
  %a7 = add i32 %m7, %v2
  %a8 = add i32 %m8, %v13
  %a9 = add i32 %m9, %v24
  %a10 = add i32 %m10, %v35
  %a11 = add i32 %m11, %v6
  %a12 = add i32 %m12, %v17
  %a13 = add i32 %m13, %v28
  %a14 = add i32 %m14, %v39
  %a15 = add i32 %m15, %v10
  %a16 = add i32 %m16, %v21
  %a17 = add i32 %m17, %v32
  %a18 = add i32 %m18, %v3
  %a19 = add i32 %m19, %v14
  %a20 = add i32 %m20, %v25
  %a21 = add i32 %m21, %v36
  %a22 = add i32 %m22, %v7
  %a23 = add i32 %m23, %v18
  %a24 = add i32 %m24, %v29
  %a25 = add i32 %m25, %v0
  %a26 = add i32 %m26, %v11
  %a27 = add i32 %m27, %v22
  %a28 = add i32 %m28, %v33
  %a29 = add i32 %m29, %v4
  %a30 = add i32 %m30, %v15
  %a31 = add i32 %m31, %v26
  %a32 = add i32 %m32, %v37
  %a33 = add i32 %m33, %v8
  %a34 = add i32 %m34, %v19
  %a35 = add i32 %m35, %v30
  %a36 = add i32 %m36, %v1
  %a37 = add i32 %m37, %v12
  %a38 = add i32 %m38, %v23
  %a39 = add i32 %m39, %v34
  %q0 = getelementptr inbounds i32, ptr %out, i32 0
  store i32 %a0, ptr %q0, align 4
  %q1 = getelementptr inbounds i32, ptr %out, i32 1
  store i32 %a1, ptr %q1, align 4
  %q2 = getelementptr inbounds i32, ptr %out, i32 2
  store i32 %a2, ptr %q2, align 4
  %q3 = getelementptr inbounds i32, ptr %out, i32 3
  store i32 %a3, ptr %q3, align 4
  %q4 = getelementptr inbounds i32, ptr %out, i32 4
  store i32 %a4, ptr %q4, align 4
  %q5 = getelementptr inbounds i32, ptr %out, i32 5
  store i32 %a5, ptr %q5, align 4
  %q6 = getelementptr inbounds i32, ptr %out, i32 6
  store i32 %a6, ptr %q6, align 4
  %q7 = getelementptr inbounds i32, ptr %out, i32 7
  store i32 %a7, ptr %q7, align 4
  %q8 = getelementptr inbounds i32, ptr %out, i32 8
  store i32 %a8, ptr %q8, align 4
  %q9 = getelementptr inbounds i32, ptr %out, i32 9
  store i32 %a9, ptr %q9, align 4
  %q10 = getelementptr inbounds i32, ptr %out, i32 10
  store i32 %a10, ptr %q10, align 4
  %q11 = getelementptr inbounds i32, ptr %out, i32 11
  store i32 %a11, ptr %q11, align 4
  %q12 = getelementptr inbounds i32, ptr %out, i32 12
  store i32 %a12, ptr %q12, align 4
  %q13 = getelementptr inbounds i32, ptr %out, i32 13
  store i32 %a13, ptr %q13, align 4
  %q14 = getelementptr inbounds i32, ptr %out, i32 14
  store i32 %a14, ptr %q14, align 4
  %q15 = getelementptr inbounds i32, ptr %out, i32 15
  store i32 %a15, ptr %q15, align 4
  %q16 = getelementptr inbounds i32, ptr %out, i32 16
  store i32 %a16, ptr %q16, align 4
  %q17 = getelementptr inbounds i32, ptr %out, i32 17
  store i32 %a17, ptr %q17, align 4
  %q18 = getelementptr inbounds i32, ptr %out, i32 18
  store i32 %a18, ptr %q18, align 4
  %q19 = getelementptr inbounds i32, ptr %out, i32 19
  store i32 %a19, ptr %q19, align 4
  %q20 = getelementptr inbounds i32, ptr %out, i32 20
  store i32 %a20, ptr %q20, align 4
  %q21 = getelementptr inbounds i32, ptr %out, i32 21
  store i32 %a21, ptr %q21, align 4
  %q22 = getelementptr inbounds i32, ptr %out, i32 22
  store i32 %a22, ptr %q22, align 4
  %q23 = getelementptr inbounds i32, ptr %out, i32 23
  store i32 %a23, ptr %q23, align 4
  %q24 = getelementptr inbounds i32, ptr %out, i32 24
  store i32 %a24, ptr %q24, align 4
  %q25 = getelementptr inbounds i32, ptr %out, i32 25
  store i32 %a25, ptr %q25, align 4
  %q26 = getelementptr inbounds i32, ptr %out, i32 26
  store i32 %a26, ptr %q26, align 4
  %q27 = getelementptr inbounds i32, ptr %out, i32 27
  store i32 %a27, ptr %q27, align 4
  %q28 = getelementptr inbounds i32, ptr %out, i32 28
  store i32 %a28, ptr %q28, align 4
  %q29 = getelementptr inbounds i32, ptr %out, i32 29
  store i32 %a29, ptr %q29, align 4
  %q30 = getelementptr inbounds i32, ptr %out, i32 30
  store i32 %a30, ptr %q30, align 4
  %q31 = getelementptr inbounds i32, ptr %out, i32 31
  store i32 %a31, ptr %q31, align 4
  %q32 = getelementptr inbounds i32, ptr %out, i32 32
  store i32 %a32, ptr %q32, align 4
  %q33 = getelementptr inbounds i32, ptr %out, i32 33
  store i32 %a33, ptr %q33, align 4
  %q34 = getelementptr inbounds i32, ptr %out, i32 34
  store i32 %a34, ptr %q34, align 4
  %q35 = getelementptr inbounds i32, ptr %out, i32 35
  store i32 %a35, ptr %q35, align 4
  %q36 = getelementptr inbounds i32, ptr %out, i32 36
  store i32 %a36, ptr %q36, align 4
  %q37 = getelementptr inbounds i32, ptr %out, i32 37
  store i32 %a37, ptr %q37, align 4
  %q38 = getelementptr inbounds i32, ptr %out, i32 38
  store i32 %a38, ptr %q38, align 4
  %q39 = getelementptr inbounds i32, ptr %out, i32 39
  store i32 %a39, ptr %q39, align 4
  ret void
}
