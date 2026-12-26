//===-- RISCV.h - Top-level interface for RISC-V ----------------*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// This file contains the entry points for global functions defined in the LLVM
// RISC-V back-end.
//
//===----------------------------------------------------------------------===//

#ifndef LLVM_LIB_TARGET_RISCV_RISCV_H
#define LLVM_LIB_TARGET_RISCV_RISCV_H

#include "MCTargetDesc/RISCVBaseInfo.h"
#include "llvm/Target/TargetMachine.h"
#include <optional>

namespace llvm {
class ModulePass;
class Function;
class FunctionPass;
class InstructionSelector;
class MCSubtargetInfo;
class PassRegistry;
class RISCVRegisterBankInfo;
class RISCVSubtarget;
class RISCVTargetMachine;

FunctionPass *createRISCVCodeGenPreparePass();
void initializeRISCVCodeGenPreparePass(PassRegistry &);

FunctionPass *createRISCVDeadRegisterDefinitionsPass();
void initializeRISCVDeadRegisterDefinitionsPass(PassRegistry &);

FunctionPass *createRISCVIndirectBranchTrackingPass();
void initializeRISCVIndirectBranchTrackingPass(PassRegistry &);

FunctionPass *createRISCVLandingPadSetupPass();
void initializeRISCVLandingPadSetupPass(PassRegistry &);

FunctionPass *createRISCVISelDag(RISCVTargetMachine &TM,
                                 CodeGenOptLevel OptLevel);

FunctionPass *createRISCVMakeCompressibleOptPass();
void initializeRISCVMakeCompressibleOptPass(PassRegistry &);

FunctionPass *createRISCVGatherScatterLoweringPass();
void initializeRISCVGatherScatterLoweringPass(PassRegistry &);

FunctionPass *createRISCVVectorPeepholePass();
void initializeRISCVVectorPeepholePass(PassRegistry &);

FunctionPass *createRISCVOptWInstrsPass();
void initializeRISCVOptWInstrsPass(PassRegistry &);

FunctionPass *createRISCVMergeBaseOffsetOptPass();
void initializeRISCVMergeBaseOffsetOptPass(PassRegistry &);

FunctionPass *createRISCVExpandPseudoPass();
void initializeRISCVExpandPseudoPass(PassRegistry &);

FunctionPass *createRISCVPreRAExpandPseudoPass();
void initializeRISCVPreRAExpandPseudoPass(PassRegistry &);

FunctionPass *createRISCVExpandAtomicPseudoPass();
void initializeRISCVExpandAtomicPseudoPass(PassRegistry &);

FunctionPass *createRISCVInsertVSETVLIPass();
void initializeRISCVInsertVSETVLIPass(PassRegistry &);
extern char &RISCVInsertVSETVLIID;

FunctionPass *createRISCVPostRAExpandPseudoPass();
void initializeRISCVPostRAExpandPseudoPass(PassRegistry &);
FunctionPass *createRISCVInsertReadWriteCSRPass();
void initializeRISCVInsertReadWriteCSRPass(PassRegistry &);

FunctionPass *createRISCVInsertWriteVXRMPass();
void initializeRISCVInsertWriteVXRMPass(PassRegistry &);

FunctionPass *createRISCVRedundantCopyEliminationPass();
void initializeRISCVRedundantCopyEliminationPass(PassRegistry &);

FunctionPass *createRISCVMoveMergePass();
void initializeRISCVMoveMergePass(PassRegistry &);

FunctionPass *createRISCVPushPopOptimizationPass();
void initializeRISCVPushPopOptPass(PassRegistry &);
FunctionPass *createRISCVLoadStoreOptPass();
void initializeRISCVLoadStoreOptPass(PassRegistry &);

FunctionPass *createRISCVZacasABIFixPass();
void initializeRISCVZacasABIFixPass(PassRegistry &);

ModulePass *createRISCVVortexKEntryPass();
void initializeRISCVVortexKEntryPass(PassRegistry &);

// Synthetic entry counts: each function's estimated runs per launch.
ModulePass *createRISCVVortexLaunchCountsPass();
void initializeRISCVVortexLaunchCountsPass(PassRegistry &);

// CheckOnly: replay the placed windows and fail on a mismatch, inserting
// nothing (run after the passes that may still add instructions).
FunctionPass *createRISCVVortexRegWindowPass(bool CheckOnly = false);

FunctionPass *createRISCVVortexBankReassignPass();
void initializeRISCVVortexBankReassignPass(PassRegistry &);
// Register window groups for arrays held in registers.
FunctionPass *createRISCVVortexRegGroupsPass();
void initializeRISCVVortexRegGroupsPass(PassRegistry &);
// Changes the assignment before the rewrite to need fewer window writes.
FunctionPass *createRISCVVortexWindowRecolorPass();
void initializeRISCVVortexWindowRecolorPass(PassRegistry &);
class MachineSchedContext;
class ScheduleDAGMILive;
ScheduleDAGMILive *createVortexWindowSchedLive(MachineSchedContext *C);
// The generic scheduler, keeping a region's original order where its schedule
// would overflow the registers more than that order (Vortex code tuned with a
// scheduling model).
ScheduleDAGMILive *createVortexSchedLive(MachineSchedContext *C);
void initializeRISCVVortexRegWindowPass(PassRegistry &);

// Chooses the compressible instructions that keep their 32-bit encoding, to
// keep the other 32-bit instructions 4-byte aligned in compressed code.
FunctionPass *createRISCVVortexRVCAlignPass();
void initializeRISCVVortexRVCAlignPass(PassRegistry &);

namespace RISCV {
// The -riscv-vortex-max-regs option: registers per thread the Vortex register
// windows expose (32 = none).
unsigned getVortexMaxRegs();
// Registers per thread code for STI may use: the option on an XVortex
// subtarget, 32 on any other.
unsigned getVortexMaxRegs(const MCSubtargetInfo &STI);
// 0 = sticky windows; 1, 2 = per-instruction prefixes (64-bit models).
unsigned getVortexRwinMode();
// Allocation and scheduling heuristics that serve sticky windows.
bool useVortexWindowHeuristics(const MCSubtargetInfo &STI);
// Whether F is a Vortex kernel entry (the "vortex-kernel" attribute or the
// `vortex.kernel` annotation of the `__kernel` macro): the device runs it once
// per thread of a launch.
bool isVortexKernelEntry(const Function &F);
// Whether the launch-count pass runs: -riscv-vortex-launch-calls is not 0
// and there are register windows.
bool useVortexLaunchCounts();
// How many times F runs: its profile entry count, or the runs per launch the
// launch-count pass estimated (RISCVVortexLaunchCounts.cpp); none without
// either.
std::optional<double> getVortexFunctionRuns(const Function &F);
bool useVortexWindowSched(const MCSubtargetInfo &STI);
bool useVortexWindowHints(const MCSubtargetInfo &STI);
// A subtarget with register windows: vector values take the register tuples
// (GPRG2/4/8) of every window; without windows integer vectors keep to
// window 0 (GPRG*Lo) and Zfinx f32 vectors are scalarized.
bool useVortexRegTuples(const MCSubtargetInfo &STI);
// The -riscv-vortex-align-insts option: the pipeline may need the alignment
// pass; and whether it applies to code for ST (compressed Vortex code, by
// default with register windows).
bool mayAlignVortexRVC();
bool useVortexRVCAlign(const RISCVSubtarget &ST);
// Whether a branch relaxation runs again on ST's code after the Vortex
// register windows or the RVC alignment change its size (addPreEmitPass2),
// once the registers the code clobbers have been collected.
bool relaxesBranchesLate(const RISCVSubtarget &ST);
} // namespace RISCV

FunctionPass *createRISCVVortexWideLoadSplitPass();
void initializeRISCVVortexWideLoadSplitPass(PassRegistry &);
extern char &RISCVVortexWideLoadSplitID;

InstructionSelector *
createRISCVInstructionSelector(const RISCVTargetMachine &,
                               const RISCVSubtarget &,
                               const RISCVRegisterBankInfo &);
void initializeRISCVDAGToDAGISelLegacyPass(PassRegistry &);

FunctionPass *createRISCVPostLegalizerCombiner();
void initializeRISCVPostLegalizerCombinerPass(PassRegistry &);

FunctionPass *createRISCVO0PreLegalizerCombiner();
void initializeRISCVO0PreLegalizerCombinerPass(PassRegistry &);

ModulePass *createVortexDivergenceAnalysis0Pass();
void initializeVortexDivergenceAnalysis0Pass(PassRegistry&);

ModulePass *createVortexDivergenceAnalysis1Pass();
void initializeVortexDivergenceAnalysis1Pass(PassRegistry&);

FunctionPass *createVortexBranchDivergence0Pass();
void initializeVortexBranchDivergence0Pass(PassRegistry&);

FunctionPass *createVortexBranchDivergence1Pass(int divergenceMode = 0);
void initializeVortexBranchDivergence1Pass(PassRegistry&);

FunctionPass *createVortexBranchDivergence2Pass(int PassMode);
void initializeVortexBranchDivergence2Pass(PassRegistry&);

ModulePass *createVortexIntrinsicFuncLoweringPass();
void initializeVortexIntrinsicFuncLoweringPass(PassRegistry&);

FunctionPass *createVortexReconstructionPass();
void initializeVortexReconstructionPass(PassRegistry&);

FunctionPass *createRISCVPreLegalizerCombiner();
void initializeRISCVPreLegalizerCombinerPass(PassRegistry &);

FunctionPass *createRISCVVLOptimizerPass();
void initializeRISCVVLOptimizerPass(PassRegistry &);
} // namespace llvm

#endif
