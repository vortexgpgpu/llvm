//===- RISCVVortexLaunchCounts.cpp - Vortex calls per launch --------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// Estimates how often each function of a Vortex device module runs in a
// launch and records the estimate as the function's synthetic entry count
// (!prof "synthetic_function_entry_count"). A machine pass can then turn a
// block frequency, which MBFI gives relative to the function's own entry, into
// runs per launch, and so compare blocks of different functions: the body of a
// kernel or of a vx_spawn_threads callback is hot even where it is straight
// code that runs once per call.
//
// Synthetic counts are not profile data: Function::getEntryCount(),
// hasProfileData() and the profile-summary queries ignore them unless asked
// for synthetic counts, so no other pass changes its decisions. They are
// stored in 1/CountScale runs; RISCV::getVortexFunctionRuns reads them back.
// A module with profile data keeps it and gets no estimate: a profile counts
// runs of the profiled program, a different unit.
//
// The estimate:
//  - a launch root runs -riscv-vortex-launch-calls times. Roots are the kernel
//    entries (RISCV::isVortexKernelEntry) and the functions whose address
//    escapes, which code this pass cannot follow calls back: the body handed
//    to vx_spawn_threads (the runtime calls it once per thread), a kernel
//    dispatched through a table of function pointers, a callback stored in an
//    argument struct. The module's own lists (llvm.global_ctors, llvm.used and
//    the other llvm.* arrays) are not uses of that kind: the startup code runs
//    a constructor once;
//  - every other function runs as often as its direct call sites, each counted
//    as its caller's runs times the call block's frequency relative to the
//    caller's entry (IR BFI). Callers are visited before callees, in reverse
//    post-order of the call graph's SCCs. Inside a recursive SCC each cycle of
//    calls is cut once, at the call back to a member already counted: a
//    function only its mutually recursive partner calls still gets the
//    partner's runs, and the recursion depth is not estimated;
//  - a function no root reaches keeps no count: users fall back to their own
//    assumption ("runs once per call").
//
//===----------------------------------------------------------------------===//

#include "RISCV.h"
#include "llvm/ADT/DenseMap.h"
#include "llvm/ADT/SCCIterator.h"
#include "llvm/ADT/STLExtras.h"
#include "llvm/ADT/SmallPtrSet.h"
#include "llvm/ADT/Statistic.h"
#include "llvm/Analysis/BlockFrequencyInfo.h"
#include "llvm/Analysis/CallGraph.h"
#include "llvm/IR/InstIterator.h"
#include "llvm/IR/Instructions.h"
#include "llvm/IR/Module.h"
#include "llvm/InitializePasses.h"
#include "llvm/Pass.h"
#include "llvm/Support/CommandLine.h"
#include <algorithm>
#include <cmath>

using namespace llvm;

#define DEBUG_TYPE "riscv-vortex-launch-counts"
#define PASS_NAME "RISC-V Vortex calls per launch"

STATISTIC(NumRoots, "Launch roots: kernel entries and escaping functions");
STATISTIC(NumCounted, "Functions given a synthetic entry count");

// Synthetic counts are runs per launch times CountScale: a function that runs
// less than once per launch (a callee on a rarely taken branch) keeps its
// loops' weight instead of rounding to 0 runs, which would make every block of
// it cold.
constexpr double CountScale = 1024;
// The largest stored count (2^62): a deep nest of loops and calls can exceed
// the range of the integer count, and converting such a double is undefined.
constexpr double MaxCount = 0x1p62;

// The runs of a launch root, in the unit of "a function that runs once per
// call": a launch root (a kernel entry, a vx_spawn_threads body) runs once per
// thread, many times per launch. 32 is the factor the window pass's hot-block
// test was tuned with (KernelEntryCalls in RISCVVortexRegWindow.cpp on the
// placement track); it is a tuning value, not a thread count the cost models
// see.
static cl::opt<unsigned> LaunchCalls(
    "riscv-vortex-launch-calls", cl::Hidden, cl::init(32),
    cl::desc("Give each function of a Vortex module a synthetic entry count: "
             "its runs per launch, where a kernel entry or a function whose "
             "address escapes (a vx_spawn_threads body, a kernel in a table of "
             "function pointers) runs this many times and callees run as "
             "often as their call sites (0: off)"));

namespace {

class RISCVVortexLaunchCounts : public ModulePass {
public:
  static char ID;

  RISCVVortexLaunchCounts() : ModulePass(ID) {}

  bool runOnModule(Module &M) override;
  void getAnalysisUsage(AnalysisUsage &AU) const override;
  StringRef getPassName() const override { return PASS_NAME; }

private:
  /// Adds the runs of F's direct calls, weighted by their blocks' frequencies,
  /// to the callees that are not in Counted.
  void propagateCalls(Function &F, double Runs,
                      const SmallPtrSetImpl<const Function *> &Counted,
                      DenseMap<const Function *, double> &Counts);
  /// Counts the members of one call-graph SCC that a root reaches and
  /// propagates their calls; true if it set a count.
  bool countSCC(ArrayRef<Function *> SCC,
                DenseMap<const Function *, double> &Counts);
};

} // end anonymous namespace

/// Whether U, a constant that refers to a function, only feeds the module's
/// own lists: global variables named llvm.* (llvm.global_ctors, llvm.used,
/// llvm.global.annotations, ...), which no device code calls through.
static bool feedsOnlyModuleLists(const User *U) {
  if (const auto *GV = dyn_cast<GlobalVariable>(U))
    return GV->getName().starts_with("llvm.");
  // A constant aggregate or expression (such as a constructor's entry): it
  // escapes only through its own users.
  return isa<Constant>(U) && !isa<GlobalValue>(U) &&
         all_of(U->users(), feedsOnlyModuleLists);
}

/// Whether F's address escapes: some use of F other than as the callee of a
/// direct call, outside the module's own lists. Code this pass cannot follow
/// then calls F: the runtime calls a vx_spawn_threads body once per thread,
/// and a kernel dispatched through a table runs once per thread of its launch.
static bool addressEscapes(const Function &F) {
  for (const Use &U : F.uses()) {
    const User *Usr = U.getUser();
    if (const auto *CB = dyn_cast<CallBase>(Usr); CB && CB->isCallee(&U))
      continue;
    if (!feedsOnlyModuleLists(Usr))
      return true;
  }
  return false;
}

/// Whether F is the root of a launch: a kernel entry, or a function whose
/// address escapes.
static bool isLaunchRoot(const Function &F) {
  return RISCV::isVortexKernelEntry(F) || addressEscapes(F);
}

void RISCVVortexLaunchCounts::getAnalysisUsage(AnalysisUsage &AU) const {
  AU.addRequired<CallGraphWrapperPass>();
  AU.addRequired<BlockFrequencyInfoWrapperPass>();
  AU.setPreservesAll();
}

void RISCVVortexLaunchCounts::propagateCalls(
    Function &F, double Runs, const SmallPtrSetImpl<const Function *> &Counted,
    DenseMap<const Function *, double> &Counts) {
  BlockFrequencyInfo &BFI =
      getAnalysis<BlockFrequencyInfoWrapperPass>(F).getBFI();
  const double EntryFreq = double(BFI.getEntryFreq().getFrequency());
  for (Instruction &I : instructions(F)) {
    const auto *CB = dyn_cast<CallBase>(&I);
    const Function *Callee = CB ? CB->getCalledFunction() : nullptr;
    if (!Callee || Callee->isDeclaration() || Counted.contains(Callee))
      continue;
    const double Freq =
        double(BFI.getBlockFreq(I.getParent()).getFrequency()) / EntryFreq;
    Counts[Callee] += Runs * Freq;
  }
}

// A member's count is final once the callers outside the SCC (counted before
// it) and the members counted before it have added their calls. Members are
// counted in the SCC's order, each as soon as a call reaches it; a call to a
// member already counted closes a cycle and is not followed. A one-function
// SCC is counted as soon as its callers are.
bool RISCVVortexLaunchCounts::countSCC(
    ArrayRef<Function *> SCC, DenseMap<const Function *, double> &Counts) {
  SmallPtrSet<const Function *, 4> Counted;
  bool Changed = false;
  for (;;) {
    auto Next = find_if(SCC, [&](const Function *F) {
      return !Counted.contains(F) && Counts.contains(F);
    });
    if (Next == SCC.end())
      return Changed; // the rest is not reached
    Function &F = **Next;
    Counted.insert(&F);
    const double Runs = Counts.lookup(&F);
    propagateCalls(F, Runs, Counted, Counts);
    const double Count = std::min(Runs * CountScale, MaxCount);
    F.setEntryCount(uint64_t(std::llround(Count)), Function::PCT_Synthetic);
    ++NumCounted;
    Changed = true;
  }
}

bool RISCVVortexLaunchCounts::runOnModule(Module &M) {
  if (!LaunchCalls || skipModule(M))
    return false;
  // A profile is better than the estimate, and its counts are in another unit.
  if (any_of(M, [](const Function &F) { return F.hasProfileData(); }))
    return false;

  // Seed the roots, then visit the SCCs callers first (scc_iterator yields
  // them callees first).
  DenseMap<const Function *, double> Counts;
  for (const Function &F : M)
    if (!F.isDeclaration() && isLaunchRoot(F)) {
      Counts[&F] = LaunchCalls;
      ++NumRoots;
    }
  if (Counts.empty())
    return false;

  CallGraph &CG = getAnalysis<CallGraphWrapperPass>().getCallGraph();
  std::vector<SmallVector<Function *, 1>> SCCs;
  for (auto I = scc_begin(&CG); !I.isAtEnd(); ++I) {
    SmallVector<Function *, 1> &Fns = SCCs.emplace_back();
    for (CallGraphNode *N : *I)
      if (Function *F = N->getFunction(); F && !F->isDeclaration())
        Fns.push_back(F);
  }

  bool Changed = false;
  for (const auto &Fns : reverse(SCCs))
    Changed |= countSCC(Fns, Counts);
  return Changed;
}

INITIALIZE_PASS_BEGIN(RISCVVortexLaunchCounts, DEBUG_TYPE, PASS_NAME, false,
                      false)
INITIALIZE_PASS_DEPENDENCY(CallGraphWrapperPass)
INITIALIZE_PASS_DEPENDENCY(BlockFrequencyInfoWrapperPass)
INITIALIZE_PASS_END(RISCVVortexLaunchCounts, DEBUG_TYPE, PASS_NAME, false,
                    false)

char RISCVVortexLaunchCounts::ID = 0;

ModulePass *llvm::createRISCVVortexLaunchCountsPass() {
  return new RISCVVortexLaunchCounts();
}

// The counts serve only the window placement
// (-riscv-vortex-rwin-parity-hot-freq), so the pass runs only with register
// windows.
bool RISCV::useVortexLaunchCounts() {
  return LaunchCalls != 0 && getVortexMaxRegs() > 32;
}

std::optional<double> RISCV::getVortexFunctionRuns(const Function &F) {
  std::optional<Function::ProfileCount> Count =
      F.getEntryCount(/*AllowSynthetic=*/true);
  if (!Count)
    return std::nullopt;
  const double N = double(Count->getCount());
  return Count->isSynthetic() ? N / CountScale : N;
}
