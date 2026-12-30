#include "VortexBranchDivergence.h"

#include "llvm/Support/Debug.h"
#include "RISCV.h"
#include "RISCVSubtarget.h"
#include "llvm/InitializePasses.h"
#include "llvm/Pass.h"
#include "llvm/CodeGen/CodeGenTargetMachineImpl.h"
#include "llvm/CodeGen/TargetPassConfig.h"

#include "llvm/ADT/DenseMap.h"
#include "llvm/ADT/MapVector.h"
#include "llvm/ADT/PostOrderIterator.h"
#include "llvm/ADT/STLExtras.h"
#include "llvm/ADT/SmallPtrSet.h"
#include "llvm/ADT/SmallVector.h"
#include "llvm/ADT/StringExtras.h"
#include "llvm/ADT/StringSwitch.h"

#include "llvm/IR/Dominators.h"
#include "llvm/IR/InlineAsm.h"
#include "llvm/IR/IntrinsicsRISCV.h"
#include "llvm/IR/PatternMatch.h"
#include "llvm/IR/InstIterator.h"
#include "llvm/IR/ModuleSlotTracker.h"
#include "llvm/IR/IRBuilder.h"
#include "llvm/IR/DerivedTypes.h"        // for PointerType

#include "llvm/Transforms/Scalar.h"
#include "llvm/Transforms/Utils.h"
#include "llvm/Transforms/Utils/SSAUpdater.h"
#include "llvm/Transforms/Utils/BasicBlockUtils.h"
#include "llvm/Transforms/Utils/Local.h"

#include "llvm/Analysis/UniformityAnalysis.h"
#include "llvm/Analysis/AliasAnalysis.h"
#include "llvm/Analysis/LoopInfo.h"
#include "llvm/Analysis/LoopPass.h"
#include "llvm/Analysis/RegionInfo.h"
#include "llvm/Analysis/RegionIterator.h"
#include "llvm/Analysis/RegionPass.h"
#include "llvm/Analysis/InstructionSimplify.h"
#include "llvm/Analysis/TargetTransformInfo.h"
#include "llvm/Analysis/PostDominators.h"
#include "llvm/Analysis/CallGraph.h"
#include "llvm/Analysis/ValueTracking.h" // for GetPointerBaseWithConstantOffset

#include "llvm/CodeGen/MachineBasicBlock.h"
#include "llvm/CodeGen/MachineConstantPool.h"
#include "llvm/CodeGen/MachineDominators.h"
#include "llvm/CodeGen/MachineFrameInfo.h"
#include "llvm/CodeGen/MachineFunction.h"
#include "llvm/CodeGen/MachineFunctionPass.h"
#include "llvm/CodeGen/MachineInstr.h"
#include "llvm/CodeGen/MachineInstrBuilder.h"
#include "llvm/CodeGen/MachineOperand.h"
#include "llvm/CodeGen/MachineRegisterInfo.h"

#include "llvm/ADT/SCCIterator.h"

#include "llvm/IR/LegacyPassManager.h"

#include <iostream>

using namespace vortex;
using namespace llvm;
using namespace llvm::PatternMatch;

#define DEBUG_TYPE "vortex-branch-divergence"

// -vortex-branch-opt level (RISCVTargetMachine.cpp)
extern int gVortexBranchDivergenceOptLevel;

// Complexity guard — the structurization + divergence pipeline (StructurizeCFG
// in particular) has worst-case exponential behavior on large/complex CFGs.
// musl printf-family (vfprintf=422 BBs, iconv=227, vfwprintf=149) hangs for
// minutes-hours. Skip the divergence pipeline for functions over this BB
// count — critical SIMT math (sinf=25, sin/cos=13) is well under. Such large
// functions are usually I/O / parsing / crypto that aren't called from SIMT.
static cl::opt<unsigned> VortexMaxDivergenceBBs(
    "vortex-divergence-max-bbs",
    cl::desc("Skip the Vortex divergence pipeline for functions with more "
             "basic blocks than this (worst-case exponential complexity)"),
    cl::init(100));

// The size guard exists for host-support/toolchain code (musl vfprintf-class
// CFGs) where structurization is prohibitively slow and divergence is
// impossible. In a device-program module (one that contains SIMT kernel
// entries) skipping is NEVER safe: a divergent branch compiled as a scalar
// warp branch silently drops lanes. Detect kernel entries via the same two
// markers the backend honors elsewhere ("vortex-kernel" fn attribute and the
// `vortex.kernel` global annotation), plus the SPIR kernel calling convention
// used by OpenCL front ends.
static bool moduleHasSIMTKernels(const Module &M) {
  for (const Function &F : M) {
    if (F.getCallingConv() == CallingConv::SPIR_KERNEL)
      return true;
    if (F.hasFnAttribute("vortex-kernel"))
      return true;
  }
  const GlobalVariable *GA = M.getGlobalVariable("llvm.global.annotations");
  if (GA && GA->hasInitializer()) {
    if (const auto *CA = dyn_cast<ConstantArray>(GA->getInitializer())) {
      for (const Value *Op : CA->operands()) {
        const auto *CS = dyn_cast<ConstantStruct>(Op);
        if (!CS || CS->getNumOperands() < 2)
          continue;
        const auto *StrGV =
            dyn_cast<GlobalVariable>(CS->getOperand(1)->stripPointerCasts());
        if (!StrGV || !StrGV->hasInitializer())
          continue;
        const auto *Str =
            dyn_cast<ConstantDataArray>(StrGV->getInitializer());
        if (Str && Str->isCString() && Str->getAsCString() == "vortex.kernel")
          return true;
      }
    }
  }
  return false;
}

// Size-guard predicate: skip only when the function is large AND the module
// has no SIMT kernels (i.e. this is host-support/toolchain code).
static bool skipDivergenceForSize(const Function &F) {
  return F.size() > VortexMaxDivergenceBBs &&
         !moduleHasSIMTKernels(*F.getParent());
}

// The size verdict, made once by VortexBranchDivergence0 and recorded on the
// function; measured here only before that pass has run. Structurization grows
// the CFG, so measuring again afterwards could disagree with the lowering.
static bool isDivergenceSkipped(const Function &F) {
  if (F.hasFnAttribute("vortex-divergence-skipped"))
    return true;
  if (F.hasFnAttribute("vortex-divergence-lowered"))
    return false;
  return skipDivergenceForSize(F);
}

namespace vortex {

class NamePrinter {
private:
  std::unique_ptr<ModuleSlotTracker> MST_;

public:
  void init(Function* function) {
    auto module = function->getParent();
    MST_ = std::make_unique<ModuleSlotTracker>(module);
    MST_->incorporateFunction(*function);
  }

  std::string ValueName(llvm::Value* V) {
    std::string str("V.");
    if (V->hasName()) {
      str += std::string(V->getName().data(), V->getName().size());
    } else {
      auto slot = MST_->getLocalSlot(V);
      str += std::to_string(slot);
    }
    return str;
  }

  std::string BBName(llvm::BasicBlock* BB) {
    std::string str("BB.");
    if (BB->hasName()) {
      str += std::string(BB->getName().data(), BB->getName().size());
    } else {
      auto slot = MST_->getLocalSlot(&BB->front());
      if (slot > 0) {
        str += std::to_string(slot - 1);
      } else {
        str = "";
      }
    }
    return str;
  }
};

static void FindSuccessor(DenseSet<BasicBlock *>& visited,
                          BasicBlock* current,
                          BasicBlock* target,
                          std::vector<BasicBlock*>& out) {
  visited.insert(current);
  auto branch = dyn_cast<BranchInst>(current->getTerminator());
  if (!branch)
    return;
  for (auto succ : branch->successors()) {
    if (succ == target) {
      out.push_back(current);
    } else {
      if (visited.count(succ) == 0) {
        FindSuccessor(visited, succ, target, out);
      }
    }
  }
}

static void FindSuccessor(BasicBlock* start, BasicBlock* target, std::vector<BasicBlock*>& out) {
  DenseSet<BasicBlock *> visited;
  FindSuccessor(visited, start, target, out);
}

class ReplaceSuccessor {
private:
  DenseMap<std::pair<PHINode*, BasicBlock*>, PHINode*> phi_table_;
  NamePrinter namePrinter_;

public:

  void init(Function* function) {
    namePrinter_.init(function);
    phi_table_.clear();
  }

  bool replaceSuccessor(BasicBlock* BB, BasicBlock* oldSucc, BasicBlock* newSucc) {
    auto branch = dyn_cast<BranchInst>(BB->getTerminator());
    if (branch) {
      for (unsigned i = 0, n = branch->getNumSuccessors(); i < n; ++i) {
        auto succ = branch->getSuccessor(i);
        if (succ == oldSucc) {
          LLVM_DEBUG(dbgs() << "****** replace " << namePrinter_.BBName(BB) << ".succ[" << i << "]: " << namePrinter_.BBName(oldSucc) << " with " << namePrinter_.BBName(newSucc) << "\n");
          branch->setSuccessor(i, newSucc);
          this->replacePhiDefs(oldSucc, BB, newSucc);
          return true;
        }
      }
    }
    return false;
  }

  void replacePhiDefs(BasicBlock* block, BasicBlock* oldPred, BasicBlock* newPred) {
    // process all phi nodes in old successor
    for (auto II = block->begin(), IE = block->end(); II != IE; ++II) {
      PHINode *phi = dyn_cast<PHINode>(II);
      if (!phi)
        continue;

      for (unsigned op = 0, nOps = phi->getNumOperands(); op != nOps; ++op) {
        if (phi->getIncomingBlock(op) != oldPred)
          continue;

        PHINode* phi_stub;
        auto key = std::make_pair(phi, newPred);
        auto entry = phi_table_.find(key);
        if (entry != phi_table_.end()) {
          phi_stub = entry->second;
        } else {
          // create corresponding Phi node in new block
          phi_stub = PHINode::Create(phi->getType(), 1, phi->getName(), &newPred->front());
          phi_table_[key] = phi_stub;

          // add new phi to succesor's phi node
          phi->addIncoming(phi_stub, newPred);
        }

        // move phi's operand into new phi node
        Value *del_value = phi->removeIncomingValue(op);
        phi_stub->addIncoming(del_value, oldPred);
      }
    }
   }
};

static void InsertBasicBlock(const std::vector<BasicBlock*> BBs, BasicBlock* succBB, BasicBlock* newBB) {
  DenseMap<std::pair<PHINode*, BasicBlock*>, PHINode*> phi_table;
  for (auto BB : BBs) {
    auto TI = BB->getTerminator();
    TI->replaceSuccessorWith(succBB, newBB);
    for (auto& I : *succBB) {
      auto phi = dyn_cast<PHINode>(&I);
      if (!phi)
        continue;
      for (unsigned op = 0, n = phi->getNumOperands(); op != n; ++op) {
        if (phi->getIncomingBlock(op) != BB)
          continue;
        PHINode* phi_stub;
        auto key = std::make_pair(phi, newBB);
        auto entry = phi_table.find(key);
        if (entry != phi_table.end()) {
          phi_stub = entry->second;
        } else {
          // create corresponding Phi node in new block
          phi_stub = PHINode::Create(phi->getType(), 1, phi->getName(), &newBB->front());
          phi_table[key] = phi_stub;
          // add new phi to succesor's phi node
          phi->addIncoming(phi_stub, newBB);
        }
        // move phi's operand into new phi node
        auto value = phi->removeIncomingValue(op);
        phi_stub->addIncoming(value, BB);
      }
    }
  }
}

static BasicBlock* SplitBasicBlockBefore(BasicBlock* BB, BasicBlock::iterator I, const Twine &BBName) {
  assert(BB->getTerminator() &&
         "Can't use splitBasicBlockBefore on degenerate BB!");
  assert(I != BB->end() &&
         "Trying to get me to create degenerate basic block!");

  assert((!isa<PHINode>(*I) || BB->getSinglePredecessor()) &&
         "cannot split on multi incoming phis");

  auto New = BasicBlock::Create(BB->getContext(), BBName, BB->getParent(), BB);
  // Save DebugLoc of split point before invalidating iterator.
  auto Loc = I->getDebugLoc();
  // Move all of the specified instructions from the original basic block into
  // the new basic block.
  New->splice(New->end(), BB, I);

  // Loop through all of the predecessors of the 'this' block (which will be the
  // predecessors of the New block), replace the specified successor 'this'
  // block to point at the New block and update any PHI nodes in 'this' block.
  // If there were PHI nodes in 'this' block, the PHI nodes are updated
  // to reflect that the incoming branches will be from the New block and not
  // from predecessors of the 'this' block.
  SmallVector<BasicBlock *, 32> preds(predecessors(BB));
  for (auto Pred : preds) {
    auto TI = Pred->getTerminator();
    TI->replaceSuccessorWith(BB, New);
    BB->replacePhiUsesWith(Pred, New);
  }
  // Add a branch instruction from  "New" to "this" Block.
  auto BI = BranchInst::Create(BB, New);
  BI->setDebugLoc(Loc);

  return New;
}

static bool isUniformlyReached(BasicBlock &BB, UniformityInfo &UI) {
  SmallVector<BasicBlock*,8> Worklist(predecessors(&BB));
  SmallPtrSet<BasicBlock*,8> Visited;
  while (!Worklist.empty()) {
    auto CBB = Worklist.pop_back_val();
    if (UI.isDivergent(CBB->getTerminator()))
      return false;
    for (auto PBB : predecessors(CBB)) {
      if (Visited.insert(PBB).second) {
        Worklist.push_back(PBB);
      }
    }
  }
  return true;
}

static uint32_t findArgAlloca(Function &F, Argument &Arg, SmallPtrSet<Value*, 8> &Allocas) {
  uint32_t count = 0;
  for (auto &BB : F) {
    for (auto &I : BB) {
      if (auto SI = dyn_cast<StoreInst>(&I)) {
        auto SIV = SI->getValueOperand();
        if (SIV == &Arg) {
          auto PO = SI->getPointerOperand();
          auto AI = llvm::findAllocaForValue(PO);
          if (AI) {
            count = Allocas.insert(AI).second ? (count + 1) : count;
          }
        }
      }
    }
  }
  return count;
}

static bool isDerivedFrom(Value *V, Value *Base, LoopInfo &LI) {
  SmallVector<const Value*, 8> Bases;
  llvm::getUnderlyingObjects(V, Bases, &LI, 0);
  return llvm::is_contained(Bases, Base);
}

static void addPassAndDeps(legacy::FunctionPassManager &FPM,
                           AnalysisID PassID,
                           SmallPtrSetImpl<AnalysisID> &alreadyAdded,
                           Pass *P = nullptr) {
  // Mark this pass as added first to prevent infinite recursion
  if (!alreadyAdded.insert(PassID).second) {
    if (P != nullptr) {
      LLVM_DEBUG(dbgs() << "VX: addPassAndDeps(): " << P->getPassName() << " (ID=" << PassID << ") already added!\n");
      std::abort();
    }
    return;
  }

  if (P == nullptr) {
    if (auto PI = PassRegistry::getPassRegistry()->getPassInfo(PassID)) {
      P = PI->createPass();
    } else {
      LLVM_DEBUG(dbgs() << "VX: addPassAndDeps(): pass not found: " << PassID << "!\n");
      std::abort();
    }
  }

  AnalysisUsage AU;
  P->getAnalysisUsage(AU);

  for (auto ReqID : AU.getRequiredSet()) {
    addPassAndDeps(FPM, ReqID, alreadyAdded);
  }

  for (auto ReqID : AU.getRequiredTransitiveSet()) {
    addPassAndDeps(FPM, ReqID, alreadyAdded);
  }

  //LLVM_DEBUG(dbgs() << "*** VX: addPassAndDeps(): added " << P->getPassName() << " (ID=" << PassID << ").\n");
  FPM.add(P);
}

static void addPassAndDeps(legacy::FunctionPassManager &FPM,
                           Pass *P,
                           SmallPtrSetImpl<AnalysisID> &alreadyAdded) {
  addPassAndDeps(FPM, P->getPassID(), alreadyAdded, P);
}

///////////////////////////////////////////////////////////////////////////////

struct VortexDivergenceAnalysis0 : public ModulePass {
public:

  static char ID;

  VortexDivergenceAnalysis0();

  StringRef getPassName() const override;

  void getAnalysisUsage(AnalysisUsage &AU) const override;

  bool runOnModule(Module &M) override;
};

///////////////////////////////////////////////////////////////////////////////

struct VortexDivergenceAnalysis1 : public ModulePass {
public:

  static char ID;

  VortexDivergenceAnalysis1();

  StringRef getPassName() const override;

  void getAnalysisUsage(AnalysisUsage &AU) const override;

  bool runOnModule(Module &M) override;
};

///////////////////////////////////////////////////////////////////////////////

struct VortexDivergenceArguments : public FunctionPass {
public:

  static char ID;

  VortexDivergenceArguments();

  StringRef getPassName() const override;

  void getAnalysisUsage(AnalysisUsage &AU) const override;

  bool runOnFunction(Function &F) override;

private:

  bool markLoadsAfterCall(CallBase *CB, AllocaInst *AI, DominatorTree &DT, dv_info_t *dv_info);

  bool isDivergentOutputPointer(Function &F, Argument &PtrArg,
    AliasAnalysis &AA, UniformityInfo &UA, LoopInfo &LI, TargetLibraryInfo &TLI);
};

///////////////////////////////////////////////////////////////////////////////

struct VortexBranchDivergence0 : public FunctionPass {
public:

  static char ID;

  VortexBranchDivergence0();

  StringRef getPassName() const override;

  void getAnalysisUsage(AnalysisUsage &AU) const override;

  bool runOnFunction(Function &F) override;
};

///////////////////////////////////////////////////////////////////////////////

class VortexBranchDivergence1 : public FunctionPass {
public:

  static char ID;

  VortexBranchDivergence1(int divergenceMode = 0);

  StringRef getPassName() const override;

  void getAnalysisUsage(AnalysisUsage &AU) const override;

  bool runOnFunction(Function &F) override;

private:

  void initialize(Function &M);

  void processBranches(LLVMContext* context, Function* function, PostDominatorTree &PDT);

  void processLoops(LLVMContext* context, Function* function);

  using StackEntry = std::pair<BasicBlock *, Value *>;
  using StackVector = SmallVector<StackEntry, 16>;

  int divergenceMode_;

  ReplaceSuccessor replaceSuccessor_;
  NamePrinter namePrinter_;

  std::vector<BasicBlock*> div_blocks_;
  DenseSet<BasicBlock*> div_blocks_set_;

  std::vector<Loop*> loops_;
  DenseSet<Loop*> loops_set_;

  Type* SizeTTy_;

  Function *tmask_func_;
  Function *pred_func_;
  Function *pred_n_func_;
  Function *tmc_func_;
  Function *split_func_;
  Function *split_n_func_;
  Function *join_func_;
  Function *mov_func_;
};

///////////////////////////////////////////////////////////////////////////////

struct VortexBranchDivergence2 : public MachineFunctionPass {
public:
  static char ID;
  VortexBranchDivergence2(int PassMode);

  bool runOnMachineFunction(MachineFunction &MF) override;

  StringRef getPassName() const override;

private:
  int PassMode_;
};

}

///////////////////////////////////////////////////////////////////////////////

namespace llvm {

void initializeVortexDivergenceAnalysis0Pass(PassRegistry &);
void initializeVortexDivergenceAnalysis1Pass(PassRegistry &);
void initializeVortexDivergenceArgumentsPass(PassRegistry &);
void initializeVortexBranchDivergence0Pass(PassRegistry &);
void initializeVortexBranchDivergence1Pass(PassRegistry &);
void initializeVortexBranchDivergence2Pass(PassRegistry &);

ModulePass *createVortexDivergenceAnalysis0Pass() {
  return new VortexDivergenceAnalysis0();
}

ModulePass *createVortexDivergenceAnalysis1Pass() {
  return new VortexDivergenceAnalysis1();
}

FunctionPass *createVortexDivergenceArgumentsPass() {
  return new VortexDivergenceArguments();
}

FunctionPass *createVortexBranchDivergence0Pass() {
  return new VortexBranchDivergence0();
}

FunctionPass *createVortexBranchDivergence1Pass(int divergenceMode) {
  return new VortexBranchDivergence1(divergenceMode);
}

FunctionPass *createVortexBranchDivergence2Pass(int PassMode) {
  return new VortexBranchDivergence2(PassMode);
}

}

INITIALIZE_PASS_BEGIN(VortexDivergenceAnalysis0, "vortex-divergence-analysis-0",
                      "Vortex Divergence Analysis Prelogue", false, false)
INITIALIZE_PASS_DEPENDENCY(CallGraphWrapperPass)
INITIALIZE_PASS_DEPENDENCY(TargetPassConfig)
INITIALIZE_PASS_END(VortexDivergenceAnalysis0, "vortex-divergence-analysis-0",
                    "Vortex Divergence Analysis Prelogue", false, false)

//--

INITIALIZE_PASS(VortexDivergenceAnalysis1, "vortex-divergence-analysis-1",
                "Vortex Divergence Analysis Epilogue", false, false)

//--

INITIALIZE_PASS_BEGIN(VortexDivergenceArguments, "vortex-divergence-arguments",
                      "Vortex Divergence Arguments", false, false)
INITIALIZE_PASS_DEPENDENCY(AAResultsWrapperPass)
INITIALIZE_PASS_DEPENDENCY(UniformityInfoWrapperPass)
INITIALIZE_PASS_DEPENDENCY(DominatorTreeWrapperPass)
INITIALIZE_PASS_DEPENDENCY(TargetLibraryInfoWrapperPass)
INITIALIZE_PASS_DEPENDENCY(LoopInfoWrapperPass)
INITIALIZE_PASS_END(VortexDivergenceArguments, "vortex-divergence-arguments",
                    "Vortex Divergence Arguments", false, false)

//--

INITIALIZE_PASS_BEGIN(VortexBranchDivergence0, "vortex-branch-divergence-0",
                      "Vortex Branch Divergence Pre-Processing", false, false)
INITIALIZE_PASS_DEPENDENCY(UniformityInfoWrapperPass)
INITIALIZE_PASS_DEPENDENCY(TargetPassConfig)
INITIALIZE_PASS_END(VortexBranchDivergence0, "vortex-branch-divergence-0",
                    "Vortex Branch Divergence Pre-Processing", false, false)

//--

INITIALIZE_PASS_BEGIN(VortexBranchDivergence1, "vortex-branch-divergence-1",
                      "Vortex Branch Divergence", false, false)
INITIALIZE_PASS_DEPENDENCY(LoopInfoWrapperPass)
INITIALIZE_PASS_DEPENDENCY(LoopSimplify)
INITIALIZE_PASS_DEPENDENCY(RegionInfoPass)
INITIALIZE_PASS_DEPENDENCY(PostDominatorTreeWrapperPass)
INITIALIZE_PASS_DEPENDENCY(UniformityInfoWrapperPass)
INITIALIZE_PASS_DEPENDENCY(TargetPassConfig)
INITIALIZE_PASS_END(VortexBranchDivergence1, "vortex-branch-divergence-1",
                    "Vortex Branch Divergence", false, false)

//--

INITIALIZE_PASS(VortexBranchDivergence2, "VortexBranchDivergence-2",
                "Vortex Branch Divergence Post-Processing", false, false)

///////////////////////////////////////////////////////////////////////////////

namespace vortex {

static bool recordCallSiteArgs(Function &F, const dv_info_t *dv_info,
                               const UniformityInfo *UA);
static void markAddressTakenArgs(Function &F);
static bool storesPrivateAddress(Function &F, const dv_info_t *dv_info);

char VortexDivergenceAnalysis0::ID = 0;

StringRef VortexDivergenceAnalysis0::getPassName() const {
  return "Vortex Divergence Analysis Prelogue";
}

VortexDivergenceAnalysis0::VortexDivergenceAnalysis0()
  : ModulePass(ID) {
  initializeVortexDivergenceAnalysis0Pass(*PassRegistry::getPassRegistry());
}

void VortexDivergenceAnalysis0::getAnalysisUsage(AnalysisUsage &AU) const {
  AU.addRequired<CallGraphWrapperPass>();
  AU.addRequired<TargetPassConfig>();
  ModulePass::getAnalysisUsage(AU);
}

bool VortexDivergenceAnalysis0::runOnModule(Module &M) {
  LLVM_DEBUG(dbgs() << "*** VX: VortexDivergenceAnalysis0::runOnModule(): " << M.getName() << "\n");

  TargetLibraryInfoImpl TLII(Triple(M.getTargetTriple()));
  auto &TPC = getAnalysis<TargetPassConfig>();
  auto &TM = TPC.getTM<CodeGenTargetMachineImpl>();

  // build legacy pass manager
  legacy::FunctionPassManager FPM(&M);

  SmallPtrSet<AnalysisID, 32> alreadyAdded;

  auto TTIWP = createTargetTransformInfoWrapperPass(TM.getTargetIRAnalysis());
  addPassAndDeps(FPM, TTIWP, alreadyAdded);

  auto PC = TM.createPassConfig(FPM);
  addPassAndDeps(FPM, PC, alreadyAdded);

  auto TLIWP = new TargetLibraryInfoWrapperPass(TLII);
  addPassAndDeps(FPM, TLIWP, alreadyAdded);

  auto VDAP = new VortexDivergenceArguments;
  addPassAndDeps(FPM, VDAP, alreadyAdded);

  FPM.doInitialization();

  // clear divergence info
  DivergenceInfo::clear(&M);

  // build function call graph
  SmallVector<Function*, 32> funcs;
  auto &CG = getAnalysis<CallGraphWrapperPass>().getCallGraph();
  for (auto Icg = scc_begin(&CG), Ecg = scc_end(&CG); Icg != Ecg; ++Icg) {
    for (auto &CGN : *Icg) {
      auto F = CGN->getFunction();
      if (!F || F->isDeclaration())
        continue;
      funcs.push_back(F);
    }
  }

  // Traverse call graph in reverse post-order; execute analysis passes on each
  // function until convergence. Skip pathologically-complex functions (musl's
  // vfprintf-class, hundreds of BBs in one region) — their structurization is
  // exponential anyway and downstream VortexBranchDivergence0/1 will also bail
  // (via the same VortexMaxDivergenceBBs guard). Also cap the fixed-point
  // iteration count to avoid pathological convergence on large modules.
  for (auto F : funcs) {
    markAddressTakenArgs(*F);
  }

  bool changed;
  unsigned iter = 0;
  static constexpr unsigned kMaxFixedPointIterations = 16;
  do {
    changed = false;
    DivergenceInfo::beginIteration(&M);
    for (auto it = funcs.rbegin(), ie = funcs.rend(); it != ie; ++it) {
      if (isDivergenceSkipped(**it)) {
        LLVM_DEBUG(dbgs() << "*** VX: skip large function in analysis: "
                          << (*it)->getName() << " (" << (*it)->size()
                          << " BBs)\n");
        // Its call sites still count: as divergent, and for what they pass.
        auto dv = DivergenceInfo::get(*it);
        changed |= recordCallSiteArgs(**it, dv, nullptr);
        if (storesPrivateAddress(**it, dv)) {
          changed |= DivergenceInfo::setPrivateEscaped(&M);
        }
        continue;
      }
      changed |= FPM.run(**it);
    }
    if (++iter >= kMaxFixedPointIterations) {
      LLVM_DEBUG(dbgs() << "*** VX: hit fixed-point iteration cap ("
                        << kMaxFixedPointIterations << ")\n");
      if (changed) {
        // Unsettled: no argument verdict can be trusted, so none is uniform.
        DivergenceInfo::clearUniformInArgs(&M);
      }
      break;
    }
  } while (changed);

  FPM.doFinalization();

  return false;
}

///////////////////////////////////////////////////////////////////////////////

char VortexDivergenceAnalysis1::ID = 0;

StringRef VortexDivergenceAnalysis1::getPassName() const {
  return "Vortex Divergence Analysis Epilogue";
}

VortexDivergenceAnalysis1::VortexDivergenceAnalysis1()
  : ModulePass(ID) {
  initializeVortexDivergenceAnalysis1Pass(*PassRegistry::getPassRegistry());
}

void VortexDivergenceAnalysis1::getAnalysisUsage(AnalysisUsage &AU) const {
  ModulePass::getAnalysisUsage(AU);
}

bool VortexDivergenceAnalysis1::runOnModule(Module &M) {
  LLVM_DEBUG(dbgs() << "*** VX: VortexDivergenceAnalysis1::runOnModule(): " << M.getName() << "\n");
  DivergenceInfo::clear(&M);
  return false;
}

///////////////////////////////////////////////////////////////////////////////

// Whether V, a pointer or an integer address, may point into a thread's stack.
// Every thread has its own stack at the same addresses, so the address can be
// uniform while the data behind it differs per thread. Follows address
// arithmetic back to its base: an alloca, a byval copy, or an argument a caller
// passed a private address in (dv_info_t::isPrivateArg). A call's result may
// be derived from any of its arguments. An address loaded from memory is
// private only once the module has stored a private address somewhere that is
// not itself private (DivergenceInfo::isPrivateEscaped); a private address
// handed to an external function is assumed not to come back that way.
static bool mayPointToPrivate(const Value *V, const dv_info_t *dv_info,
                              SmallPtrSetImpl<const Value *> &Visited,
                              unsigned Depth = 0) {
  static constexpr unsigned kMaxDepth = 32;
  if (Depth > kMaxDepth)
    return true; // conservative
  if (!Visited.insert(V).second)
    return false;
  if (isa<AllocaInst>(V))
    return true;
  if (auto Arg = dyn_cast<Argument>(V))
    return Arg->hasByValAttr() || (dv_info && dv_info->isPrivateArg(Arg));
  if (isa<Constant>(V))
    return false;
  if (auto LI = dyn_cast<LoadInst>(V))
    return DivergenceInfo::isPrivateEscaped(LI->getModule());
  auto rec = [&](const Value *Op) {
    return mayPointToPrivate(Op, dv_info, Visited, Depth + 1);
  };
  if (auto GEP = dyn_cast<GEPOperator>(V))
    return rec(GEP->getPointerOperand());
  if (auto PN = dyn_cast<PHINode>(V)) {
    for (auto &In : PN->incoming_values()) {
      if (rec(In))
        return true;
    }
    return false;
  }
  if (auto SI = dyn_cast<SelectInst>(V))
    return rec(SI->getTrueValue()) || rec(SI->getFalseValue());
  if (auto Op = dyn_cast<Operator>(V)) {
    switch (Op->getOpcode()) {
    case Instruction::BitCast:
    case Instruction::AddrSpaceCast:
    case Instruction::IntToPtr:
    case Instruction::PtrToInt:
    case Instruction::ZExt:
    case Instruction::SExt:
    case Instruction::Trunc:
    case Instruction::Freeze:
      return rec(Op->getOperand(0));
    case Instruction::ExtractValue:
    case Instruction::ExtractElement:
      return rec(Op->getOperand(0));
    case Instruction::Add:
    case Instruction::Sub:
    case Instruction::Or:
    case Instruction::Xor:
    case Instruction::And:
    case Instruction::InsertValue:
    case Instruction::InsertElement:
    case Instruction::ShuffleVector:
      // either operand may carry the base address
      return rec(Op->getOperand(0)) || rec(Op->getOperand(1));
    default:
      break;
    }
  }
  if (auto CB = dyn_cast<CallBase>(V)) {
    for (auto &A : CB->args()) {
      Type *T = A->getType();
      if ((T->isPointerTy() || T->isIntegerTy() || T->isAggregateType() ||
           T->isVectorTy()) && rec(A))
        return true;
    }
  }
  return false;
}

// Records what F's call sites pass to local functions: whether each argument
// is uniform (without UA, as for a function the analysis skips, every value is
// taken as divergent) and whether it may point into the stack. A function whose
// address is taken has callers no one sees; its arguments stay divergent and
// private (markAddressTakenArgs).
static bool recordCallSiteArgs(Function &F, const dv_info_t *dv_info,
                               const UniformityInfo *UA) {
  bool changed = false;
  for (auto &I : instructions(F)) {
    auto CB = dyn_cast<CallBase>(&I);
    if (!CB)
      continue;
    auto Callee = CB->getCalledFunction();
    if (!Callee || !Callee->hasLocalLinkage() || Callee->hasAddressTaken())
      continue;
    const unsigned an = std::min<unsigned>(CB->arg_size(), Callee->arg_size());
    for (unsigned ai = 0; ai < an; ++ai) {
      auto value = CB->getArgOperand(ai);
      auto arg = Callee->getArg(ai);
      bool isDivergent = !UA || UA->isDivergent(value);
      LLVM_DEBUG(dbgs() << "*** VX: " << (isDivergent ? "divergent" : "uniform") << " function call argument" << ai << "' in '" << F.getName() << "': " << I << "\n");
      changed |= DivergenceInfo::setUniformInArg(Callee, arg, !isDivergent);
      SmallPtrSet<const Value *, 16> Visited;
      if (mayPointToPrivate(value, dv_info, Visited)) {
        LLVM_DEBUG(dbgs() << "*** VX: private function call argument" << ai << " in '" << F.getName() << "': " << I << "\n");
        changed |= DivergenceInfo::setPrivateArg(Callee, arg);
      }
    }
  }
  return changed;
}

static void markAddressTakenArgs(Function &F) {
  if (!F.hasLocalLinkage() || !F.hasAddressTaken())
    return;
  for (auto &Arg : F.args())
    DivergenceInfo::setPrivateArg(&F, &Arg);
}

// Whether F stores a private address where a load that is not private can read
// it back: into non-private memory, or through an atomic.
static bool storesPrivateAddress(Function &F, const dv_info_t *dv_info) {
  auto priv = [&](const Value *V) {
    SmallPtrSet<const Value *, 16> Visited;
    return mayPointToPrivate(V, dv_info, Visited);
  };
  for (auto &I : instructions(F)) {
    if (auto SI = dyn_cast<StoreInst>(&I)) {
      if (priv(SI->getValueOperand()) && !priv(SI->getPointerOperand()))
        return true;
    } else if (auto RMW = dyn_cast<AtomicRMWInst>(&I)) {
      if (priv(RMW->getValOperand()))
        return true;
    } else if (auto CX = dyn_cast<AtomicCmpXchgInst>(&I)) {
      if (priv(CX->getNewValOperand()))
        return true;
    }
  }
  return false;
}

char VortexDivergenceArguments::ID = 0;

StringRef VortexDivergenceArguments::getPassName() const {
  return "Vortex Divergence Arguments";
}

VortexDivergenceArguments::VortexDivergenceArguments()
  : FunctionPass(ID) {
  initializeVortexDivergenceArgumentsPass(*PassRegistry::getPassRegistry());
}

void VortexDivergenceArguments::getAnalysisUsage(AnalysisUsage &AU) const {
  AU.addRequired<AAResultsWrapperPass>();
  AU.addRequired<UniformityInfoWrapperPass>();
  AU.addRequired<DominatorTreeWrapperPass>();
  AU.addRequired<TargetLibraryInfoWrapperPass>();
  AU.addRequired<LoopInfoWrapperPass>();
  FunctionPass::getAnalysisUsage(AU);
}

bool VortexDivergenceArguments::runOnFunction(Function &F) {
  LLVM_DEBUG(dbgs() << "*** VX: VortexDivergenceArguments::runOnFunction(): " << F.getName() << "\n");

  auto dv_info = DivergenceInfo::get(&F);
  auto &AA = getAnalysis<AAResultsWrapperPass>().getAAResults();
  auto &UA = getAnalysis<UniformityInfoWrapperPass>().getUniformityInfo();
  auto &DT = getAnalysis<DominatorTreeWrapperPass>().getDomTree();
  auto &LI = getAnalysis<LoopInfoWrapperPass>().getLoopInfo();
  auto &TLI = getAnalysis<TargetLibraryInfoWrapperPass>().getTLI(F);

  bool changed = recordCallSiteArgs(F, dv_info, &UA);

  if (storesPrivateAddress(F, dv_info)) {
    changed |= DivergenceInfo::setPrivateEscaped(F.getParent());
  }

  // analyze pointers that function calls may write divergently
  for (auto &BB : F) {
    for (auto &I : BB) {
      if (auto CB = dyn_cast<CallBase>(&I)) {
        for (unsigned ai = 0, an = CB->arg_size(); ai < an; ++ai) {
          auto value = CB->getArgOperand(ai);
          bool isPtrArgDivergent = false;
          bool isPtrArg = value->getType()->isPointerTy();
          if (isPtrArg) {
            auto PtrLoc = MemoryLocation(value, LocationSize::beforeOrAfterPointer());
            if (CB->mayWriteToMemory()
             && AA.getModRefInfo(CB, PtrLoc) >= ModRefInfo::Mod) {
              isPtrArgDivergent = true; // assume divergent
            }
          }
          if (auto Callee = CB->getCalledFunction()) {
            if (Callee->hasLocalLinkage() && ai < Callee->arg_size()) {
              auto arg = Callee->getArg(ai);
              if (isPtrArgDivergent) {
                // check if prioor analysis has already evaluated this pointer
                isPtrArgDivergent = !DivergenceInfo::isUniformOutArg(Callee, arg);
                LLVM_DEBUG(dbgs() << "*** VX: isUniformOutArg() - " << (isPtrArgDivergent ? "divergent" : "uniform") << " function call pointer argument" << ai << "' in '" << F.getName() << "': " << I << "\n");
              }
            }
          }
          if (isPtrArg) {
            // function call arguments that are pointers could be written
            // by the caller function witha divergent value, making all loads
            // from that pointer divergent.
            LLVM_DEBUG(dbgs() << "*** VX: " << (isPtrArgDivergent ? "divergent" : "uniform") << " function call pointer argument" << ai << "' in '" << F.getName() << "': " << I << "\n");
            if (isPtrArgDivergent) {
              auto AI = llvm::findAllocaForValue(value);
              if (AI) {
                changed |= this->markLoadsAfterCall(CB, AI, DT, dv_info);
              }
            }
          }
        }
      }
    }
  }

  // analyze function pointer arguments
  for (auto &Arg : F.args()) {
    if (!Arg.getType()->isPointerTy())
      continue; // skip non-pointers
    bool isDivergent = this->isDivergentOutputPointer(F, Arg, AA, UA, LI, TLI);
    changed |= dv_info->setUniformOutArg(&Arg, !isDivergent);
  }

  // analyze return instructions
  bool is_ret_divergent = false;
  for (auto &BB : F) {
    if (auto RI = dyn_cast<ReturnInst>(BB.getTerminator())) {
      auto RetVal = RI->getReturnValue();
      if (RetVal) {
        bool isDivergent = UA.isDivergent(RetVal);
        LLVM_DEBUG(dbgs() << "*** VX: " << (isDivergent ? "divergent" : "uniform") << " returned value '" << RetVal->getName() << "' in '" << F.getName() << "': " << *RI << "\n");
        if (isDivergent) {
          is_ret_divergent = true;
        }
      }
    }
  }
  changed |= dv_info->setUniformRet(!is_ret_divergent);

  return changed;
}

// Scan forward in the CFG, marking only loads from AI as divergent
bool VortexDivergenceArguments::markLoadsAfterCall(CallBase *CB, AllocaInst *AI, DominatorTree &DT, dv_info_t *dv_info) {
  bool changed = false;
  auto F = CB->getFunction();
  for (Instruction &I : instructions(*F)) {
    if (auto *LI = dyn_cast<LoadInst>(&I)) {
      // Check if CB dominates this load
      if (!DT.dominates(CB, LI))
        continue;
      // Check that the load really comes from AI
      auto LIP = LI->getPointerOperand();
      auto LAI = llvm::findAllocaForValue(LIP);
      if (LAI == AI) {
        // Mark this load as divergent
        changed |= dv_info->setDivergentInstr(LI);
      }
    }
  }
  return changed;
}

bool VortexDivergenceArguments::isDivergentOutputPointer(
    Function &F,
    Argument &PtrArg,
    AliasAnalysis &AA,
    UniformityInfo &UA,
    LoopInfo &LI,
    TargetLibraryInfo &TLI) {
  assert(PtrArg.getType()->isPointerTy());

  SmallPtrSet<Value*, 8> ArgAllocas;
  ArgAllocas.insert(&PtrArg);
  findArgAlloca(F, PtrArg, ArgAllocas);

  for (auto &BB : F) {
    for (auto &I : BB) {
      // Check for calls that might modify the pointer
      if (auto CB = dyn_cast<CallBase>(&I)) {
        for (unsigned ai = 0, an = CB->arg_size(); ai < an; ++ai) {
          auto ArgV = CB->getArgOperand(ai);
          if (!ArgV->getType()->isPointerTy())
            continue;
          for (auto V : ArgAllocas) {
             // first check if is this call escapes pointer V
            if (isDerivedFrom(ArgV, V, LI)) {
              bool NoCapture = false;
              if (auto Callee = CB->getCalledFunction()) {
                if (ai < Callee->arg_size()) {
                  auto CalleeArg = Callee->getArg(ai);
                  NoCapture = CalleeArg->hasNoCaptureAttr();
                }
              }
              if (!NoCapture) {
                LLVM_DEBUG(dbgs() << "*** VX: divergent pointer argument '" << PtrArg.getName() << "' in '" << F.getName() << "' escaped by call: " << *CB << "\n");
                return true;
              }
            }
            if (CB->mayWriteToMemory()) {
              auto VLoc = MemoryLocation(V, LocationSize::beforeOrAfterPointer());
              if (AA.getModRefInfo(CB, VLoc) >= ModRefInfo::Mod) {
                // check if a call argunment aliases PtrArg
                auto ML = MemoryLocation::getForArgument(CB, ai, TLI);
                if (AA.alias(ML, VLoc) != AliasResult::NoAlias) {
                  // check if the argument was anlayzed as uniform
                  if (auto Callee = CB->getCalledFunction()) {
                    auto arg = std::next(Callee->arg_begin(), ai);
                    if (DivergenceInfo::isUniformOutArg(Callee, arg))
                      continue; // uniform, move next
                  }
                  LLVM_DEBUG(dbgs() << "*** VX: divergent pointer argument '" << PtrArg.getName() << "' in '" << F.getName() << "' modified by call: " << *CB << "\n");
                  return true; // assume divergent
                }
              }
            }
          }
        }
      } else // Check for stores to the pointer
      if (auto SI = dyn_cast<StoreInst>(&I)) {
        for (auto ArgV : ArgAllocas) {
          auto SV = SI->getValueOperand();
          auto SLoc = MemoryLocation::get(SI);
          {
            // first check is this store escapes the pointer.
            // i.e. the value stored derived from the pointer argument.
            if (isDerivedFrom(SV, ArgV, LI)) {
              // clear out stores into known slots
              bool StoredIntoKnownSlot = false;
              for (auto V : ArgAllocas) {
                MemoryLocation VLoc(V, LocationSize::beforeOrAfterPointer());
                if (AA.alias(SLoc, VLoc) != AliasResult::NoAlias) {
                  StoredIntoKnownSlot = true;
                  break;
                }
              }
              if (!StoredIntoKnownSlot) {
                LLVM_DEBUG(dbgs() << "*** VX: divergent pointer argument '" << PtrArg.getName() << "' in '" << F.getName() << "' escaped by store: " << *SI << "\n");
                return true; // assume divergent
              }
            }
          }

          {
            // Check for divergent store or divergent value.
            // i.e. the destination address overlaps with the pointer argument,
            // and the value stored is divergent or the store is happening in a divergent basic block.
            auto VLoc = MemoryLocation(ArgV, LocationSize::beforeOrAfterPointer());
            if (AA.alias(SLoc, VLoc) != AliasResult::NoAlias) {
              if (UA.isDivergent(SV)
              || !isUniformlyReached(*SI->getParent(), UA)) {
                LLVM_DEBUG(dbgs() << "*** VX: divergent pointer argument '" << PtrArg.getName() << "' in '" << F.getName() << "' written by store: " << *SI << "\n");
                return true; // assume divergent
              }
            }
          }
        }
      }
    }
  }

  LLVM_DEBUG(dbgs() << "*** VX: uniform pointer argument '" << PtrArg.getName() << "' in '" << F.getName() << "'\n");
  return false;
}

///////////////////////////////////////////////////////////////////////////////

char VortexBranchDivergence0::ID = 0;

StringRef VortexBranchDivergence0::getPassName() const {
  return "Vortex Branch Divergence Pre-Processing";
}

VortexBranchDivergence0::VortexBranchDivergence0()
  : FunctionPass(ID) {
  initializeVortexBranchDivergence0Pass(*PassRegistry::getPassRegistry());
}

void VortexBranchDivergence0::getAnalysisUsage(AnalysisUsage &AU) const {
  AU.addPreservedID(BreakCriticalEdgesID);
  AU.addPreservedID(LowerSwitchID);
  AU.addRequired<UniformityInfoWrapperPass>();
  AU.addRequired<TargetPassConfig>();
  FunctionPass::getAnalysisUsage(AU);
}

bool VortexBranchDivergence0::runOnFunction(Function &F) {
  LLVM_DEBUG(dbgs() << "*** VX: VortexBranchDivergence0::runOnFunction(): " << F.getName() << "\n");

  // Complexity guard — see VortexMaxDivergenceBBs at top of file. The
  // structurization + divergence pipeline is worst-case exponential on large
  // CFGs. Never applied to device-program modules (see moduleHasSIMTKernels)
  // — skipping there miscompiles divergent branches. The decision is made
  // HERE, against the pre-structurization size, and recorded as a function
  // attribute: VBD1 must follow it exactly (structurization grows the CFG,
  // so re-measuring the size there diverges from this verdict — processed
  // here + skipped there emits no split/join at all and silently drops
  // lanes on every divergent branch).
  if (F.hasFnAttribute("vortex-divergence-skipped")) {
    return false;
  }
  if (skipDivergenceForSize(F)) {
    F.addFnAttr("vortex-divergence-skipped");
    llvm::errs() << "warning: Vortex divergence pipeline skipped for large "
                 << "function '" << F.getName() << "' (" << F.size()
                 << " BBs > " << VortexMaxDivergenceBBs
                 << "); divergent control flow in it will misexecute\n";
    return false;
  }
  // Lets the argument analysis that runs after structurization keep this
  // verdict instead of measuring the grown CFG (isDivergenceSkipped).
  F.addFnAttr("vortex-divergence-lowered");

  auto &Context = F.getContext();
  auto &TPC = getAnalysis<TargetPassConfig>();
  auto &TM = TPC.getTM<CodeGenTargetMachineImpl>();
  auto &ST = TM.getSubtarget<RISCVSubtarget>(F);
  auto &UA = getAnalysis<UniformityInfoWrapperPass>().getUniformityInfo();

  LLVM_DEBUG(dbgs() << "*** VX: before changes!\n" << F << "\n");

  bool changed = false;

  bool hasStdExtZicond = ST.hasStdExtZicond();

  if (!hasStdExtZicond) {
    // Lower Select instructions into standard if-then-else branches
    SmallVector<SelectInst*, 4> selects;

    for (auto I = inst_begin(F), E = inst_end(F); I != E; ++I) {
      if (auto SI = dyn_cast<SelectInst>(&*I)) {
        if (UA.isUniform(SI))
          continue;
        selects.emplace_back(SI);
      }
    }

    for (auto SI : selects) {
      auto BB = SI->getParent();
      LLVM_DEBUG(dbgs() << "*** VX: unswitching divergent select instruction: " << *SI << "\n");
      SplitBlockAndInsertIfThen(SI->getCondition(), SI, false);
      auto CondBr = cast<BranchInst>(BB->getTerminator());
      auto ThenBB = CondBr->getSuccessor(0);
      auto Phi = PHINode::Create(SI->getType(), 2, "unswitched.select", SI);
      Phi->addIncoming(SI->getTrueValue(), ThenBB);
      Phi->addIncoming(SI->getFalseValue(), BB);
      SI->replaceAllUsesWith(Phi);
      SI->eraseFromParent();
      changed = true;
    }
  }

  if (!hasStdExtZicond) {
    // Lower Min/Max intrinsics into standard if-then-else branches
    SmallVector<MinMaxIntrinsic*, 4> MMs;

    for (auto I = inst_begin(F), E = inst_end(F); I != E; ++I) {
      if (auto MMI = dyn_cast<MinMaxIntrinsic>(&*I)) {
        if (UA.isUniform(MMI))
          continue;
        auto ID = MMI->getIntrinsicID();
        if (ID == Intrinsic::smin
         || ID == Intrinsic::smax
         || ID == Intrinsic::umin
         || ID == Intrinsic::umax) {
          MMs.emplace_back(MMI);
        }
      }
    }

    for (auto MMI : MMs) {
      LLVM_DEBUG(dbgs() << "*** VX: unswitching divergent min/max instruction: " << *MMI << "\n");
      auto BB = MMI->getParent();
      auto ID = MMI->getIntrinsicID();
      auto LHS = MMI->getArgOperand(0);
      auto RHS = MMI->getArgOperand(1);
      IRBuilder<> Builder(MMI);
      auto Cond = (ID == Intrinsic::smin || ID == Intrinsic::smax)
                  ? Builder.CreateICmpSLT(LHS, RHS)
                  : Builder.CreateICmpULT(LHS, RHS);
      SplitBlockAndInsertIfThen(Cond, MMI, false);
      auto CondBr = cast<BranchInst>(BB->getTerminator());
      auto ThenBB = CondBr->getSuccessor(0);
      auto Phi = PHINode::Create(MMI->getType(), 2, "unswitched.minmax", MMI);
      if (ID == Intrinsic::smin || ID == Intrinsic::umin) {
        Phi->addIncoming(LHS, ThenBB);
        Phi->addIncoming(RHS, BB);
      } else {
        Phi->addIncoming(RHS, ThenBB);
        Phi->addIncoming(LHS, BB);
      }
      MMI->replaceAllUsesWith(Phi);
      MMI->eraseFromParent();
      changed = true;
    }
  }

  {
    std::vector<BasicBlock*> ReturningBlocks;
    std::vector<BasicBlock*> UnreachableBlocks;

    for (auto& BB : F) {
      if (isa<ReturnInst>(BB.getTerminator()))
        ReturningBlocks.push_back(&BB);
      else if (isa<UnreachableInst>(BB.getTerminator()))
        UnreachableBlocks.push_back(&BB);
    }

    //
    // Handle return blocks
    //
    BasicBlock* ReturnBlock = nullptr;
    if (ReturningBlocks.empty()) {
      ReturnBlock = nullptr;
    } else if (ReturningBlocks.size() == 1) {
      ReturnBlock = ReturningBlocks.front();
    } else {
      // Otherwise, fold all returns into a single exit block.
      // We need to insert a new basic block into the function, add PHI
      // nodes (if the function returns values), and convert all of the return
      // instructions into unconditional branches.
      BasicBlock *NewRetBlock = BasicBlock::Create(Context, "UnifiedReturnBlock", &F);

      PHINode *PN = nullptr;
      if (F.getReturnType()->isVoidTy()) {
        ReturnInst::Create(Context, nullptr, NewRetBlock);
      } else {
        // If the function doesn't return void... add a PHI node to the block...
        PN = PHINode::Create(F.getReturnType(), ReturningBlocks.size(), "UnifiedRetVal");
        PN->insertInto(NewRetBlock, NewRetBlock->end());
        ReturnInst::Create(Context, PN, NewRetBlock);
      }

      // Loop over all of the blocks, replacing the return instruction with an
      // unconditional branch.
      for (auto BB : ReturningBlocks) {
        // Add an incoming element to the PHI node for every return instruction that
        // is merging into this new block...
        if (PN)
          PN->addIncoming(BB->getTerminator()->getOperand(0), BB);

        BB->back().eraseFromParent();;  // Remove the return insn
        BranchInst::Create(NewRetBlock, BB);
      }
      ReturnBlock = NewRetBlock;
      changed = true;
    }

    //
    // Handle unreacheable blocks
    //
    BasicBlock* UnreachableBlock = nullptr;
    if (UnreachableBlocks.empty()) {
      UnreachableBlock = nullptr;
    } else if (UnreachableBlocks.size() == 1) {
      UnreachableBlock = UnreachableBlocks.front();
    } else {
      UnreachableBlock = BasicBlock::Create(Context, "UnifiedUnreachableBlock", &F);
      new UnreachableInst(Context, UnreachableBlock);
      for (BasicBlock *BB : UnreachableBlocks) {
        BB->back().eraseFromParent();  // Remove the unreachable inst.
        auto Br = BranchInst::Create(UnreachableBlock, BB);
        Br->setMetadata("Unreachable", MDNode::get(Context, std::nullopt));
      }
      changed = true;
    }

    // Ensure single exit block
    if (UnreachableBlock && ReturnBlock) {

      auto NewRetBlock = BasicBlock::Create(Context, "UnifiedReturnAndUnreachableBlock", &F);
      auto RetType = F.getReturnType();
      PHINode* PN = nullptr;

      if (!RetType->isVoidTy()) {
        // Need to insert PhI node to merge return values from incoming blocks
        PN = PHINode::Create(RetType, ReturningBlocks.size(), "UnifiedReturnAndUnreachableVal");
        PN->insertInto(NewRetBlock, NewRetBlock->end());

        auto DummyRetValue = llvm::Constant::getNullValue(RetType);
        PN->addIncoming(DummyRetValue, UnreachableBlock);

        PN->addIncoming(ReturnBlock->getTerminator()->getOperand(0), ReturnBlock);
      }

      ReturnInst::Create(Context, PN, NewRetBlock);

      UnreachableBlock->back().eraseFromParent();
      auto Br = BranchInst::Create(NewRetBlock, UnreachableBlock);
      Br->setMetadata("Unreachable", llvm::MDNode::get(Context, std::nullopt));

      ReturnBlock->back().eraseFromParent();
      BranchInst::Create(NewRetBlock, ReturnBlock);

      ReturnBlock = NewRetBlock;
      changed = true;
    }
  }

  if (changed) {
    LLVM_DEBUG(dbgs() << "*** VX: after changes!\n" << F << "\n");
  }

  return changed;
}

///////////////////////////////////////////////////////////////////////////////

char VortexBranchDivergence1::ID = 0;

VortexBranchDivergence1::VortexBranchDivergence1(int divergenceMode)
  : FunctionPass(ID)
  , divergenceMode_(divergenceMode) {
  initializeVortexBranchDivergence1Pass(*PassRegistry::getPassRegistry());
}

StringRef VortexBranchDivergence1::getPassName() const {
  return "Vortex Branch Divergence";
}

void VortexBranchDivergence1::getAnalysisUsage(AnalysisUsage &AU) const {
  AU.addRequired<LoopInfoWrapperPass>();
  AU.addRequired<RegionInfoPass>();
  AU.addRequired<PostDominatorTreeWrapperPass>();
  AU.addRequired<UniformityInfoWrapperPass>();
  AU.addRequired<TargetPassConfig>();
  FunctionPass::getAnalysisUsage(AU);
}

void VortexBranchDivergence1::initialize(Function &F) {
  auto& M = *F.getParent();
  auto& Context = M.getContext();

  auto sizeTSize = M.getDataLayout().getPointerSizeInBits();
  switch (sizeTSize) {
  case 128: SizeTTy_ = llvm::Type::getInt128Ty(Context); break;
  case 64:  SizeTTy_ = llvm::Type::getInt64Ty(Context); break;
  case 32:  SizeTTy_ = llvm::Type::getInt32Ty(Context); break;
  case 16:  SizeTTy_ = llvm::Type::getInt16Ty(Context); break;
  case 8:   SizeTTy_ = llvm::Type::getInt8Ty(Context); break;
  default:
    LLVM_DEBUG(dbgs() << "Error: invalid pointer size: " << sizeTSize << "\n");
  }

  if (sizeTSize == 64) {
    tmask_func_ = Intrinsic::getDeclaration(&M, Intrinsic::riscv_vx_tmask_i64);
    pred_func_  = Intrinsic::getDeclaration(&M, Intrinsic::riscv_vx_pred_i64);
    pred_n_func_= Intrinsic::getDeclaration(&M, Intrinsic::riscv_vx_pred_n_i64);
    tmc_func_   = Intrinsic::getDeclaration(&M, Intrinsic::riscv_vx_tmc_i64);
    split_func_ = Intrinsic::getDeclaration(&M, Intrinsic::riscv_vx_split_i64);
    split_n_func_ = Intrinsic::getDeclaration(&M, Intrinsic::riscv_vx_split_n_i64);
    join_func_  = Intrinsic::getDeclaration(&M, Intrinsic::riscv_vx_join_i64);
    mov_func_   = Intrinsic::getDeclaration(&M, Intrinsic::riscv_vx_mov_i64);
  } else {
    assert(sizeTSize == 32);
    tmask_func_ = Intrinsic::getDeclaration(&M, Intrinsic::riscv_vx_tmask_i32);
    pred_func_  = Intrinsic::getDeclaration(&M, Intrinsic::riscv_vx_pred_i32);
    pred_n_func_= Intrinsic::getDeclaration(&M, Intrinsic::riscv_vx_pred_n_i32);
    tmc_func_   = Intrinsic::getDeclaration(&M, Intrinsic::riscv_vx_tmc_i32);
    split_func_ = Intrinsic::getDeclaration(&M, Intrinsic::riscv_vx_split_i32);
    split_n_func_ = Intrinsic::getDeclaration(&M, Intrinsic::riscv_vx_split_n_i32);
    join_func_  = Intrinsic::getDeclaration(&M, Intrinsic::riscv_vx_join_i32);
    mov_func_   = Intrinsic::getDeclaration(&M, Intrinsic::riscv_vx_mov_i32);
  }

  namePrinter_.init(&F);
  replaceSuccessor_.init(&F);

  div_blocks_.clear();
  div_blocks_set_.clear();
  loops_.clear();
  loops_set_.clear();
}

// Replace every riscv_vx_uniform marker in F with its source operand and erase
// it. These markers are uniformity hints with no backend lowering — they are
// inserted by UniformAnnotationPass and consumed by the divergence analysis, but
// MUST be removed before instruction selection (otherwise ISel fails with
// "cannot select intrinsic llvm.riscv.vx.uniform"). Safe to run after the
// analysis, or on the size-guard bail-out path where no analysis ran.
static void stripVxUniformMarkers(Function &F) {
  for (auto iter = inst_begin(F), iterE = inst_end(F); iter != iterE;) {
    auto &I = *iter++;
    if (auto II = dyn_cast<IntrinsicInst>(&I)) {
      if (II->getIntrinsicID() == Intrinsic::riscv_vx_uniform) {
        II->replaceAllUsesWith(II->getOperand(0));
        II->eraseFromParent();
      }
    }
  }
}

bool VortexBranchDivergence1::runOnFunction(Function &F) {
  LLVM_DEBUG(dbgs() << "*** VX: VortexBranchDivergence1::runOnFunction(): " << F.getName() << "\n");

  // Follow VBD0's recorded verdict — never re-measure the size here:
  // structurization (run by VBD0) grows the CFG, so a fresh size check can
  // flip the decision mid-pipeline. Processed-by-VBD0 + skipped-here would
  // emit no split/join at all (silent lane-dropping); skipped-by-VBD0 +
  // processed-here emits split/join without structurization (dominance
  // violations).
  if (F.hasFnAttribute("vortex-divergence-skipped")) {
    LLVM_DEBUG(dbgs() << "*** VX: skip divergence on " << F.getName()
                      << " (VBD0 verdict)\n");
    // We skip the divergence transformation, but the riscv_vx_uniform markers
    // still need stripping — leaving them in reaches ISel as "cannot select".
    stripVxUniformMarkers(F);
    return false;
  }

  this->initialize(F);

  auto &UA = getAnalysis<UniformityInfoWrapperPass>().getUniformityInfo();
  auto &RI = getAnalysis<RegionInfoPass>().getRegionInfo();
  auto &LI = getAnalysis<LoopInfoWrapperPass>().getLoopInfo();
  auto &PDT= getAnalysis<PostDominatorTreeWrapperPass>().getPostDomTree();

  //--

  auto &Context = F.getContext();

  LLVM_DEBUG(UA.print(dbgs()));
  LLVM_DEBUG(dbgs() << "*** VX: Region info:\n");
  LLVM_DEBUG(RI.getTopLevelRegion()->dump());
  LLVM_DEBUG(dbgs() << "\n");

  bool changed = false;

  for (auto I = df_begin(&F.getEntryBlock()),
            E = df_end(&F.getEntryBlock()); I != E; ++I) {
    auto BB = *I;
    auto Br = dyn_cast<BranchInst>(BB->getTerminator());
    if (Br == nullptr)
      continue;

    // only process conditional branches
    if (Br->isUnconditional()) {
      LLVM_DEBUG(dbgs() << "*** VX: skip non-conditional branch: " << namePrinter_.BBName(BB) << "\n");
      continue;
    }

    // only process divergent branches
    if (UA.isUniform(Br)
     || (Br->getMetadata("structurizecfg.uniform") != nullptr)) {
      LLVM_DEBUG(dbgs() << "*** VX: skip uniform branch: " << namePrinter_.BBName(BB) << "\n");
      continue;
    }

    auto loop = LI.getLoopFor(BB);
    if (loop != nullptr) {
      auto ipdom = PDT.findNearestCommonDominator(Br->getSuccessor(0), Br->getSuccessor(1));
      if (ipdom && loop->contains(ipdom)) {
        if (div_blocks_set_.insert(BB).second) {
          // add new branch to the list
          LLVM_DEBUG(dbgs() << "*** VX: divergent branch: " << namePrinter_.BBName(BB) << "\n");
          div_blocks_.push_back(BB);
        }
      } else {
        if (loops_set_.insert(loop).second) {
          // add new loop to the list
          LLVM_DEBUG(dbgs() << "*** VX: divergent loop: " << namePrinter_.BBName(loop->getHeader()) << "\n");
          loops_.push_back(loop);
        }
      }
    } else {
      auto ipdom = PDT.findNearestCommonDominator(Br->getSuccessor(0), Br->getSuccessor(1));
      if (ipdom == nullptr) {
        llvm::errs() << "Warning: divergent branch with no IPDOM: " << namePrinter_.BBName(BB) << " --- skipping.\n";
        continue;
      }
      bool has_unreacheable = false;
      for (auto succ : Br->successors()) {
        if (succ->back().getMetadata("Unreachable") != nullptr) {
          has_unreacheable = true;
          break;
        }
      }
      if (has_unreacheable) {
        llvm::errs() << "Warning: divergent branch with unreachable IPDOM: " << namePrinter_.BBName(BB) << " --- skipping.\n";
        continue;
      }
      if (div_blocks_set_.insert(BB).second) {
        // add new branch to the list
        LLVM_DEBUG(dbgs() << "*** VX: divergent branch: " << namePrinter_.BBName(BB) << ", IPDOM=" << namePrinter_.BBName(ipdom) << "\n");
        div_blocks_.push_back(BB);
      }
    }
  }

  // apply transformation
  if (!loops_.empty() || !div_blocks_.empty()) {
    LLVM_DEBUG(dbgs() << "*** VX: before changes!\n" << F << "\n");

    // process the loop
    // This should be done first such that loop analysis is not tempered
    if (!loops_.empty()) {
      this->processLoops(&Context, &F);
      loops_.clear();
      // update PDT
      PDT.recalculate(F);
    }

    // process branches
    if (!div_blocks_.empty()) {
      this->processBranches(&Context, &F, PDT);
      div_blocks_.clear();
    }

    changed = true;

    LLVM_DEBUG(dbgs() << "*** VX: after changes!\n" << F << "\n");
  }

  // remove uniform intrinsics (now that the divergence analysis is done)
  stripVxUniformMarkers(F);

  return changed;
}

void VortexBranchDivergence1::processLoops(LLVMContext* context, Function* function) {
  DenseSet<const BasicBlock *> stub_blocks;

  // traverse the list in reverse order
  for (auto it = loops_.rbegin(), ite = loops_.rend(); it != ite; ++it) {
    auto loop = *it;
    auto header = loop->getHeader();
    assert(header);

    auto preheader = loop->getLoopPreheader();
    assert(preheader);

    auto preheader_term = preheader->getTerminator();
    assert(preheader_term);

    auto preheader_br = dyn_cast<BranchInst>(preheader_term);
    assert(preheader_br);

    LLVM_DEBUG(dbgs() << "*** VX: process loop: " << namePrinter_.BBName(header) << "\n");

    // save current thread mask in preheader
    auto tmask = CallInst::Create(tmask_func_, "tmask", preheader_br);
    LLVM_DEBUG(dbgs() << "*** VX: backup thread mask '" << namePrinter_.ValueName(tmask) << "' before loop preheader branch: " << namePrinter_.BBName(preheader) << "\n");

    // restore thread mask at loop exit blocks
    {
      SmallVector<BasicBlock *, 8> exiting_blocks;
      loop->getExitingBlocks(exiting_blocks); // blocks inside the loop going out

      for (auto exiting_block : exiting_blocks) {
        int exit_edges = 0;
        auto branch = dyn_cast<BranchInst>(exiting_block->getTerminator());
        for (auto succ : branch->successors()) {
          // stub blocks insertion will generate invalid exiting blocks.
          // we just need exclude those new blocks.
          if (loop->contains(succ)
           || stub_blocks.count(succ) != 0)
            continue;

          if (branch->isUnconditional())
            continue;

          // ensure only one exit edge
          assert(exit_edges == 0);
          ++exit_edges;

          // insert a predicate instruction to mask out threads that are exiting the loop

          IRBuilder<> ir_builder(branch);
          auto succ0 = branch->getSuccessor(0);
          auto cond_orig = branch->getCondition();
          auto cond_orig_i1 = ir_builder.CreateICmpNE(cond_orig, ConstantInt::get(cond_orig->getType(), 0), namePrinter_.ValueName(cond_orig) + ".to.i1");
          auto cond_orig_i32 = ir_builder.CreateIntCast(cond_orig_i1, SizeTTy_, false, namePrinter_.ValueName(cond_orig_i1) + ".to.i32");

          // insert a custom mov instruction to prevent branch condition from being optimized away during codegen
          auto cond = CallInst::Create(mov_func_, cond_orig_i32, namePrinter_.ValueName(cond_orig_i32) + ".mov", branch);

          LLVM_DEBUG(dbgs() << "*** VX: insert thread predicate '" << namePrinter_.ValueName(cond) << "' before exiting block: " << namePrinter_.BBName(exiting_block) << "\n");
          if (!loop->contains(succ0)) {
            CallInst::Create(pred_n_func_, {cond, tmask}, "", branch);
          } else {
            CallInst::Create(pred_func_, {cond, tmask}, "", branch);
          }
          LLVM_DEBUG(dbgs() << "*** VX: after predicate change!\n" << function << "\n");

          // change branch condition
          auto cond_i1 = ir_builder.CreateICmpNE(cond, ConstantInt::get(SizeTTy_, 0), namePrinter_.ValueName(cond) + ".to.i1");
          branch->setCondition(cond_i1);
        }
      }
    }
  }
}

void VortexBranchDivergence1::processBranches(LLVMContext* context, Function* function, PostDominatorTree &PDT) {
  std::unordered_map<BasicBlock*, BasicBlock*> ipdoms;

  // pre-gather ipdoms for divergent branches
  for (auto BI = div_blocks_.rbegin(), BIE = div_blocks_.rend(); BI != BIE; ++BI) {
    auto block = *BI;
    auto branch = dyn_cast<BranchInst>(block->getTerminator());
    assert(branch);
    auto ipdom = PDT.findNearestCommonDominator(branch->getSuccessor(0), branch->getSuccessor(1));
    if (ipdom == nullptr) {
      llvm::errs() << "error: divergent branch with no IPDOM: " << namePrinter_.BBName(block) << "\n";
      std::abort();
    }
    ipdoms[block] = ipdom;
  }

  // traverse the list in reverse order
  for (auto BI = div_blocks_.rbegin(), BIE = div_blocks_.rend(); BI != BIE; ++BI) {
    auto block = *BI;
    auto ipdom = ipdoms[block];
    auto branch = dyn_cast<BranchInst>(block->getTerminator());
    assert(branch);
    // insert a mov instruction before split
    IRBuilder<> ir_builder(branch);
    auto cond_orig = branch->getCondition();
    auto cond_orig_i1 = ir_builder.CreateICmpNE(cond_orig, ConstantInt::get(cond_orig->getType(), 0), namePrinter_.ValueName(cond_orig) + ".to.i1");
    auto cond_orig_i32 = ir_builder.CreateIntCast(cond_orig_i1, SizeTTy_, false, namePrinter_.ValueName(cond_orig_i1) + ".to.i32");
    auto cond = CallInst::Create(mov_func_, cond_orig_i32, namePrinter_.ValueName(cond_orig_i32) + ".mov", branch);

    // insert split instruction before divergent branch
    LLVM_DEBUG(dbgs() << "*** VX: insert split '" << namePrinter_.ValueName(cond) << "' before " << namePrinter_.BBName(block) << "'s branch.\n");
    auto stack_ptr = CallInst::Create(split_func_, cond, "", branch);

    // change branch condition
    auto cond_i1 = ir_builder.CreateICmpNE(cond, ConstantInt::get(SizeTTy_, 0), namePrinter_.ValueName(cond) + ".to.i1");
    branch->setCondition(cond_i1);

    // insert a join stub block before ipdom
    auto stub = BasicBlock::Create(*context, "join_stub", function, ipdom);
    LLVM_DEBUG(dbgs() << "*** VX: insert join stub '" << stub->getName() << "' before " << namePrinter_.BBName(ipdom) << "\n");
    auto stub_br = BranchInst::Create(ipdom, stub);
    CallInst::Create(join_func_, stack_ptr, "", stub_br);
    std::vector<BasicBlock*> preds;
    FindSuccessor(block, ipdom, preds);
    for (auto pred : preds) {
      bool found = replaceSuccessor_.replaceSuccessor(pred, ipdom, stub);
      if (!found) {
        std::abort();
      }
    }
  }
}

///////////////////////////////////////////////////////////////////////////////

char VortexBranchDivergence2::ID = 0;

StringRef VortexBranchDivergence2::getPassName() const {
  return "VortexBranchDivergence2Pass";
}

VortexBranchDivergence2::VortexBranchDivergence2(int PassMode)
  : MachineFunctionPass(ID)
  , PassMode_(PassMode) {
  initializeVortexBranchDivergence2Pass(*PassRegistry::getPassRegistry());
}

static bool FindNextJoin(MachineBasicBlock::iterator* out,
                         const MachineBasicBlock::iterator& start,
                         const MachineBasicBlock& curMBB) {
  for (auto it = start; it != curMBB.end(); ++it) {
    if (it->getOpcode() == RISCV::VX_JOIN) {
      *out = it;
      return true;
    }
  }
  if (curMBB.succ_size() == 1) {
    auto succMBB = *curMBB.succ_begin();
    return FindNextJoin(out, succMBB->begin(), *succMBB);
  }
  return false;
}

// A vx_pred[_n] at a divergent loop's exit masks off the threads that leave;
// when none would stay it restores the loop's entry mask and falls through to
// the exit branch. Anything between the vx_pred and the branch would run for
// all those threads, including ones that left by another exit (an exit phi's
// copy would give them this exit's value). PHI elimination and the register
// allocator place their copies, spills and reloads before the first
// terminator, so the vx_preds and the branch become one terminator,
// PseudoVX_PRED_BR, from SSA until before branch relaxation. Its clobbers
// (warp gathers while threads are parked) are early: the condition and masks,
// read after the park, must stay out of the clobbered registers. Every
// vx_pred comes from VortexBranchDivergence1, right before the exiting branch,
// which tests the last one's condition (instruction selection may split the
// block between them: sinkSplitPreds); anything else is a compiler bug,
// reported rather than miscompiled.
static bool isPred(const MachineInstr &MI) {
  return MI.getOpcode() == RISCV::VX_PRED || MI.getOpcode() == RISCV::VX_PRED_N;
}

static bool isExitBranch(const MachineInstr &MI, Register Cond) {
  return (MI.getOpcode() == RISCV::BEQ || MI.getOpcode() == RISCV::BNE) &&
         MI.readsRegister(Cond, /*TRI=*/nullptr);
}

// Whether MBB ends in a loop exit: a BEQ/BNE that tests Cond or the
// condition of a vx_pred in MBB.
static bool endsInExit(MachineBasicBlock &MBB, Register Cond) {
  auto Br = MBB.getFirstTerminator();
  if (Br == MBB.end())
    return false;
  if (isExitBranch(*Br, Cond))
    return true;
  for (MachineInstr &MI : make_range(MBB.begin(), Br))
    if (isPred(MI) && isExitBranch(*Br, MI.getOperand(0).getReg()))
      return true;
  return false;
}

// Instruction selection may split the block after a vx_pred, for a select
// scheduled after it and expanded into a diamond. Returns the block that ends
// in the exit branch if every path from Head reaches it through blocks
// entered only from Head (it and those blocks hold no other exit).
static MachineBasicBlock *findSplitExit(MachineBasicBlock &Head,
                                        Register Cond) {
  MachineBasicBlock *Tail = nullptr;
  SmallPtrSet<MachineBasicBlock *, 8> Region = {&Head};
  SmallVector<MachineBasicBlock *, 8> Work = {&Head};
  while (!Work.empty()) {
    MachineBasicBlock *B = Work.pop_back_val();
    if (B->succ_empty())
      return nullptr;
    for (MachineBasicBlock *S : B->successors()) {
      if (S == &Head)
        return nullptr;
      if (S == Tail)
        continue;
      if (endsInExit(*S, Cond)) {
        if (Tail)
          return nullptr;
        Tail = S;
      } else if (Region.insert(S).second) {
        Work.push_back(S);
      }
    }
  }
  if (!Tail)
    return nullptr;
  for (MachineBasicBlock *B : Region)
    if (B != &Head && any_of(B->predecessors(), [&](MachineBasicBlock *P) {
          return !Region.contains(P);
        }))
      return nullptr;
  if (any_of(Tail->predecessors(),
             [&](MachineBasicBlock *P) { return !Region.contains(P); }))
    return nullptr;
  return Tail;
}

// Puts the vx_preds of a block that instruction selection split after them
// (see findSplitExit) back at their IR position, before the exit branch and
// any vx_pred there. Blocks are visited successors first, so a vx_pred split
// off twice reaches the exit block after the ones that follow it.
static void sinkSplitPreds(MachineBasicBlock &MBB) {
  MachineInstr *LastPred = nullptr;
  for (MachineInstr &MI : MBB)
    if (isPred(MI))
      LastPred = &MI;
  if (!LastPred)
    return;
  Register Cond = LastPred->getOperand(0).getReg();
  if (endsInExit(MBB, Cond) || !Cond.isVirtual())
    return;
  MachineBasicBlock *Tail = findSplitExit(MBB, Cond);
  if (!Tail)
    return; // fusePredBranch reports it
  MachineRegisterInfo &MRI = MBB.getParent()->getRegInfo();
  auto At = std::find_if(Tail->begin(), Tail->getFirstTerminator(), isPred);
  for (MachineInstr &MI : make_early_inc_range(MBB))
    if (isPred(MI)) {
      Tail->splice(At, &MBB, MI.getIterator());
      for (const MachineOperand &MO : MI.explicit_operands())
        if (MO.isReg() && MO.getReg().isVirtual())
          MRI.clearKillFlags(MO.getReg());
    }
}

static bool fusePredBranch(MachineBasicBlock &MBB, const TargetInstrInfo &TII) {
  auto First = find_if(MBB, isPred);
  if (First == MBB.end())
    return false;
  auto fail = [&](const Twine &Why) {
    report_fatal_error("vortex divergence: loop exit in " +
                           MBB.getParent()->getName() + " (" +
                           MBB.getFullName() + "): " + Why,
                       /*gen_crash_diag=*/false);
  };
  auto Br = MBB.getFirstTerminator();
  if (Br == MBB.end() ||
      (Br->getOpcode() != RISCV::BEQ && Br->getOpcode() != RISCV::BNE))
    fail("vx_pred without a beq/bne exit branch");
  SmallVector<MachineInstr *, 2> Preds;
  for (auto I = First; I != Br; ++I) {
    if (isPred(*I)) {
      Preds.push_back(&*I);
      continue;
    }
    // What runs between the vx_preds and the branch moves in front of them.
    // It precedes them in IR (selection may schedule an unchained
    // instruction, such as a CSR read or a load, after them), but nothing
    // ordered with them can follow them: a call, a store, a volatile or
    // atomic access.
    if (I->isCall() || I->mayStore() || I->isTerminator() ||
        any_of(I->memoperands(), [](const MachineMemOperand *MMO) {
          return MMO->isVolatile() || MMO->isAtomic();
        }))
      fail("a call, store, volatile or atomic access after a vx_pred");
  }
  Register Cond = Preds.back()->getOperand(0).getReg();
  if (!Br->readsRegister(Cond, /*TRI=*/nullptr))
    fail("the exit branch does not test the vx_pred's condition");

  // Block placement keeps an unanalyzable block's fall-through successor
  // next to it; an explicit jump leaves it free (expandPredBranch drops the
  // jump if the successor ends up next).
  MachineBasicBlock *FallThrough =
      MBB.getFallThrough(/*JumpToFallThrough=*/false);
  if (FallThrough)
    BuildMI(&MBB, Br->getDebugLoc(), TII.get(RISCV::PseudoBR))
        .addMBB(FallThrough);
  MachineInstrBuilder MIB =
      BuildMI(MBB, Br, Br->getDebugLoc(), TII.get(RISCV::PseudoVX_PRED_BR))
          .addImm(Br->getOpcode() == RISCV::BNE)
          .add(Br->getOperand(0))
          .add(Br->getOperand(1));
  for (MachineInstr *P : Preds)
    MIB.addImm(P->getOpcode() == RISCV::VX_PRED_N)
        .add(P->getOperand(0))
        .add(P->getOperand(1));
  MIB.add(Br->getOperand(2));
  // the vx_preds' clobbers (RISCVTargetLowering::finalizeLowering)
  for (MachineInstr *P : Preds)
    for (const MachineOperand &MO : P->implicit_operands()) {
      if (!MO.isDef())
        fail("a vx_pred with an implicit use");
      if (MIB->definesRegister(MO.getReg(), /*TRI=*/nullptr))
        continue;
      MachineOperand Clobber = MO;
      Clobber.setIsEarlyClobber(true);
      MIB.add(Clobber);
    }
  for (MachineInstr *P : Preds)
    P->eraseFromParent();
  Br->eraseFromParent();
  return true;
}

// PseudoVX_PRED_BR back to its vx_preds and branch, before branch relaxation.
static bool expandPredBranch(MachineBasicBlock &MBB, const TargetInstrInfo &TII,
                             const TargetRegisterInfo &TRI) {
  bool Changed = false;
  for (MachineInstr &MI : make_early_inc_range(MBB.terminators())) {
    if (MI.getOpcode() != RISCV::PseudoVX_PRED_BR)
      continue;
    unsigned NumExplicit = MI.getNumExplicitOperands();
    const DebugLoc &DL = MI.getDebugLoc();
    for (const MachineOperand &MO : MI.explicit_operands())
      if (MO.isReg() && MI.modifiesRegister(MO.getReg(), &TRI))
        report_fatal_error("vortex divergence: a loop exit's condition or "
                           "mask in a register its vx_pred clobbers",
                           /*gen_crash_diag=*/false);
    for (unsigned I = 3; I + 1 < NumExplicit; I += 3) {
      // the branch reads the condition last
      MachineInstrBuilder P =
          BuildMI(MBB, MI, DL,
                  TII.get(MI.getOperand(I).getImm() ? RISCV::VX_PRED_N
                                                    : RISCV::VX_PRED))
              .addReg(MI.getOperand(I + 1).getReg())
              .addReg(MI.getOperand(I + 2).getReg());
      for (const MachineOperand &MO : MI.implicit_operands()) {
        MachineOperand Clobber = MO;
        Clobber.setIsEarlyClobber(false);
        P.add(Clobber);
      }
    }
    MachineInstrBuilder B =
        BuildMI(MBB, MI, DL,
                TII.get(MI.getOperand(0).getImm() ? RISCV::BNE : RISCV::BEQ))
            .add(MI.getOperand(1))
            .add(MI.getOperand(2))
            .add(MI.getOperand(NumExplicit - 1));
    MI.eraseFromParent();
    Changed = true;
    // Block placement cannot fix the terminators of a block it cannot
    // analyze; as it would (MachineBlockPlacement::optimizeBranches): drop a
    // jump to the next block, inverting the branch if it is the one that
    // targets it, else branch conditionally to the likelier successor. The
    // vx_preds do not depend on the polarity.
    auto J = std::next(B->getIterator());
    if (J == MBB.end() || J->getOpcode() != RISCV::PseudoBR)
      break;
    MachineOperand &JDest = J->getOperand(0);
    MachineOperand &BDest = B->getOperand(2);
    auto Invert = [&] {
      B->setDesc(
          TII.get(B->getOpcode() == RISCV::BEQ ? RISCV::BNE : RISCV::BEQ));
    };
    if (MBB.isLayoutSuccessor(JDest.getMBB())) {
      J->eraseFromParent();
    } else if (MBB.isLayoutSuccessor(BDest.getMBB())) {
      Invert();
      BDest.setMBB(JDest.getMBB());
      J->eraseFromParent();
    } else if (MBB.getSuccProbability(find(MBB.successors(), JDest.getMBB())) >
               MBB.getSuccProbability(find(MBB.successors(), BDest.getMBB()))) {
      Invert();
      MachineBasicBlock *T = BDest.getMBB();
      BDest.setMBB(JDest.getMBB());
      JDest.setMBB(T);
    }
    break;
  }
  return Changed;
}

bool VortexBranchDivergence2::runOnMachineFunction(MachineFunction &MF) {
  auto &ST = MF.getSubtarget<RISCVSubtarget>();
  auto TII = ST.getInstrInfo();
  auto& MRI = MF.getRegInfo();

  bool Changed = false;

  switch (PassMode_) {
  case 0:
    for (auto& MBB : MF) {
      for (auto _MII = MBB.instr_begin(), MIIEnd = MBB.instr_end(); _MII != MIIEnd;) {
        auto MII = _MII++;
        auto& MI = *MII;
        if (MI.getOpcode() == RISCV::VX_MOV) {
          auto DestReg = MI.getOperand(0).getReg();
          auto SrcReg = MI.getOperand(1).getReg();
          // keep the destination's class (vx_split takes x0..x31 operands)
          if (SrcReg.isVirtual() && DestReg.isVirtual() &&
              !MRI.constrainRegClass(SrcReg, MRI.getRegClass(DestReg)))
            report_fatal_error("vortex divergence: vx_mov source cannot take "
                               "its destination's register class");
          MRI.replaceRegWith(DestReg, SrcReg);
          MI.eraseFromParent();
          Changed = true;
        }
      }
    }
    for (MachineBasicBlock *MBB : post_order(&MF))
      sinkSplitPreds(*MBB);
    for (MachineBasicBlock &MBB : MF)
      Changed |= fusePredBranch(MBB, *TII);
    break;

  case 2:
    for (MachineBasicBlock &MBB : MF)
      Changed |= expandPredBranch(MBB, *TII, *ST.getRegisterInfo());
    break;

  case 1:
    for (auto& MBB : MF) {
      for (auto _MII = MBB.instr_begin(), MIIEnd = MBB.instr_end(); _MII != MIIEnd;) {
        auto MII = _MII++;
        auto& MI = *MII;
        if (!(MI.getOpcode() == RISCV::VX_SPLIT
          || MI.getOpcode() == RISCV::VX_SPLIT_N))
          continue;

        // find the corresponding branch instruction
        auto MII_br = MII;
        for (;MII_br != MIIEnd; ++MII_br) {
          if (MII_br->isBranch())
            break;
        }

        if (MII_br == MIIEnd
         || MII_br->getOpcode() == RISCV::PseudoBR) {
          // if a join instruction is found in same or proceeding fallthrough blocks,
          // that means the protected branch was removed during optimization passes
          // we can safely remove the left-out split and join instructions
          MachineBasicBlock::iterator MII_join;
          if (FindNextJoin(&MII_join, std::next(MII), MBB)) {
            if (_MII == MII_join) {
              ++_MII;
            }
            MII_join->eraseFromParent();
            MI.eraseFromParent();
            LLVM_DEBUG(dbgs() << "*** VX: Vortex: cleanup removed branches!\n");
            Changed = true;
            continue;
          }

          llvm::errs() << "error: missing divergent branch!\n" << MBB << "\n";
          std::abort();
        }

        // ensure Branch BEQ/BNE xi, x0
        if (!(MII_br->getOpcode() == RISCV::BEQ
          || MII_br->getOpcode() == RISCV::BNE)
        || !MII_br->getOperand(0).isReg()
        || !MII_br->getOperand(1).isReg()
        || MII_br->getOperand(1).getReg() != RISCV::X0) {
          llvm::errs() << "error: unsupported divergent branch!\n" << MBB << "\n";
          std::abort();
        }

        // ensure branch opcode match
        if (MII_br->getOpcode() == RISCV::BEQ) {
          switch (MI.getOpcode()) {
          case RISCV::VX_SPLIT:
            MI.setDesc(TII->get(RISCV::VX_SPLIT_N));
            break;
          case RISCV::VX_SPLIT_N:
            MI.setDesc(TII->get(RISCV::VX_SPLIT));
            break;
          }
          LLVM_DEBUG(dbgs() << "*** VX: Vortex: fixed predicate opcode!\n");
          Changed = true;
          continue;
        }
      }
    }
    break;
  }

  if (Changed) {
    LLVM_DEBUG(dbgs() << "*** VX: after changes!\n" << MF.getName() << "\n");
    LLVM_DEBUG(MF.dump(););
  }

  return false;
}

///////////////////////////////////////////////////////////////////////////////

static bool isUniformVarAnnotation(const IntrinsicInst *II) {
  if (II->getIntrinsicID() != Intrinsic::var_annotation)
    return false;
  auto GV = dyn_cast<GlobalVariable>(II->getArgOperand(1)->stripPointerCasts());
  if (!GV || !GV->hasInitializer())
    return false;
  auto CDA = dyn_cast<ConstantDataArray>(GV->getInitializer());
  return CDA && CDA->isCString() && CDA->getAsCString() == "vortex.uniform";
}

// This pass collects uniform IR annotations and replaces them with
// riscv_vx_uniform intrinsic calls. It processes both metadata-based
// annotations (e.g., "vortex.uniform") and intrinsic-based annotations
// (e.g., "var_annotation" with "vortex.uniform" value).
//
// WARNING: This pass should be executed as early as possible in the pipeline,
// before any optimizations that might remove the annotated instructions.
PreservedAnalyses UniformAnnotationPass::run(Function &F, FunctionAnalysisManager &AM) {
  bool changed = false;

  std::vector<std::pair<Instruction*, bool>> uniformInsts;

  // collect uniform IR annoations
  for (auto& BB : F) {
    for (auto& I : BB) {
      // process metadata-based annotations
      if (I.getMetadata("vortex.uniform") != nullptr) {
        LLVM_DEBUG(dbgs() << "*** VX: found metadata annotation: " << I << "\n");
        uniformInsts.push_back({&I, false}); // false = metadata annotation
      } else
      // process intrinsic-based annotations
      if (auto II = dyn_cast<IntrinsicInst>(&I)) {
        if (isUniformVarAnnotation(II)) {
          auto AnnotatedAlloca = dyn_cast<AllocaInst>(II->getOperand(0));
          if (AnnotatedAlloca) {
            LLVM_DEBUG(dbgs() << "*** VX: found var_annotation: " << *AnnotatedAlloca << "\n");
            uniformInsts.push_back({AnnotatedAlloca, true}); // true = var_annotation annotation
          }
        }
      }
    }
  }

  // process annotated values
  for (auto Instr : uniformInsts) {
    if (Instr.second) {
      // handle var_annotation annotations: every value read from the
      // annotated stack variable is uniform, so each load is marked where it
      // is. (Forwarding one load to all of them would read a single store's
      // value everywhere, dropping every other store, e.g. a loop induction
      // variable's update.) The markers then carry the annotation, so its
      // calls are erased: they pass the variable's address to a call, which
      // keeps SROA from promoting it and leaves each marked load a reload
      // from the stack.
      auto AnnotatedAlloca = reinterpret_cast<AllocaInst*>(Instr.first);
      SmallVector<LoadInst *, 4> Loads;
      SmallVector<IntrinsicInst *, 1> Annotations;
      for (auto User : AnnotatedAlloca->users()) {
        if (auto LI = dyn_cast<LoadInst>(User))
          Loads.push_back(LI);
        else if (auto II = dyn_cast<IntrinsicInst>(User))
          if (II->getArgOperand(0) == AnnotatedAlloca &&
              isUniformVarAnnotation(II))
            Annotations.push_back(II);
      }
      for (auto II : Annotations) {
        II->eraseFromParent();
        changed = true;
      }
      for (auto LI : Loads) {
        IRBuilder<> Builder(LI->getNextNode());
        auto ValueType = LI->getType();
        auto IntrinsicFunc = Intrinsic::getDeclaration(F.getParent(), Intrinsic::riscv_vx_uniform, {ValueType, ValueType});
        auto CallInst = Builder.CreateCall(IntrinsicFunc,
                                           {llvm::UndefValue::get(ValueType)},
                                           LI->getName() + ".uniform");
        LI->replaceAllUsesWith(CallInst);
        CallInst->setArgOperand(0, LI);
        changed = true;
      }
    } else {
      // insert riscv_vx_uniform intrinsic before all uses of annotated instruction
      auto I = Instr.first;
      IRBuilder<> Builder(I->getNextNode());
      auto ValueType = I->getType();
      auto IntrinsicFunc = Intrinsic::getDeclaration(F.getParent(), Intrinsic::riscv_vx_uniform, {ValueType, ValueType});
      auto CallInst = Builder.CreateCall(IntrinsicFunc, {llvm::UndefValue::get(ValueType)}, I->getName() + ".uniform");
      I->replaceAllUsesWith(CallInst);
      CallInst->setArgOperand(0, I);
      changed = true;
    }
  }

  return changed ? PreservedAnalyses::none() : PreservedAnalyses::all();
}

///////////////////////////////////////////////////////////////////////////////

llvm::DenseMap<const llvm::Function*, std::unique_ptr<dv_info_t>>
    DivergenceInfo::dv_infos_;
llvm::DenseSet<const llvm::Module*> DivergenceInfo::private_escaped_;
llvm::sys::Mutex DivergenceInfo::mutex_;

/* dv_info_t entries are heap-allocated: get() hands out raw pointers that
 * callers hold across further get()/setUniformInArg() calls, which insert
 * into the map — an inline-value DenseMap would invalidate them on rehash
 * (seen with 32+ locally-linked callees in one function). */
static dv_info_t &dv_info_slot(
    llvm::DenseMap<const llvm::Function *, std::unique_ptr<dv_info_t>> &m,
    const llvm::Function *F) {
  auto &x = m[F];
  if (!x)
    x.reset(new dv_info_t());
  return *x;
}

dv_info_t* DivergenceInfo::get(const llvm::Function* F) {
  llvm::sys::ScopedLock lock(mutex_);
  return &dv_info_slot(dv_infos_, F);
}

bool DivergenceInfo::setUniformInArg(const llvm::Function* F, const llvm::Argument* Arg, bool is_uniform) {
  llvm::sys::ScopedLock lock(mutex_);
  return dv_info_slot(dv_infos_, F).setUniformInArg(Arg, is_uniform);
}

bool DivergenceInfo::setPrivateArg(const llvm::Function* F, const llvm::Argument* Arg) {
  llvm::sys::ScopedLock lock(mutex_);
  return dv_info_slot(dv_infos_, F).setPrivateArg(Arg);
}

bool DivergenceInfo::setPrivateEscaped(const llvm::Module* M) {
  llvm::sys::ScopedLock lock(mutex_);
  return private_escaped_.insert(M).second;
}

bool DivergenceInfo::isPrivateEscaped(const llvm::Module* M) {
  llvm::sys::ScopedLock lock(mutex_);
  return private_escaped_.count(M) != 0;
}

// Walks the module's functions rather than the map's keys: a key may name a
// function of a module already destroyed.
void DivergenceInfo::beginIteration(const llvm::Module* M) {
  llvm::sys::ScopedLock lock(mutex_);
  for (auto &F : *M) {
    auto it = dv_infos_.find(&F);
    if (it != dv_infos_.end())
      it->second->beginIteration();
  }
}

void DivergenceInfo::clearUniformInArgs(const llvm::Module* M) {
  llvm::sys::ScopedLock lock(mutex_);
  for (auto &F : *M) {
    auto it = dv_infos_.find(&F);
    if (it != dv_infos_.end())
      it->second->clearUniformInArgs();
  }
}

bool DivergenceInfo::isUniformRet(const llvm::Function* F) {
  llvm::sys::ScopedLock lock(mutex_);
  auto it = dv_infos_.find(F);
  if (it != dv_infos_.end()) {
    return it->second->isUniformRet();
  }
  return false; // conservative
}

bool DivergenceInfo::isUniformOutArg(const llvm::Function* F, const llvm::Argument* Arg) {
  llvm::sys::ScopedLock lock(mutex_);
  auto it = dv_infos_.find(F);
  if (it != dv_infos_.end()) {
    return it->second->isUniformOutArg(Arg);
  }
  return false; // conservative
}

void DivergenceInfo::clear(const llvm::Module* M) {
  llvm::sys::ScopedLock lock(mutex_);
  private_escaped_.erase(M);
  for (auto &F : *M) {
    dv_infos_.erase(&F);
  }
}

///////////////////////////////////////////////////////////////////////////////

DivergenceTracker::DivergenceTracker(const Function &F)
  : function_(&F)
  , initialized_(false) {
  // Note: defer initialization until use because this constructor is also invoked,
  // when divergence analysis is not needed as part of the RISCVTTIImpl's contruction.
}

void DivergenceTracker::initialize() {
  LLVM_DEBUG(dbgs() << "*** VX: DivergenceTracker::initialize(): " << function_->getName() << "\n");
  dv_info_ = DivergenceInfo::get(function_);
  initialized_ = true;
}

bool DivergenceTracker::isSourceOfDivergence(const Value *V) {
  if (!initialized_) {
    this->initialize();
  }

  if (dv_info_->isDivergentInstr(V)) {
    LLVM_DEBUG(dbgs() << "*** VX: divergent=true for variable: " << *V << "\n");
    return true; // divergent
  }

  // We conservatively assume all function arguments to potentially be divergent
  // except when they are marked as uniform.
  if (auto Arg = dyn_cast<Argument>(V)) {
    if (dv_info_->isUniformInArg(Arg)) {
      LLVM_DEBUG(dbgs() << "*** VX: divergent=false for argument: " << *V << "\n");
      return false; // uniform
    } else {
      LLVM_DEBUG(dbgs() << "*** VX: divergent=true for argument: " << *V << "\n");
      return true; // divergent
    }
  }

  // Atomics are divergent because they are executed sequentially: when an
  // atomic operation refers to the same address in each thread, then each
  // thread after the first sees the value written by the previous thread as
  // original value.
  if (isa<AtomicRMWInst>(V)
   || isa<AtomicCmpXchgInst>(V)) {
    LLVM_DEBUG(dbgs() << "*** VX: divergent=true for atomic variable: " << *V << "\n");
    return true;
  }

  // A load from a thread's stack reads a different value in every thread,
  // even at a uniform address.
  if (auto LI = dyn_cast<LoadInst>(V)) {
    const Value *Ptr = LI->getPointerOperand();
    auto It = private_ptr_cache_.find(Ptr);
    if (It == private_ptr_cache_.end()) {
      SmallPtrSet<const Value *, 16> Visited;
      It = private_ptr_cache_.try_emplace(Ptr, mayPointToPrivate(Ptr, dv_info_, Visited)).first;
    }
    if (It->second) {
      LLVM_DEBUG(dbgs() << "*** VX: divergent=true for private load: " << *V << "\n");
      return true;
    }
  }

  // We conservatively assume function return values are divergent
  // if they are not marked as uniform in isAlwaysUniform
  // this list also include intrinsics like "Intrinsic::threadlocal_address"
  // used for accessing TLS variables.
  if (isa<CallBase>(V)) {
    LLVM_DEBUG(dbgs() << "*** VX: divergent=true for function call: " << *V << "\n");
    return true; // assume divergent
  }

  // we are not certain about the rest!
  LLVM_DEBUG(dbgs() << "*** VX: divergent=false for variable: " << *V << "\n");
  return false;
}

// Returns the CSR accessed by a single-instruction inline-asm CSR access, or
// std::nullopt when the asm is something else or its CSR is not a constant.
// The CSR is the second operand of csrr/csrrw/csrrs/csrrc(i) and the first of
// csrw/csrs/csrc(i). It is written as an asm operand ($N, ${N}, ${N:mod}), a
// number or a CSR name.
static std::optional<uint64_t> getInlineAsmCSR(const CallBase &CB) {
  auto *IA = cast<InlineAsm>(CB.getCalledOperand());
  StringRef AsmStr = StringRef(IA->getAsmString()).trim();
  if (AsmStr.find_first_of("\n;") != StringRef::npos)
    return std::nullopt;

  StringRef Mnemonic = AsmStr.take_until(isSpace);
  int CSRIdx = StringSwitch<int>(Mnemonic)
                   .Cases("csrr", "csrrw", "csrrs", "csrrc", 1)
                   .Cases("csrrwi", "csrrsi", "csrrci", 1)
                   .Cases("csrw", "csrs", "csrc", 0)
                   .Cases("csrwi", "csrsi", "csrci", 0)
                   .Default(-1);
  if (CSRIdx < 0)
    return std::nullopt;
  SmallVector<StringRef, 3> Ops;
  AsmStr.drop_front(Mnemonic.size()).split(Ops, ',');
  if (Ops.size() <= unsigned(CSRIdx))
    return std::nullopt;
  StringRef Op = Ops[CSRIdx].trim();

  if (!Op.consume_front("$")) {
    uint64_t CSR;
    if (!Op.getAsInteger(0, CSR))
      return CSR;
    if (auto *SysReg = RISCVSysReg::lookupSysRegByName(Op))
      return SysReg->Encoding;
    return std::nullopt;
  }

  if (Op.consume_front("{"))
    Op = Op.take_until([](char C) { return C == '}' || C == ':'; });
  unsigned OpNo;
  if (Op.getAsInteger(10, OpNo))
    return std::nullopt;
  // Asm operands number the outputs, inputs and labels in constraint order;
  // only inputs and indirect outputs are call arguments.
  unsigned ArgNo = 0;
  for (const InlineAsm::ConstraintInfo &CI : IA->ParseConstraints()) {
    if (CI.Type == InlineAsm::isClobber)
      continue;
    bool IsArg = CI.Type == InlineAsm::isInput ||
                 (CI.Type == InlineAsm::isOutput && CI.isIndirect);
    if (OpNo-- == 0) {
      if (!IsArg)
        return std::nullopt;
      if (auto *C = dyn_cast<ConstantInt>(CB.getArgOperand(ArgNo)))
        return C->getZExtValue();
      return std::nullopt;
    }
    ArgNo += IsArg;
  }
  return std::nullopt;
}

bool DivergenceTracker::isAlwaysUniform(const Value *V) {
  if (!initialized_) {
    this->initialize();
  }

  // -vortex-branch-opt=1: no hardware-based always-uniform analysis.
  if (gVortexBranchDivergenceOptLevel == 1) {
    LLVM_DEBUG(dbgs() << "*** VX: isAlwaysUniform disabled (vortex-branch-opt=1)\n");
    return false;
  }

  if (auto CB = dyn_cast<CallBase>(V)) {
    if (auto II = dyn_cast<IntrinsicInst>(CB)) {
      if (II->getIntrinsicID() == Intrinsic::riscv_vx_uniform) {
        LLVM_DEBUG(dbgs() << "*** VX: uniform=true for intrinsic annotation: " << *V << "\n");
        return true;
      }
    } else
    if (CB->isInlineAsm()) {
      // All machine CSRs and some special user CSRs are always uniform
      if (auto CSR = getInlineAsmCSR(*CB)) {
        uint64_t Addr = *CSR;
        // extract RISC-V CSR privileged level
        uint32_t level = (Addr >> 8) & 0x3;
        // Machine CSRs are always uniform
        if (level == 0x3) {
          LLVM_DEBUG(dbgs() << "*** VX: uniform=true for machine CSR: Add=" << format_hex(Addr, 0) << ", " << *V << "\n");
          return true;
        }
        if (Addr == 0xCC1    // warp_id
         || Addr == 0xCC2    // core_id
         || Addr == 0xCC3    // active warps
         || Addr == 0xCC4) { // active threads
          // special user CSRs are also uniform
          LLVM_DEBUG(dbgs() << "*** VX: uniform=true for special user CSR: Add=" << format_hex(Addr, 0) << ", " << *V << "\n");
          return true;
        }
      }
      LLVM_DEBUG(dbgs() << "*** VX: uniform=false for inline assembly: " << *V << "\n");
      return false; // unknown
    } else {
      if (auto Callee = CB->getCalledFunction()) {
        // We conservatively assume function return values are divergent
        // except when they are marked as uniform.
        bool is_uniform = DivergenceInfo::isUniformRet(Callee);
        if (is_uniform) {
          LLVM_DEBUG(dbgs() << "*** VX: uniform=true for function Call: " << *V << "\n");
          return true; // uniform
        }
        LLVM_DEBUG(dbgs() << "*** VX: uniform=false for function Call: " << *V << "\n");
        return false; // unknown
      } else {
        LLVM_DEBUG(dbgs() << "*** VX: uniform=false for indirect Call: " << *V << "\n");
        return false; // unknown
      }
    }
  }
  // we not certain about the rest!
  LLVM_DEBUG(dbgs() << "*** VX: uniform=false for variable: " << *V << "\n");
  return false;
}

} // vortex
