; x32-x255 cost as much per use as the other registers outside GPRC (x16-x31):
; they need a window write, which does not fuse with C, and the compiler emits
; no compressed instruction under a window. With the compressed cost
; table and a cost of 0 there, the greedy allocator's search for a cheaper
; register than x16 took the last free register of the order, the top of the
; register file, so a kernel named every window up to the cap.
; RUN: llc -mtriple=riscv32 -mattr=+c,+xvortex -riscv-vortex-max-regs=256 \
; RUN:   -verify-machineinstrs < %s | FileCheck %s
; RUN: llc -mtriple=riscv64 -mattr=+c,+xvortex -riscv-vortex-max-regs=256 \
; RUN:   -verify-machineinstrs < %s | FileCheck %s
; RUN: llc -mtriple=riscv32 -mattr=+c,+xvortex -riscv-vortex-max-regs=64 \
; RUN:   -verify-machineinstrs < %s | FileCheck %s
; RUN: llc -mtriple=riscv32 -mattr=+xvortex -riscv-vortex-max-regs=256 \
; RUN:   -verify-machineinstrs < %s | FileCheck %s

; 24 pointers live at once, each read by a load of its own: no register-bank
; hint, so the allocation order and the costs alone place them. x5-x7 and
; x16-x31 fill before the window: the first window register is x32.
; CHECK-LABEL: live:
; CHECK-NOT:   x{{(4[1-9]|[5-9][0-9]|1[0-9][0-9]|2[0-5][0-9])}}
; CHECK:       vx_rwin 1, 0, 0, 0
; CHECK-NEXT:  {{lw|ld}} x32,
; CHECK-NOT:   x{{(4[1-9]|[5-9][0-9]|1[0-9][0-9]|2[0-5][0-9])}}
; CHECK:       ret
define void @live(ptr %p) {
entry:
  %a0 = getelementptr inbounds ptr, ptr %p, i32 0
  %v0 = load volatile ptr, ptr %a0
  %a1 = getelementptr inbounds ptr, ptr %p, i32 1
  %v1 = load volatile ptr, ptr %a1
  %a2 = getelementptr inbounds ptr, ptr %p, i32 2
  %v2 = load volatile ptr, ptr %a2
  %a3 = getelementptr inbounds ptr, ptr %p, i32 3
  %v3 = load volatile ptr, ptr %a3
  %a4 = getelementptr inbounds ptr, ptr %p, i32 4
  %v4 = load volatile ptr, ptr %a4
  %a5 = getelementptr inbounds ptr, ptr %p, i32 5
  %v5 = load volatile ptr, ptr %a5
  %a6 = getelementptr inbounds ptr, ptr %p, i32 6
  %v6 = load volatile ptr, ptr %a6
  %a7 = getelementptr inbounds ptr, ptr %p, i32 7
  %v7 = load volatile ptr, ptr %a7
  %a8 = getelementptr inbounds ptr, ptr %p, i32 8
  %v8 = load volatile ptr, ptr %a8
  %a9 = getelementptr inbounds ptr, ptr %p, i32 9
  %v9 = load volatile ptr, ptr %a9
  %a10 = getelementptr inbounds ptr, ptr %p, i32 10
  %v10 = load volatile ptr, ptr %a10
  %a11 = getelementptr inbounds ptr, ptr %p, i32 11
  %v11 = load volatile ptr, ptr %a11
  %a12 = getelementptr inbounds ptr, ptr %p, i32 12
  %v12 = load volatile ptr, ptr %a12
  %a13 = getelementptr inbounds ptr, ptr %p, i32 13
  %v13 = load volatile ptr, ptr %a13
  %a14 = getelementptr inbounds ptr, ptr %p, i32 14
  %v14 = load volatile ptr, ptr %a14
  %a15 = getelementptr inbounds ptr, ptr %p, i32 15
  %v15 = load volatile ptr, ptr %a15
  %a16 = getelementptr inbounds ptr, ptr %p, i32 16
  %v16 = load volatile ptr, ptr %a16
  %a17 = getelementptr inbounds ptr, ptr %p, i32 17
  %v17 = load volatile ptr, ptr %a17
  %a18 = getelementptr inbounds ptr, ptr %p, i32 18
  %v18 = load volatile ptr, ptr %a18
  %a19 = getelementptr inbounds ptr, ptr %p, i32 19
  %v19 = load volatile ptr, ptr %a19
  %a20 = getelementptr inbounds ptr, ptr %p, i32 20
  %v20 = load volatile ptr, ptr %a20
  %a21 = getelementptr inbounds ptr, ptr %p, i32 21
  %v21 = load volatile ptr, ptr %a21
  %a22 = getelementptr inbounds ptr, ptr %p, i32 22
  %v22 = load volatile ptr, ptr %a22
  %a23 = getelementptr inbounds ptr, ptr %p, i32 23
  %v23 = load volatile ptr, ptr %a23
  %u23 = load volatile i32, ptr %v23
  %u22 = load volatile i32, ptr %v22
  %u21 = load volatile i32, ptr %v21
  %u20 = load volatile i32, ptr %v20
  %u19 = load volatile i32, ptr %v19
  %u18 = load volatile i32, ptr %v18
  %u17 = load volatile i32, ptr %v17
  %u16 = load volatile i32, ptr %v16
  %u15 = load volatile i32, ptr %v15
  %u14 = load volatile i32, ptr %v14
  %u13 = load volatile i32, ptr %v13
  %u12 = load volatile i32, ptr %v12
  %u11 = load volatile i32, ptr %v11
  %u10 = load volatile i32, ptr %v10
  %u9 = load volatile i32, ptr %v9
  %u8 = load volatile i32, ptr %v8
  %u7 = load volatile i32, ptr %v7
  %u6 = load volatile i32, ptr %v6
  %u5 = load volatile i32, ptr %v5
  %u4 = load volatile i32, ptr %v4
  %u3 = load volatile i32, ptr %v3
  %u2 = load volatile i32, ptr %v2
  %u1 = load volatile i32, ptr %v1
  %u0 = load volatile i32, ptr %v0
  ret void
}
