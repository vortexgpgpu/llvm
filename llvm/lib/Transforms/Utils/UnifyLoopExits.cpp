//===- UnifyLoopExits.cpp - Redirect exiting edges to one block -*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// For each natural loop with multiple exit blocks, this pass creates a new
// block N such that all exiting blocks now branch to N, and then control flow
// is redistributed to all the original exit blocks.
//
// Limitation: This assumes that all terminators in the CFG are direct branches
//             (the "br" instruction). The presence of any other control flow
//             such as indirectbr, switch or callbr will cause an assert.
//
//===----------------------------------------------------------------------===//

#include "llvm/Transforms/Utils/UnifyLoopExits.h"
#include "llvm/ADT/MapVector.h"
#include "llvm/Analysis/LoopInfo.h"
#include "llvm/IR/Constants.h"
#include "llvm/IR/Dominators.h"
#include "llvm/InitializePasses.h"
#include "llvm/Support/CommandLine.h"
#include "llvm/Transforms/Utils.h"
#include "llvm/Transforms/Utils/BasicBlockUtils.h"
#include "llvm/Transforms/Utils/ControlFlowUtils.h"

#define DEBUG_TYPE "unify-loop-exits"

using namespace llvm;

static cl::opt<unsigned> MaxBooleansInControlFlowHub(
    "max-booleans-in-control-flow-hub", cl::init(32), cl::Hidden,
    cl::desc("Set the maximum number of outgoing blocks for using a boolean "
             "value to record the exiting block in the ControlFlowHub."));

namespace {
struct UnifyLoopExitsLegacyPass : public FunctionPass {
  static char ID;
  UnifyLoopExitsLegacyPass() : FunctionPass(ID) {
    initializeUnifyLoopExitsLegacyPassPass(*PassRegistry::getPassRegistry());
  }

  void getAnalysisUsage(AnalysisUsage &AU) const override {
    AU.addRequired<LoopInfoWrapperPass>();
    AU.addRequired<DominatorTreeWrapperPass>();
    AU.addPreserved<LoopInfoWrapperPass>();
    AU.addPreserved<DominatorTreeWrapperPass>();
  }

  bool runOnFunction(Function &F) override;
};
} // namespace

char UnifyLoopExitsLegacyPass::ID = 0;

FunctionPass *llvm::createUnifyLoopExitsPass() {
  return new UnifyLoopExitsLegacyPass();
}

INITIALIZE_PASS_BEGIN(UnifyLoopExitsLegacyPass, "unify-loop-exits",
                      "Fixup each natural loop to have a single exit block",
                      false /* Only looks at CFG */, false /* Analysis Pass */)
INITIALIZE_PASS_DEPENDENCY(DominatorTreeWrapperPass)
INITIALIZE_PASS_DEPENDENCY(LoopInfoWrapperPass)
INITIALIZE_PASS_END(UnifyLoopExitsLegacyPass, "unify-loop-exits",
                    "Fixup each natural loop to have a single exit block",
                    false /* Only looks at CFG */, false /* Analysis Pass */)

// The current transform introduces new control flow paths which may break the
// SSA requirement that every def must dominate all its uses. For example,
// consider a value D defined inside the loop that is used by some instruction
// U outside the loop. It follows that D dominates U, since the original
// program has valid SSA form. After merging the exits, all paths from D to U
// now flow through the unified exit block. In addition, there may be other
// paths that do not pass through D, but now reach the unified exit
// block. Thus, D no longer dominates U.
//
// Restore the dominance by creating a phi for each such D at the new unified
// loop exit. But when doing this, ignore any uses U that are in the new unified
// loop exit, since those were introduced specially when the block was created.
//
// The use of SSAUpdater seems like overkill for this operation. The location
// for creating the new PHI is well-known, and also the set of incoming blocks
// to the new PHI.
static void restoreSSA(const DominatorTree &DT, const Loop *L,
                       SmallVectorImpl<BasicBlock *> &Incoming,
                       BasicBlock *LoopExitBlock) {
  using InstVector = SmallVector<Instruction *, 8>;
  using IIMap = MapVector<Instruction *, InstVector>;
  IIMap ExternalUsers;
  for (auto *BB : L->blocks()) {
    for (auto &I : *BB) {
      for (auto &U : I.uses()) {
        auto UserInst = cast<Instruction>(U.getUser());
        auto UserBlock = UserInst->getParent();
        if (UserBlock == LoopExitBlock)
          continue;
        if (L->contains(UserBlock))
          continue;
        LLVM_DEBUG(dbgs() << "added ext use for " << I.getName() << "("
                          << BB->getName() << ")"
                          << ": " << UserInst->getName() << "("
                          << UserBlock->getName() << ")"
                          << "\n");
        ExternalUsers[&I].push_back(UserInst);
      }
    }
  }

  if (ExternalUsers.empty())
    return;

  // The loop blocks that dominate each incoming (exiting) block: its chain of
  // dominator tree ancestors up to the loop header, which holds every loop
  // block dominating it. Looking a def's block up in this set answers the
  // dominance query below. The tree is not updated for the hubs while the
  // loops are processed (see runImpl); only this chain inside the loop is
  // relied on, which those hubs do not change.
  SmallVector<SmallPtrSet<const BasicBlock *, 8>, 8> InDominators(
      Incoming.size());
  for (auto [In, Dominators] : zip_equal(Incoming, InDominators))
    for (auto *N = DT.getNode(In); N && L->contains(N->getBlock());
         N = N->getIDom())
      Dominators.insert(N->getBlock());

  // Same result as `Def->getParent() == In || DT.dominates(Def, In)`. The
  // invoke case asks the tree directly, so it would see the stale tree; it
  // is not reached, because both pass entry points accept only functions
  // whose terminators are branches, returns and unreachable.
  auto DefDominates = [&](const Instruction *Def, unsigned InIdx) {
    const BasicBlock *In = Incoming[InIdx];
    if (isa<InvokeInst>(Def))
      return Def->getParent() == In || DT.dominates(Def, In);
    // An unreachable block is dominated by every def.
    return !DT.isReachableFromEntry(In) ||
           InDominators[InIdx].contains(Def->getParent());
  };

  for (const auto &II : ExternalUsers) {
    // For each Def used outside the loop, create NewPhi in
    // LoopExitBlock. NewPhi receives Def only along exiting blocks that
    // dominate it, while the remaining values are undefined since those paths
    // didn't exist in the original CFG.
    auto Def = II.first;
    LLVM_DEBUG(dbgs() << "externally used: " << Def->getName() << "\n");
    auto NewPhi =
        PHINode::Create(Def->getType(), Incoming.size(),
                        Def->getName() + ".moved", LoopExitBlock->begin());
    for (auto [InIdx, In] : enumerate(Incoming)) {
      LLVM_DEBUG(dbgs() << "predecessor " << In->getName() << ": ");
      if (DefDominates(Def, InIdx)) {
        LLVM_DEBUG(dbgs() << "dominated\n");
        NewPhi->addIncoming(Def, In);
      } else {
        LLVM_DEBUG(dbgs() << "not dominated\n");
        NewPhi->addIncoming(PoisonValue::get(Def->getType()), In);
      }
    }

    LLVM_DEBUG(dbgs() << "external users:");
    for (auto *U : II.second) {
      LLVM_DEBUG(dbgs() << " " << U->getName());
      U->replaceUsesOfWith(Def, NewPhi);
    }
    LLVM_DEBUG(dbgs() << "\n");
  }
}

static bool unifyLoopExits(DominatorTree &DT, LoopInfo &LI, Loop *L) {
  // To unify the loop exits, we need a list of the exiting blocks as
  // well as exit blocks. The functions for locating these lists both
  // traverse the entire loop body. It is more efficient to first
  // locate the exiting blocks and then examine their successors to
  // locate the exit blocks.
  SmallVector<BasicBlock *, 8> ExitingBlocks;
  L->getExitingBlocks(ExitingBlocks);

  // A loop with no exits (e.g. `for(;;) noreturn_call();` in musl _Exit.c)
  // has nothing to unify. ControlFlowHub::finalize would dereference an
  // empty SetVector on this input. Bail out cleanly.
  if (ExitingBlocks.empty())
    return false;

  // Redirect exiting edges through a control flow hub.
  ControlFlowHub CHub;
  for (auto *BB : ExitingBlocks) {
    auto *Branch = cast<BranchInst>(BB->getTerminator());
    BasicBlock *Succ0 = Branch->getSuccessor(0);
    Succ0 = L->contains(Succ0) ? nullptr : Succ0;

    BasicBlock *Succ1 =
        Branch->isUnconditional() ? nullptr : Branch->getSuccessor(1);
    Succ1 = L->contains(Succ1) ? nullptr : Succ1;
    CHub.addBranch(BB, Succ0, Succ1);

    LLVM_DEBUG(dbgs() << "Added exiting branch: " << BB->getName() << " -> {"
                      << (Succ0 ? Succ0->getName() : "<none>") << ", "
                      << (Succ1 ? Succ1->getName() : "<none>") << "}\n");
  }

  // The dominator tree is not updated here: runImpl rebuilds it once all
  // loops are done (see there). restoreSSA only asks how blocks of this loop
  // dominate each other, which no hub changes.
  SmallVector<BasicBlock *, 8> GuardBlocks;
  BasicBlock *LoopExitBlock =
      CHub.finalize(/*DTU=*/nullptr, GuardBlocks, "loop.exit",
                    MaxBooleansInControlFlowHub.getValue());

  restoreSSA(DT, L, ExitingBlocks, LoopExitBlock);

  // The guard blocks were created outside the loop, so they need to become
  // members of the parent loop.
  if (auto ParentLoop = L->getParentLoop()) {
    for (auto *G : GuardBlocks) {
      ParentLoop->addBasicBlockToLoop(G, LI);
    }
  }

  return true;
}

static bool runImpl(Function &F, LoopInfo &LI, DominatorTree &DT) {

  bool Changed = false;
  auto Loops = LI.getLoopsInPreorder();
  for (auto *L : Loops) {
    LLVM_DEBUG(dbgs() << "Processing loop:\n"; L->print(dbgs()));
    Changed |= unifyLoopExits(DT, LI, L);
  }

  // The dominator tree is rebuilt once, after all loops. Updating it after
  // each loop's hub cost a rebuild of the subtree under each deleted exit
  // edge's nearest common dominator, which lies before the loop, so on a
  // function of many loops in sequence each loop paid for the rest of the
  // function. The tree is not needed in between: restoreSSA asks only
  // whether a block of the loop being processed dominates one of its exiting
  // blocks, and every dominator of a loop block that lies below the loop
  // header is in the loop (a path from the header to the block stays in the
  // loop). The hubs created before are all outside that loop (a loop comes
  // after its ancestors in preorder, and a hub sits in the parent loop of the
  // loop it serves), and every path into the loop enters through its header,
  // so they change no dominance between its blocks.
  if (Changed)
    DT.recalculate(F);

  // Verify the updated analyses once per function. Every check below walks
  // the whole function (the dominator tree) or a whole loop (its parent
  // loop), so running them after each loop made the pass quadratic in the
  // number of loops in builds with assertions enabled.
  if (Changed) {
#if defined(EXPENSIVE_CHECKS)
    assert(DT.verify(DominatorTree::VerificationLevel::Full));
#else
    assert(DT.verify(DominatorTree::VerificationLevel::Fast));
#endif // EXPENSIVE_CHECKS
    for (auto *L : Loops)
      L->verifyLoop();
#if defined(EXPENSIVE_CHECKS)
    LI.verify(DT);
#endif // EXPENSIVE_CHECKS
  }
  return Changed;
}

bool UnifyLoopExitsLegacyPass::runOnFunction(Function &F) {
  LLVM_DEBUG(dbgs() << "===== Unifying loop exits in function " << F.getName()
                    << "\n");
  auto &LI = getAnalysis<LoopInfoWrapperPass>().getLoopInfo();
  auto &DT = getAnalysis<DominatorTreeWrapperPass>().getDomTree();

  assert(hasOnlySimpleTerminator(F) && "Unsupported block terminator.");

  return runImpl(F, LI, DT);
}

namespace llvm {

PreservedAnalyses UnifyLoopExitsPass::run(Function &F,
                                          FunctionAnalysisManager &AM) {
  LLVM_DEBUG(dbgs() << "===== Unifying loop exits in function " << F.getName()
                    << "\n");
  // The legacy pass asserts this; the pass handles only these terminators.
  if (!hasOnlySimpleTerminator(F))
    return PreservedAnalyses::all();

  auto &LI = AM.getResult<LoopAnalysis>(F);
  auto &DT = AM.getResult<DominatorTreeAnalysis>(F);

  if (!runImpl(F, LI, DT))
    return PreservedAnalyses::all();
  PreservedAnalyses PA;
  PA.preserve<LoopAnalysis>();
  PA.preserve<DominatorTreeAnalysis>();
  return PA;
}
} // namespace llvm
