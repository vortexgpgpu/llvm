//===-- RISCVTargetMachine.cpp - Define TargetMachine for RISC-V ----------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// Implements the info about RISC-V target spec.
//
//===----------------------------------------------------------------------===//

#include "RISCVTargetMachine.h"
#include "MCTargetDesc/RISCVBaseInfo.h"
#include "RISCV.h"
#include "RISCVMachineFunctionInfo.h"
#include "RISCVTargetObjectFile.h"
#include "RISCVTargetTransformInfo.h"
#include "TargetInfo/RISCVTargetInfo.h"
#include "llvm/Analysis/TargetTransformInfo.h"
#include "llvm/CodeGen/GlobalISel/CSEInfo.h"
#include "llvm/CodeGen/GlobalISel/IRTranslator.h"
#include "llvm/CodeGen/GlobalISel/InstructionSelect.h"
#include "llvm/CodeGen/GlobalISel/Legalizer.h"
#include "llvm/CodeGen/GlobalISel/RegBankSelect.h"
#include "llvm/CodeGen/MIRParser/MIParser.h"
#include "llvm/CodeGen/MIRYamlMapping.h"
#include "llvm/CodeGen/MachineScheduler.h"
#include "llvm/CodeGen/MacroFusion.h"
#include "llvm/CodeGen/Passes.h"
#include "llvm/CodeGen/RegAllocRegistry.h"
#include "llvm/CodeGen/TargetLoweringObjectFileImpl.h"
#include "llvm/CodeGen/TargetPassConfig.h"
#include "llvm/InitializePasses.h"
#include "llvm/MC/TargetRegistry.h"
#include "llvm/Passes/PassBuilder.h"
#include "llvm/Target/TargetOptions.h"
#include "llvm/Transforms/Utils.h"
#include "llvm/Transforms/IPO.h"
#include "llvm/Transforms/Scalar.h"
#include "llvm/Transforms/Vectorize/LoadStoreVectorizer.h"
#include "llvm/Transforms/Vectorize/LoopIdiomVectorize.h"
#include "VortexBranchDivergence.h"
#include <cstdlib>
#include <optional>
using namespace llvm;

static cl::opt<bool> EnableRedundantCopyElimination(
    "riscv-enable-copyelim",
    cl::desc("Enable the redundant copy elimination pass"), cl::init(true),
    cl::Hidden);

// 0: Disable Vortex Branch Divergence
// 1: Enable Vortex Branch Divergence with only non-regional-only divergent branches structurized first
// 2: Enable Vortex Branch Divergence with all divergent branches structurized first
static cl::opt<int> VortexBranchDivergenceMode(
  "vortex-branch-divergence",
  cl::desc("Set Vortex Branch Divergence Mode"),
  cl::init(1));
int gVortexBranchDivergenceMode = 0;

// Volt divergence optimization level (ported from the Volt LLVM 18 branch).
// Each level enables everything below it:
//   1: basic transformations only (DivergenceTracker::isAlwaysUniform disabled)
//   2: + hardware-based always-uniform analysis (isAlwaysUniform)
//   3: + uniform annotations (UniformAnnotationPass at pipeline start)
//   4: + function-argument / cross-function divergence analysis
//      (VortexDivergenceAnalysis passes)
//   8: default (= 4..8, the pipeline of vortex_3.x without this option)
//   9: + reconstruction pass (VortexReconstructionPass)
// Level 5 of the Volt paper (zicond, e.g. ternary -> VX_CMOV) is the
// +zicond target feature and is not gated here.
// -vortex-branch-opt=<n> takes precedence; otherwise the environment variable
// VORTEX_DIVERGENCE_OPT_LEVEL is honored (compatibility with the Volt scripts).
// Values outside 1..9 fall back to 8.
static cl::opt<int> VortexBranchDivergenceOptLevel(
  "vortex-branch-opt",
  cl::desc("Set Vortex Branch Divergence Optimization Level (1-9, default 8; "
           "env VORTEX_DIVERGENCE_OPT_LEVEL)"),
  cl::init(8));
int gVortexBranchDivergenceOptLevel = 8;

static int getVortexBranchDivergenceOptLevel() {
  int Level = VortexBranchDivergenceOptLevel;
  if (VortexBranchDivergenceOptLevel.getNumOccurrences() == 0) {
    if (const char *Env = std::getenv("VORTEX_DIVERGENCE_OPT_LEVEL")) {
      char *End = nullptr;
      long V = std::strtol(Env, &End, 10);
      Level = (End != Env && *End == '\0') ? static_cast<int>(V) : 8;
    }
  }
  if (Level < 1 || Level > 9)
    Level = 8;
  return Level;
}

static cl::opt<int> VortexKernelSchedulerMode(
  "vortex-kernel-scheduler",
  cl::desc("Set Vortex Kernel Scheduler Mode"),
  cl::init(0));

// FIXME: Unify control over GlobalMerge.
static cl::opt<cl::boolOrDefault>
    EnableGlobalMerge("riscv-enable-global-merge", cl::Hidden,
                      cl::desc("Enable the global merge pass"));

static cl::opt<bool>
    EnableMachineCombiner("riscv-enable-machine-combiner",
                          cl::desc("Enable the machine combiner pass"),
                          cl::init(true), cl::Hidden);

static cl::opt<unsigned> RVVVectorBitsMaxOpt(
    "riscv-v-vector-bits-max",
    cl::desc("Assume V extension vector registers are at most this big, "
             "with zero meaning no maximum size is assumed."),
    cl::init(0), cl::Hidden);

static cl::opt<int> RVVVectorBitsMinOpt(
    "riscv-v-vector-bits-min",
    cl::desc("Assume V extension vector registers are at least this big, "
             "with zero meaning no minimum size is assumed. A value of -1 "
             "means use Zvl*b extension. This is primarily used to enable "
             "autovectorization with fixed width vectors."),
    cl::init(-1), cl::Hidden);

static cl::opt<bool> EnableRISCVCopyPropagation(
    "riscv-enable-copy-propagation",
    cl::desc("Enable the copy propagation with RISC-V copy instr"),
    cl::init(true), cl::Hidden);

static cl::opt<bool> EnableRISCVDeadRegisterElimination(
    "riscv-enable-dead-defs", cl::Hidden,
    cl::desc("Enable the pass that removes dead"
             " definitons and replaces stores to"
             " them with stores to x0"),
    cl::init(true));

static cl::opt<bool> VortexDefaultTune(
    "riscv-vortex-default-tune", cl::Hidden,
    cl::desc("Tune for the Vortex core when the Vortex extensions and "
             "register windows are on and no CPU or tuning is named"),
    cl::init(true));

static cl::opt<bool>
    EnableSinkFold("riscv-enable-sink-fold",
                   cl::desc("Enable sinking and folding of instruction copies"),
                   cl::init(true), cl::Hidden);

static cl::opt<bool>
    EnableLoopDataPrefetch("riscv-enable-loop-data-prefetch", cl::Hidden,
                           cl::desc("Enable the loop data prefetch pass"),
                           cl::init(true));

static cl::opt<bool> EnableMISchedLoadStoreClustering(
    "riscv-misched-load-store-clustering", cl::Hidden,
    cl::desc("Enable load and store clustering in the machine scheduler"),
    cl::init(true));

static cl::opt<bool> EnablePostMISchedLoadStoreClustering(
    "riscv-postmisched-load-store-clustering", cl::Hidden,
    cl::desc("Enable PostRA load and store clustering in the machine scheduler"),
    cl::init(true));

// Straight-line code computes each address as base + (index + constant) or
// base + (index + 1) * stride. Instruction selection folds such a constant into
// the memory access only where its add has one use, so code that shares an
// index between several accesses keeps one pointer live per access. With
// register windows each extra live pointer pushes the working set past x31.
static cl::opt<bool> VortexAddrCleanup(
    "riscv-vortex-addr-cleanup", cl::Hidden, cl::init(true),
    cl::desc("Vortex: with register windows, split constant offsets out of "
             "address computations and strength-reduce straight-line address "
             "arithmetic before instruction selection"));

static cl::opt<bool>
    EnableVLOptimizer("riscv-enable-vl-optimizer",
                      cl::desc("Enable the RISC-V VL Optimizer pass"),
                      cl::init(true), cl::Hidden);

static cl::opt<bool> DisableVectorMaskMutation(
    "riscv-disable-vector-mask-mutation",
    cl::desc("Disable the vector mask scheduling mutation"), cl::init(false),
    cl::Hidden);

static cl::opt<bool>
    EnableMachinePipeliner("riscv-enable-pipeliner",
                           cl::desc("Enable Machine Pipeliner for RISC-V"),
                           cl::init(false), cl::Hidden);

extern "C" LLVM_EXTERNAL_VISIBILITY void LLVMInitializeRISCVTarget() {
  RegisterTargetMachine<RISCVTargetMachine> X(getTheRISCV32Target());
  RegisterTargetMachine<RISCVTargetMachine> Y(getTheRISCV64Target());
  auto *PR = PassRegistry::getPassRegistry();
  initializeGlobalISel(*PR);
  initializeRISCVO0PreLegalizerCombinerPass(*PR);
  initializeRISCVPreLegalizerCombinerPass(*PR);
  initializeRISCVPostLegalizerCombinerPass(*PR);
  initializeKCFIPass(*PR);
  if (VortexBranchDivergenceMode != 0) {
    initializeVortexDivergenceAnalysis0Pass(*PR);
    initializeVortexBranchDivergence0Pass(*PR);
    initializeVortexReconstructionPass(*PR);
    initializeVortexBranchDivergence1Pass(*PR);
    initializeVortexDivergenceAnalysis1Pass(*PR);
    initializeVortexBranchDivergence2Pass(*PR);
  }
  if (VortexKernelSchedulerMode != 0) {
    initializeVortexIntrinsicFuncLoweringPass(*PR);
  }
  initializeRISCVDeadRegisterDefinitionsPass(*PR);
  initializeRISCVMakeCompressibleOptPass(*PR);
  initializeRISCVVortexRegWindowPass(*PR);
  initializeRISCVVortexBankReassignPass(*PR);
  initializeRISCVVortexDeadDefReassignPass(*PR);
  initializeRISCVVortexWindowRecolorPass(*PR);
  initializeRISCVVortexRegGroupsPass(*PR);
  initializeRISCVVortexRVCAlignPass(*PR);
  initializeRISCVGatherScatterLoweringPass(*PR);
  initializeRISCVCodeGenPreparePass(*PR);
  initializeRISCVVortexKEntryPass(*PR);
  initializeRISCVVortexLaunchCountsPass(*PR);
  initializeRISCVVortexWideLoadSplitPass(*PR);
  initializeRISCVPostRAExpandPseudoPass(*PR);
  initializeRISCVMergeBaseOffsetOptPass(*PR);
  initializeRISCVOptWInstrsPass(*PR);
  initializeRISCVPreRAExpandPseudoPass(*PR);
  initializeRISCVExpandPseudoPass(*PR);
  initializeRISCVVectorPeepholePass(*PR);
  initializeRISCVVLOptimizerPass(*PR);
  initializeRISCVInsertVSETVLIPass(*PR);
  initializeRISCVInsertReadWriteCSRPass(*PR);
  initializeRISCVInsertWriteVXRMPass(*PR);
  initializeRISCVDAGToDAGISelLegacyPass(*PR);
  initializeRISCVMoveMergePass(*PR);
  initializeRISCVPushPopOptPass(*PR);
}

static StringRef computeDataLayout(const Triple &TT,
                                   const TargetOptions &Options) {
  StringRef ABIName = Options.MCOptions.getABIName();
  if (TT.isArch64Bit()) {
    if (ABIName == "lp64e")
      return "e-m:e-p:64:64-i64:64-i128:128-n32:64-S64";

    return "e-m:e-p:64:64-i64:64-i128:128-n32:64-S128";
  }
  assert(TT.isArch32Bit() && "only RV32 and RV64 are currently supported");

  if (ABIName == "ilp32e")
    return "e-m:e-p:32:32-i64:64-n32-S32";

  return "e-m:e-p:32:32-i64:64-n32-S128";
}

static Reloc::Model getEffectiveRelocModel(const Triple &TT,
                                           std::optional<Reloc::Model> RM) {
  return RM.value_or(Reloc::Static);
}

// Whether CPU and FS make an XVortex subtarget, with the features they imply
// (+xvortextcu implies +xvortex).
static bool hasXVortex(const Target &T, const Triple &TT, StringRef CPU,
                       StringRef FS) {
  std::unique_ptr<MCSubtargetInfo> STI(
      T.createMCSubtargetInfo(TT.str(), CPU, FS));
  return STI && STI->hasFeature(RISCV::FeatureVendorXVortex);
}

// Whether CPU and FS make an XVortex subtarget with compressed instructions.
static bool hasXVortexRVC(const Target &T, const Triple &TT, StringRef CPU,
                          StringRef FS) {
  std::unique_ptr<MCSubtargetInfo> STI(
      T.createMCSubtargetInfo(TT.str(), CPU, FS));
  return STI && STI->hasFeature(RISCV::FeatureVendorXVortex) &&
         (STI->hasFeature(RISCV::FeatureStdExtC) ||
          STI->hasFeature(RISCV::FeatureStdExtZca));
}

bool RISCVTargetMachine::hasXVortex(StringRef CPU, StringRef FS) const {
  auto [It, New] = XVortexMap.try_emplace((CPU + "," + FS).str());
  if (New)
    It->second = ::hasXVortex(getTarget(), getTargetTriple(), CPU, FS);
  return It->second;
}

// Register windows are placed by the compiler, so the linker may rewrite window
// code only where that keeps every register and every fetch slot the compiler
// planned:
// - A call is relaxed (auipc + jalr to jal): calls run with the windows at 0,
//   and the window placement counts a call as the jal it becomes.
// - Nothing else is (the object streamer marks no other relocation
//   relaxable): the hi/lo, PC-relative and TP-relative forms move gp or tp
//   into a field whose window may be nonzero, or delete an instruction a
//   vx_rpfx names.
// - With compressed instructions nothing is relaxed: a call may become a
//   2-byte c.jal and misalign the 32-bit instructions after it.
// The features of each function are handled by its subtarget (RISCVSubtarget
// drops the relax feature there); the TargetMachine's own features drop it
// too, for what is emitted outside functions.
static std::string vortexFeatures(bool XVortexRVC, StringRef FS) {
  if (!XVortexRVC || RISCV::getVortexMaxRegs() <= 32)
    return FS.str();
  return FS.empty() ? std::string("-relax") : (FS + ",-relax").str();
}

static cl::opt<bool> VortexIPRA(
    "riscv-vortex-ipra", cl::Hidden, cl::init(true),
    cl::desc("With Vortex register windows, allocate registers across calls "
             "within the module (interprocedural register allocation)"));

// x32 and up are caller-saved, so with windows every value live across a call
// to a device function is spilled or squeezed into s0-s11, however many
// registers the callee leaves alone. A callee compiled earlier in the module
// clobbers only the registers it uses; interprocedural register allocation
// gives its calls that clobber mask, so the caller keeps such values in the
// registers above.
bool RISCVTargetMachine::useIPRA() const {
  return VortexIPRA && XVortex && RISCV::getVortexMaxRegs() > 32;
}

// A Vortex kernel with register windows, built without a named CPU or tuning,
// is tuned for the Vortex core of its XLEN, so the scheduler sees its
// latencies; generic tuning has no scheduling model. Without windows the
// in-order model still costs spills on some kernels (sgemmx +31% on SimX),
// so 32-register code keeps generic tuning unless it names the Vortex core.
static std::string vortexTuneCPU(const Triple &TT, StringRef TuneCPU,
                                 bool Named, bool XVortex) {
  if (Named || !VortexDefaultTune || !XVortex ||
      RISCV::getVortexMaxRegs() <= 32)
    return TuneCPU.str();
  if (!TuneCPU.empty() && TuneCPU != "generic" && TuneCPU != "generic-rv32" &&
      TuneCPU != "generic-rv64")
    return TuneCPU.str();
  return TT.isArch64Bit() ? "vortex-rv64" : "vortex-rv32";
}

RISCVTargetMachine::RISCVTargetMachine(const Target &T, const Triple &TT,
                                       StringRef CPU, StringRef FS,
                                       const TargetOptions &Options,
                                       std::optional<Reloc::Model> RM,
                                       std::optional<CodeModel::Model> CM,
                                       CodeGenOptLevel OL, bool JIT)
    : CodeGenTargetMachineImpl(T, computeDataLayout(TT, Options), TT, CPU,
                               vortexFeatures(hasXVortexRVC(T, TT, CPU, FS), FS),
                               Options, getEffectiveRelocModel(TT, RM),
                               getEffectiveCodeModel(CM, CodeModel::Small), OL),
      TLOF(std::make_unique<RISCVELFTargetObjectFile>()) {
  initAsmInfo();
  XVortex = hasXVortex(CPU, FS);

  // RISC-V supports the MachineOutliner.
  setMachineOutliner(true);
  setSupportsDefaultOutlining(true);

  if (is_contained(split(FS, ','), "+xvortex") &&
      VortexBranchDivergenceMode != 0) {
    gVortexBranchDivergenceMode = VortexBranchDivergenceMode;
    gVortexBranchDivergenceOptLevel = getVortexBranchDivergenceOptLevel();
    setRequiresStructuredCFG(true);
  }

  if (TT.isOSFuchsia() && !TT.isArch64Bit())
    report_fatal_error("Fuchsia is only supported for 64-bit");

  setCFIFixup(true);
}

const RISCVSubtarget *
RISCVTargetMachine::getSubtargetImpl(const Function &F) const {
  Attribute CPUAttr = F.getFnAttribute("target-cpu");
  Attribute TuneAttr = F.getFnAttribute("tune-cpu");
  Attribute FSAttr = F.getFnAttribute("target-features");

  std::string CPU =
      CPUAttr.isValid() ? CPUAttr.getValueAsString().str() : TargetCPU;
  std::string FS =
      FSAttr.isValid() ? FSAttr.getValueAsString().str() : TargetFS;
  std::string TuneCPU = vortexTuneCPU(
      TargetTriple, TuneAttr.isValid() ? TuneAttr.getValueAsString() : CPU,
      TuneAttr.isValid(), hasXVortex(CPU, FS));

  unsigned RVVBitsMin = RVVVectorBitsMinOpt;
  unsigned RVVBitsMax = RVVVectorBitsMaxOpt;

  Attribute VScaleRangeAttr = F.getFnAttribute(Attribute::VScaleRange);
  if (VScaleRangeAttr.isValid()) {
    if (!RVVVectorBitsMinOpt.getNumOccurrences())
      RVVBitsMin = VScaleRangeAttr.getVScaleRangeMin() * RISCV::RVVBitsPerBlock;
    std::optional<unsigned> VScaleMax = VScaleRangeAttr.getVScaleRangeMax();
    if (VScaleMax.has_value() && !RVVVectorBitsMaxOpt.getNumOccurrences())
      RVVBitsMax = *VScaleMax * RISCV::RVVBitsPerBlock;
  }

  if (RVVBitsMin != -1U) {
    // FIXME: Change to >= 32 when VLEN = 32 is supported.
    assert((RVVBitsMin == 0 || (RVVBitsMin >= 64 && RVVBitsMin <= 65536 &&
                                isPowerOf2_32(RVVBitsMin))) &&
           "V or Zve* extension requires vector length to be in the range of "
           "64 to 65536 and a power 2!");
    assert((RVVBitsMax >= RVVBitsMin || RVVBitsMax == 0) &&
           "Minimum V extension vector length should not be larger than its "
           "maximum!");
  }
  assert((RVVBitsMax == 0 || (RVVBitsMax >= 64 && RVVBitsMax <= 65536 &&
                              isPowerOf2_32(RVVBitsMax))) &&
         "V or Zve* extension requires vector length to be in the range of "
         "64 to 65536 and a power 2!");

  if (RVVBitsMin != -1U) {
    if (RVVBitsMax != 0) {
      RVVBitsMin = std::min(RVVBitsMin, RVVBitsMax);
      RVVBitsMax = std::max(RVVBitsMin, RVVBitsMax);
    }

    RVVBitsMin = llvm::bit_floor(
        (RVVBitsMin < 64 || RVVBitsMin > 65536) ? 0 : RVVBitsMin);
  }
  RVVBitsMax =
      llvm::bit_floor((RVVBitsMax < 64 || RVVBitsMax > 65536) ? 0 : RVVBitsMax);

  SmallString<512> Key;
  raw_svector_ostream(Key) << "RVVMin" << RVVBitsMin << "RVVMax" << RVVBitsMax
                           << CPU << TuneCPU << FS;
  auto &I = SubtargetMap[Key];
  if (!I) {
    // This needs to be done before we create a new subtarget since any
    // creation will depend on the TM and the code generation flags on the
    // function that reside in TargetOptions.
    resetTargetOptions(F);
    auto ABIName = Options.MCOptions.getABIName();
    if (const MDString *ModuleTargetABI = dyn_cast_or_null<MDString>(
            F.getParent()->getModuleFlag("target-abi"))) {
      auto TargetABI = RISCVABI::getTargetABI(ABIName);
      if (TargetABI != RISCVABI::ABI_Unknown &&
          ModuleTargetABI->getString() != ABIName) {
        report_fatal_error("-target-abi option != target-abi module flag: " + ModuleTargetABI->getString() + " vs " + ABIName);
      }
      ABIName = ModuleTargetABI->getString();
    }
    I = std::make_unique<RISCVSubtarget>(
        TargetTriple, CPU, TuneCPU, FS, ABIName, RVVBitsMin, RVVBitsMax, *this);
  }
  return I.get();
}

MachineFunctionInfo *RISCVTargetMachine::createMachineFunctionInfo(
    BumpPtrAllocator &Allocator, const Function &F,
    const TargetSubtargetInfo *STI) const {
  return RISCVMachineFunctionInfo::create<RISCVMachineFunctionInfo>(
      Allocator, F, static_cast<const RISCVSubtarget *>(STI));
}

TargetTransformInfo
RISCVTargetMachine::getTargetTransformInfo(const Function &F) const {
  return TargetTransformInfo(RISCVTTIImpl(this, F));
}

// A RISC-V hart has a single byte-addressable address space of 2^XLEN bytes
// for all memory accesses, so it is reasonable to assume that an
// implementation has no-op address space casts. If an implementation makes a
// change to this, they can override it here.
bool RISCVTargetMachine::isNoopAddrSpaceCast(unsigned SrcAS,
                                             unsigned DstAS) const {
  return true;
}

namespace {

class RVVRegisterRegAlloc : public RegisterRegAllocBase<RVVRegisterRegAlloc> {
public:
  RVVRegisterRegAlloc(const char *N, const char *D, FunctionPassCtor C)
      : RegisterRegAllocBase(N, D, C) {}
};

static bool onlyAllocateRVVReg(const TargetRegisterInfo &TRI,
                               const MachineRegisterInfo &MRI,
                               const Register Reg) {
  const TargetRegisterClass *RC = MRI.getRegClass(Reg);
  return RISCVRegisterInfo::isRVVRegClass(RC);
}

static FunctionPass *useDefaultRegisterAllocator() { return nullptr; }

static llvm::once_flag InitializeDefaultRVVRegisterAllocatorFlag;

/// -riscv-rvv-regalloc=<fast|basic|greedy> command line option.
/// This option could designate the rvv register allocator only.
/// For example: -riscv-rvv-regalloc=basic
static cl::opt<RVVRegisterRegAlloc::FunctionPassCtor, false,
               RegisterPassParser<RVVRegisterRegAlloc>>
    RVVRegAlloc("riscv-rvv-regalloc", cl::Hidden,
                cl::init(&useDefaultRegisterAllocator),
                cl::desc("Register allocator to use for RVV register."));

static void initializeDefaultRVVRegisterAllocatorOnce() {
  RegisterRegAlloc::FunctionPassCtor Ctor = RVVRegisterRegAlloc::getDefault();

  if (!Ctor) {
    Ctor = RVVRegAlloc;
    RVVRegisterRegAlloc::setDefault(RVVRegAlloc);
  }
}

static FunctionPass *createBasicRVVRegisterAllocator() {
  return createBasicRegisterAllocator(onlyAllocateRVVReg);
}

static FunctionPass *createGreedyRVVRegisterAllocator() {
  return createGreedyRegisterAllocator(onlyAllocateRVVReg);
}

static FunctionPass *createFastRVVRegisterAllocator() {
  return createFastRegisterAllocator(onlyAllocateRVVReg, false);
}

static RVVRegisterRegAlloc basicRegAllocRVVReg("basic",
                                               "basic register allocator",
                                               createBasicRVVRegisterAllocator);
static RVVRegisterRegAlloc
    greedyRegAllocRVVReg("greedy", "greedy register allocator",
                         createGreedyRVVRegisterAllocator);

static RVVRegisterRegAlloc fastRegAllocRVVReg("fast", "fast register allocator",
                                              createFastRVVRegisterAllocator);

class RISCVPassConfig : public TargetPassConfig {
public:
  RISCVPassConfig(RISCVTargetMachine &TM, PassManagerBase &PM)
      : TargetPassConfig(TM, PM) {
    if (TM.getOptLevel() != CodeGenOptLevel::None) {
      substitutePass(&PostRASchedulerID, &PostMachineSchedulerID);
      // On the scheduled code, which fixes the pressure the allocator sees.
      // A no-op in functions without the wide accesses.
      insertPass(&MachineSchedulerID, &RISCVVortexWideLoadSplitID);
    }
    setEnableSinkAndFold(EnableSinkFold);
    EnableLoopTermFold = true;
  }

  RISCVTargetMachine &getRISCVTargetMachine() const {
    return getTM<RISCVTargetMachine>();
  }

  ScheduleDAGInstrs *
  createMachineScheduler(MachineSchedContext *C) const override {
    ScheduleDAGMILive *DAG = nullptr;
    if (RISCV::useVortexWindowSched(C->MF->getSubtarget()))
      DAG = createVortexWindowSchedLive(C);
    else if (C->MF->getSubtarget<RISCVSubtarget>().hasVendorXVortex() &&
             C->MF->getSubtarget().getSchedModel().hasInstrSchedModel())
      DAG = createVortexSchedLive(C);
    if (EnableMISchedLoadStoreClustering) {
      DAG = DAG ? DAG : createGenericSchedLive(C);
      DAG->addMutation(createLoadClusterDAGMutation(
          DAG->TII, DAG->TRI, /*ReorderWhileClustering=*/true));
      DAG->addMutation(createStoreClusterDAGMutation(
          DAG->TII, DAG->TRI, /*ReorderWhileClustering=*/true));
    }

    const RISCVSubtarget &ST = C->MF->getSubtarget<RISCVSubtarget>();
    if (!DisableVectorMaskMutation && ST.hasVInstructions()) {
      DAG = DAG ? DAG : createGenericSchedLive(C);
      DAG->addMutation(createRISCVVectorMaskDAGMutation(DAG->TRI));
    }
    return DAG;
  }

  ScheduleDAGInstrs *
  createPostMachineScheduler(MachineSchedContext *C) const override {
    ScheduleDAGMI *DAG = nullptr;
    if (EnablePostMISchedLoadStoreClustering) {
      DAG = createGenericSchedPostRA(C);
      DAG->addMutation(createLoadClusterDAGMutation(
          DAG->TII, DAG->TRI, /*ReorderWhileClustering=*/true));
      DAG->addMutation(createStoreClusterDAGMutation(
          DAG->TII, DAG->TRI, /*ReorderWhileClustering=*/true));
    }

    return DAG;
  }
  
  void addIRPasses() override;
  void addVortexAddressCleanupPasses();
  bool addPreISel() override;
  void addCodeGenPrepare() override;
  bool addInstSelector() override;
  bool addIRTranslator() override;
  void addPreLegalizeMachineIR() override;
  bool addLegalizeMachineIR() override;
  void addPreRegBankSelect() override;
  bool addRegBankSelect() override;
  bool addGlobalInstructionSelect() override;
  void addPreEmitPass() override;
  void addPreEmitPass2() override;
  void addPreSched2() override;
  void addMachineSSAOptimization() override;
  FunctionPass *createRVVRegAllocPass(bool Optimized);
  bool addRegAssignAndRewriteFast() override;
  bool addRegAssignAndRewriteOptimized() override;
  void addPreRegAlloc() override;
  void addPostRegAlloc() override;
  bool addPreRewrite() override;
  void addFastRegAlloc() override;

  std::unique_ptr<CSEConfigBase> getCSEConfig() const override;
};
} // namespace

TargetPassConfig *RISCVTargetMachine::createPassConfig(PassManagerBase &PM) {
  return new RISCVPassConfig(*this, PM);
}

std::unique_ptr<CSEConfigBase> RISCVPassConfig::getCSEConfig() const {
  return getStandardCSEConfigForOpt(TM->getOptLevel());
}

FunctionPass *RISCVPassConfig::createRVVRegAllocPass(bool Optimized) {
  // Initialize the global default.
  llvm::call_once(InitializeDefaultRVVRegisterAllocatorFlag,
                  initializeDefaultRVVRegisterAllocatorOnce);

  RegisterRegAlloc::FunctionPassCtor Ctor = RVVRegisterRegAlloc::getDefault();
  if (Ctor != useDefaultRegisterAllocator)
    return Ctor();

  if (Optimized)
    return createGreedyRVVRegisterAllocator();

  return createFastRVVRegisterAllocator();
}

bool RISCVPassConfig::addRegAssignAndRewriteFast() {
  addPass(createRVVRegAllocPass(false));
  addPass(createRISCVInsertVSETVLIPass());
  if (TM->getOptLevel() != CodeGenOptLevel::None &&
      EnableRISCVDeadRegisterElimination)
    addPass(createRISCVDeadRegisterDefinitionsPass());
  return TargetPassConfig::addRegAssignAndRewriteFast();
}

bool RISCVPassConfig::addRegAssignAndRewriteOptimized() {
  addPass(createRVVRegAllocPass(true));
  addPass(createVirtRegRewriter(false));
  addPass(createRISCVInsertVSETVLIPass());
  if (TM->getOptLevel() != CodeGenOptLevel::None &&
      EnableRISCVDeadRegisterElimination)
    addPass(createRISCVDeadRegisterDefinitionsPass());
  return TargetPassConfig::addRegAssignAndRewriteOptimized();
}

/// Shares the address arithmetic of straight-line code: split constant
/// offsets out of GEP indices, rewrite (b + c) * s as b * s + c * s, then
/// remove the common subexpressions this exposes. The passes and their order
/// are those of AMDGPUPassConfig::addStraightLineScalarOptimizationPasses.
void RISCVPassConfig::addVortexAddressCleanupPasses() {
  addPass(createSeparateConstOffsetFromGEPPass());
  addPass(createStraightLineStrengthReducePass());
  addPass(createEarlyCSEPass());
  addPass(createNaryReassociatePass());
  addPass(createEarlyCSEPass());
}

void RISCVPassConfig::addIRPasses() {
  addPass(createAtomicExpandLegacyPass());
  addPass(createRISCVZacasABIFixPass());
  addPass(createRISCVVortexKEntryPass());
  if (getOptLevel() != CodeGenOptLevel::None && RISCV::useVortexLaunchCounts())
    addPass(createRISCVVortexLaunchCountsPass());

  if (getOptLevel() != CodeGenOptLevel::None) {
    // Merge word-aligned float loads and stores into the v2f32/v4f32
    // accesses that select vx_flw.d/.q and vx_fsw.d/.q; the TTI keeps every
    // other access scalar. XVortex may come from function attributes only,
    // so the vectorizer runs on the functions whose subtarget merges.
    const RISCVTargetMachine &TM = getTM<RISCVTargetMachine>();
    addPass(createLoadStoreVectorizerPass([&TM](const Function &F) {
      return TM.getSubtarget<RISCVSubtarget>(F).useVortexWideMerging();
    }));
  }

  if (getOptLevel() != CodeGenOptLevel::None) {
    if (EnableLoopDataPrefetch)
      addPass(createLoopDataPrefetchPass());

    addPass(createRISCVGatherScatterLoweringPass());
    addPass(createInterleavedAccessPass());
    addPass(createRISCVCodeGenPreparePass());

    // Before loop strength reduction, which TargetPassConfig adds. The
    // register count is a global option, like the windows themselves.
    if (VortexAddrCleanup && RISCV::getVortexMaxRegs() > 32)
      addVortexAddressCleanupPasses();
  }

  TargetPassConfig::addIRPasses();
}

bool RISCVPassConfig::addPreISel() {
  if (TM->getOptLevel() != CodeGenOptLevel::None) {
    // Add a barrier before instruction selection so that we will not get
    // deleted block address after enabling default outlining. See D99707 for
    // more details.
    addPass(createBarrierNoopPass());
  }

  if ((TM->getOptLevel() != CodeGenOptLevel::None &&
       EnableGlobalMerge == cl::BOU_UNSET) ||
      EnableGlobalMerge == cl::BOU_TRUE) {
    // FIXME: Like AArch64, we disable extern global merging by default due to
    // concerns it might regress some workloads. Unlike AArch64, we don't
    // currently support enabling the pass in an "OnlyOptimizeForSize" mode.
    // Investigating and addressing both items are TODO.
    addPass(createGlobalMergePass(TM, /* MaxOffset */ 2047,
                                  /* OnlyOptimizeForSize */ false,
                                  /* MergeExternalByDefault */ true));
  }
  if (gVortexBranchDivergenceMode != 0) {
    // The divergence passes only split on conditional branches, so no switch
    // may reach them; SimplifyCFG folds if/else-if chains into switches and
    // therefore has to run before LowerSwitch, not after it.
    addPass(createCFGSimplificationPass());
    addPass(createLowerSwitchPass());
    addPass(createLoopSimplifyPass());
    if (gVortexBranchDivergenceOptLevel >= 9) {
      addPass(createVortexReconstructionPass());
      // Clean up after cloning; SimplifyCFG may form switches again, so lower
      // them before the divergence passes (see above).
      addPass(createCFGSimplificationPass());
      addPass(createLowerSwitchPass());
      addPass(createLoopSimplifyPass());
    }
    addPass(createUnifyLoopExitsPass());
    if (gVortexBranchDivergenceOptLevel >= 4)
      addPass(createVortexDivergenceAnalysis0Pass());
    addPass(createVortexBranchDivergence0Pass());
    addPass(createStructurizeCFGPass(true, (gVortexBranchDivergenceMode == 1)));
    if (gVortexBranchDivergenceOptLevel >= 4)
      addPass(createVortexDivergenceAnalysis0Pass());
    addPass(createVortexBranchDivergence1Pass(gVortexBranchDivergenceMode));
    if (gVortexBranchDivergenceOptLevel >= 4)
      addPass(createVortexDivergenceAnalysis1Pass());
  }
  if (VortexKernelSchedulerMode != 0) {
    addPass(createVortexIntrinsicFuncLoweringPass());
  }
  return false;
}

void RISCVPassConfig::addCodeGenPrepare() {
  if (getOptLevel() != CodeGenOptLevel::None)
    addPass(createTypePromotionLegacyPass());
  TargetPassConfig::addCodeGenPrepare();
}

bool RISCVPassConfig::addInstSelector() {
  addPass(createRISCVISelDag(getRISCVTargetMachine(), getOptLevel()));

  return false;
}

bool RISCVPassConfig::addIRTranslator() {
  addPass(new IRTranslator(getOptLevel()));
  return false;
}

void RISCVPassConfig::addPreLegalizeMachineIR() {
  if (getOptLevel() == CodeGenOptLevel::None) {
    addPass(createRISCVO0PreLegalizerCombiner());
  } else {
    addPass(createRISCVPreLegalizerCombiner());
  }
}

bool RISCVPassConfig::addLegalizeMachineIR() {
  addPass(new Legalizer());
  return false;
}

void RISCVPassConfig::addPreRegBankSelect() {
  if (getOptLevel() != CodeGenOptLevel::None)
    addPass(createRISCVPostLegalizerCombiner());
}

bool RISCVPassConfig::addRegBankSelect() {
  addPass(new RegBankSelect());
  return false;
}

bool RISCVPassConfig::addGlobalInstructionSelect() {
  addPass(new InstructionSelect(getOptLevel()));
  return false;
}

void RISCVPassConfig::addPreSched2() {
  addPass(createRISCVPostRAExpandPseudoPass());

  // Emit KCFI checks for indirect calls.
  addPass(createKCFIPass());
}

void RISCVPassConfig::addPreEmitPass() {
  // Loop exits back to vx_pred[_n] and a branch (VortexBranchDivergence2).
  if (gVortexBranchDivergenceMode != 0)
    addPass(createVortexBranchDivergence2Pass(2));
  // TODO: It would potentially be better to schedule copy propagation after
  // expanding pseudos (in addPreEmitPass2). However, performing copy
  // propagation after the machine outliner (which runs after addPreEmitPass)
  // currently leads to incorrect code-gen, where copies to registers within
  // outlined functions are removed erroneously.
  if (TM->getOptLevel() >= CodeGenOptLevel::Default &&
      EnableRISCVCopyPropagation)
    addPass(createMachineCopyPropagationPass(true));
  addPass(&BranchRelaxationPassID);
  addPass(createRISCVMakeCompressibleOptPass());
}

void RISCVPassConfig::addPreEmitPass2() {
  if (TM->getOptLevel() != CodeGenOptLevel::None) {
    addPass(createRISCVMoveMergePass());
    // Schedule PushPop Optimization before expansion of Pseudo instruction,
    // ensuring return instruction is detected correctly.
    addPass(createRISCVPushPopOptimizationPass());
  }
  addPass(createRISCVIndirectBranchTrackingPass());
  addPass(createRISCVExpandPseudoPass());

  // Schedule the expansion of AMOs at the last possible moment, avoiding the
  // possibility for other passes to break the requirements for forward
  // progress in the LR/SC block.
  addPass(createRISCVExpandAtomicPseudoPass());

  // KCFI indirect call checks are lowered to a bundle.
  addPass(createUnpackMachineBundles([&](const MachineFunction &MF) {
    return MF.getFunction().getParent()->getModuleFlag("kcfi");
  }));

  if (gVortexBranchDivergenceMode != 0) {
    addPass(createVortexBranchDivergence2Pass(1));
  }

  // Register windows go in last, once every register operand is final; the
  // inserted vx_rwin can push branches out of range, so relax again.
  // The check replays the windows after that last relaxation, so an
  // instruction inserted without its windows fails the build instead of
  // running with the wrong registers.
  // In compressed code, the alignment pass then chooses which instructions
  // keep 32 bits, before that relaxation so that it sees the final sizes.
  bool Windows = RISCV::getVortexMaxRegs() > 32;
  if (Windows)
    addPass(createRISCVVortexRegWindowPass());
  if (RISCV::mayAlignVortexRVC())
    addPass(createRISCVVortexRVCAlignPass());
  // This relaxation runs after TargetPassConfig collected the registers the
  // function clobbers for interprocedural register allocation; the registers
  // an indirect jump it inserts may scavenge are reported up front
  // (RISCVRegisterInfo::getIntraCallClobberedRegs).
  if (Windows || RISCV::mayAlignVortexRVC())
    addPass(&BranchRelaxationPassID);
  if (Windows)
    addPass(createRISCVVortexRegWindowPass(/*CheckOnly=*/true));
}

void RISCVPassConfig::addMachineSSAOptimization() {
  addPass(createRISCVVortexRegGroupsPass());
  addPass(createRISCVVectorPeepholePass());

  TargetPassConfig::addMachineSSAOptimization();

  if (EnableMachineCombiner)
    addPass(&MachineCombinerID);

  if (TM->getTargetTriple().isRISCV64()) {
    addPass(createRISCVOptWInstrsPass());
  }
}

void RISCVPassConfig::addPreRegAlloc() {
  addPass(createRISCVPreRAExpandPseudoPass());
  if (TM->getOptLevel() != CodeGenOptLevel::None) {
    addPass(createRISCVMergeBaseOffsetOptPass());
    if (EnableVLOptimizer)
      addPass(createRISCVVLOptimizerPass());
  }

  addPass(createRISCVInsertReadWriteCSRPass());
  addPass(createRISCVInsertWriteVXRMPass());
  addPass(createRISCVLandingPadSetupPass());

  if (TM->getOptLevel() != CodeGenOptLevel::None && EnableMachinePipeliner)
    addPass(&MachinePipelinerID);

  if (gVortexBranchDivergenceMode != 0) {
    addPass(createVortexBranchDivergence2Pass(0));
  }
}

void RISCVPassConfig::addFastRegAlloc() {
  addPass(&InitUndefID);
  TargetPassConfig::addFastRegAlloc();
}

bool RISCVPassConfig::addPreRewrite() {
  if (TM->getOptLevel() == CodeGenOptLevel::None)
    return false;
  // Windows first: a window write costs more than a bank conflict, and the
  // recoloring keeps each value's bank while the bank reassignment keeps its
  // window.
  addPass(createRISCVVortexWindowRecolorPass());
  addPass(createRISCVVortexBankReassignPass());
  // Last: a dead value has no reads, so its move leaves the windows and banks
  // of the passes above as they are.
  addPass(createRISCVVortexDeadDefReassignPass());
  return true;
}

void RISCVPassConfig::addPostRegAlloc() {
  if (TM->getOptLevel() != CodeGenOptLevel::None &&
      EnableRedundantCopyElimination)
    addPass(createRISCVRedundantCopyEliminationPass());
}

void RISCVTargetMachine::registerPassBuilderCallbacks(PassBuilder &PB) {
  PB.registerLateLoopOptimizationsEPCallback([=](LoopPassManager &LPM,
                                                 OptimizationLevel Level) {
    LPM.addPass(LoopIdiomVectorizePass(LoopIdiomVectorizeStyle::Predicated));
  });

  if (gVortexBranchDivergenceMode != 0 &&
      gVortexBranchDivergenceOptLevel >= 3) {
    PB.registerPipelineStartEPCallback(
      [this](ModulePassManager &PM, OptimizationLevel Level) {
        FunctionPassManager FPM;
        FPM.addPass(vortex::UniformAnnotationPass());
        PM.addPass(createModuleToFunctionPassAdaptor(std::move(FPM)));
      });
  }
}

yaml::MachineFunctionInfo *
RISCVTargetMachine::createDefaultFuncInfoYAML() const {
  return new yaml::RISCVMachineFunctionInfo();
}

yaml::MachineFunctionInfo *
RISCVTargetMachine::convertFuncInfoToYAML(const MachineFunction &MF) const {
  const auto *MFI = MF.getInfo<RISCVMachineFunctionInfo>();
  return new yaml::RISCVMachineFunctionInfo(*MFI);
}

bool RISCVTargetMachine::parseMachineFunctionInfo(
    const yaml::MachineFunctionInfo &MFI, PerFunctionMIParsingState &PFS,
    SMDiagnostic &Error, SMRange &SourceRange) const {
  const auto &YamlMFI =
      static_cast<const yaml::RISCVMachineFunctionInfo &>(MFI);
  PFS.MF.getInfo<RISCVMachineFunctionInfo>()->initializeBaseYamlFields(YamlMFI);
  return false;
}
