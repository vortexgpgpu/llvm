; RUN: llc -mtriple=riscv32 -mattr=+xvortex -riscv-vortex-max-regs=64 -O2 \
; RUN:   -filetype=obj < %s | llvm-dwarfdump --debug-info - | FileCheck %s

; x32..x255 take DWARF numbers 3072+n, from the psABI's custom range, so a
; variable kept in a window register keeps its location.
; CHECK: DW_TAG_variable
; CHECK: DW_AT_location
; CHECK-NEXT: DW_OP_regx X40)
; CHECK: DW_AT_name ("v")

define void @f() !dbg !5 {
  %v = call i32 asm sideeffect "", "={x40}"(), !dbg !9
    #dbg_value(i32 %v, !8, !DIExpression(), !9)
  call void asm sideeffect "", "{x40}"(i32 %v), !dbg !9
  ret void, !dbg !9
}

!llvm.dbg.cu = !{!0}
!llvm.module.flags = !{!3, !4}
!0 = distinct !DICompileUnit(language: DW_LANG_C99, file: !1, producer: "t", isOptimized: false, runtimeVersion: 0, emissionKind: FullDebug)
!1 = !DIFile(filename: "t.c", directory: "/")
!3 = !{i32 2, !"Dwarf Version", i32 5}
!4 = !{i32 2, !"Debug Info Version", i32 3}
!5 = distinct !DISubprogram(name: "f", scope: !1, file: !1, line: 1, type: !6, unit: !0, retainedNodes: !2, spFlags: DISPFlagDefinition)
!2 = !{}
!6 = !DISubroutineType(types: !7)
!7 = !{null}
!8 = !DILocalVariable(name: "v", scope: !5, file: !1, line: 2, type: !10)
!9 = !DILocation(line: 2, scope: !5)
!10 = !DIBasicType(name: "int", size: 32, encoding: DW_ATE_signed)
