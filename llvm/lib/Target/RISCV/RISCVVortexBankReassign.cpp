//===-- RISCVVortexBankReassign.cpp - Reassign registers across banks -----===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// The Vortex register file is split into banks by the low bits of the register
// number, and the operand collector reads one source operand per bank per
// cycle: every extra source in an already used bank costs a cycle. The
// allocation hints steer each value to a bank as it is assigned, but they only
// see the operands assigned before it. Once every value has a register, this
// pass revisits the instructions that still read two sources from one bank,
// hottest first, and moves one of their virtual registers to a register of
// another bank, either free or held by a single value that can take the first
// one's register in exchange, when that lowers the frequency-weighted conflict
// count over every instruction the values touch (a copy that stops being an
// identity counts against the move). It only moves a value within its
// 32-register block, so no window prefix is added, and never into a
// callee-saved register that nothing uses yet.
//
// The spiller's clean-up after allocation shrinks and erases intervals without
// updating the live register matrix, so the pass finds the values that hold a
// register from its own index of the assignment instead of the matrix's unions.
//
//===----------------------------------------------------------------------===//

#include "RISCV.h"
#include "RISCVRegisterInfo.h"
#include "RISCVSubtarget.h"
#include "llvm/ADT/SmallPtrSet.h"
#include "llvm/ADT/Statistic.h"
#include "llvm/CodeGen/LiveIntervals.h"
#include "llvm/CodeGen/LiveRegMatrix.h"
#include "llvm/CodeGen/MachineBlockFrequencyInfo.h"
#include "llvm/CodeGen/MachineFunctionPass.h"
#include "llvm/CodeGen/RegisterClassInfo.h"
#include "llvm/CodeGen/VirtRegMap.h"
#include "llvm/InitializePasses.h"
#include "llvm/Support/Debug.h"

using namespace llvm;

#define DEBUG_TYPE "riscv-vortex-bank-reassign"
#define PASS_NAME "RISC-V Vortex register bank reassignment"

STATISTIC(NumReassigned, "Number of registers moved to another bank");

static cl::opt<bool>
    EnableBankReassign("riscv-vortex-enable-bank-reassign", cl::Hidden,
                       cl::init(true),
                       cl::desc("Move registers to other banks after "
                                "allocation to avoid Vortex register-file "
                                "bank conflicts"));

namespace {

class RISCVVortexBankReassign : public MachineFunctionPass {
  const RISCVRegisterInfo *TRI = nullptr;
  const MachineRegisterInfo *MRI = nullptr;
  VirtRegMap *VRM = nullptr;
  LiveRegMatrix *LRM = nullptr;
  LiveIntervals *LIS = nullptr;
  const MachineBlockFrequencyInfo *MBFI = nullptr;
  RegisterClassInfo RCI;
  unsigned NumBanks = 0;
  // The assigned virtual registers that use each register unit.
  std::vector<SmallVector<Register, 4>> UnitRegs;

  void addUnits(Register VirtReg, MCRegister PhysReg) {
    for (MCRegUnit Unit : TRI->regunits(PhysReg))
      UnitRegs[Unit].push_back(VirtReg);
  }

  void removeUnits(Register VirtReg, MCRegister PhysReg) {
    for (MCRegUnit Unit : TRI->regunits(PhysReg))
      llvm::erase(UnitRegs[Unit], VirtReg);
  }

  void reassign(Register VirtReg, MCRegister PhysReg) {
    removeUnits(VirtReg, VRM->getPhys(VirtReg));
    VRM->clearVirt(VirtReg);
    VRM->assignVirt2Phys(VirtReg, PhysReg);
    addUnits(VirtReg, PhysReg);
  }

  bool isUsed(MCRegister PhysReg) const {
    return any_of(TRI->regunits(PhysReg),
                  [&](MCRegUnit Unit) { return !UnitRegs[Unit].empty(); });
  }

  MCRegister physOf(Register Reg) const {
    if (Reg.isPhysical())
      return MRI->isConstantPhysReg(Reg) ? MCRegister() : Reg.asMCReg();
    return VRM->hasPhys(Reg) ? VRM->getPhys(Reg) : MCRegister();
  }

  using Assignment = ArrayRef<std::pair<Register, MCRegister>>;

  MCRegister physOf(Register Reg, Assignment Moves) const {
    for (const auto &[VirtReg, PhysReg] : Moves)
      if (Reg == VirtReg)
        return PhysReg;
    return physOf(Reg);
  }

  // Bank-conflict cycles of MI's sources, with the registers of Moves moved.
  unsigned conflicts(const MachineInstr &MI, Assignment Moves = {}) const;

  double weight(const MachineInstr &MI) const {
    return MBFI->getBlockFreqRelativeToEntryBlock(MI.getParent());
  }

  // Frequency-weighted cost, with the registers of Moves moved, of the
  // instructions that touch them: the conflicts of those that read them and
  // the copies that are not identities.
  double cost(Assignment Moves) const;

  bool canMoveTo(MCRegister From, MCRegister To) const;

  bool tryFix(MachineInstr &MI);

  // The values assigned to PhysReg that overlap LI (stops past two).
  SmallVector<Register, 2> interfering(const LiveInterval &LI,
                                       MCRegister PhysReg) const {
    SmallVector<Register, 2> Out;
    for (MCRegUnit Unit : TRI->regunits(PhysReg))
      for (Register Other : UnitRegs[Unit]) {
        if (Other == LI.reg() || is_contained(Out, Other))
          continue;
        const LiveInterval &OtherLI = LIS->getInterval(Other);
        if (OtherLI.empty() || !OtherLI.overlaps(LI))
          continue;
        Out.push_back(Other);
        if (Out.size() > 2)
          return Out;
      }
    return Out;
  }

  bool inOrder(Register VirtReg, MCRegister PhysReg) const {
    return is_contained(RCI.getOrder(MRI->getRegClass(VirtReg)), PhysReg);
  }

public:
  static char ID;
  RISCVVortexBankReassign() : MachineFunctionPass(ID) {}

  bool runOnMachineFunction(MachineFunction &MF) override;

  StringRef getPassName() const override { return PASS_NAME; }

  void getAnalysisUsage(AnalysisUsage &AU) const override {
    AU.addRequired<LiveIntervalsWrapperPass>();
    AU.addRequired<VirtRegMapWrapperLegacy>();
    AU.addRequired<LiveRegMatrixWrapperLegacy>();
    AU.addRequired<MachineBlockFrequencyInfoWrapperPass>();
    AU.setPreservesAll();
    MachineFunctionPass::getAnalysisUsage(AU);
  }
};

} // end anonymous namespace

char RISCVVortexBankReassign::ID = 0;

INITIALIZE_PASS_BEGIN(RISCVVortexBankReassign, DEBUG_TYPE, PASS_NAME, false,
                      false)
INITIALIZE_PASS_DEPENDENCY(LiveIntervalsWrapperPass)
INITIALIZE_PASS_DEPENDENCY(VirtRegMapWrapperLegacy)
INITIALIZE_PASS_DEPENDENCY(LiveRegMatrixWrapperLegacy)
INITIALIZE_PASS_DEPENDENCY(MachineBlockFrequencyInfoWrapperPass)
INITIALIZE_PASS_END(RISCVVortexBankReassign, DEBUG_TYPE, PASS_NAME, false,
                    false)

FunctionPass *llvm::createRISCVVortexBankReassignPass() {
  return new RISCVVortexBankReassign();
}

unsigned RISCVVortexBankReassign::conflicts(const MachineInstr &MI,
                                            Assignment Moves) const {
  SmallVector<unsigned, 8> PerBank(NumBanks, 0);
  unsigned Most = 0;
  for (const MachineOperand &MO : MI.explicit_uses()) {
    if (!MO.isReg() || MO.isUndef() || !MO.getReg())
      continue;
    MCRegister Phys = physOf(MO.getReg(), Moves);
    if (!Phys)
      continue;
    Most = std::max(Most, ++PerBank[TRI->getEncodingValue(Phys) % NumBanks]);
  }
  return Most ? Most - 1 : 0;
}

double RISCVVortexBankReassign::cost(Assignment Moves) const {
  double Cost = 0;
  SmallPtrSet<const MachineInstr *, 32> Seen;
  for (const auto &Move : Moves) {
    Register VirtReg = Move.first;
    for (const MachineInstr &MI : MRI->reg_nodbg_instructions(VirtReg)) {
      if (!Seen.insert(&MI).second)
        continue;
      if (MI.isCopy()) {
        MCRegister Dst = physOf(MI.getOperand(0).getReg(), Moves);
        MCRegister Src = physOf(MI.getOperand(1).getReg(), Moves);
        if (Dst && Src && !TRI->regsOverlap(Dst, Src))
          Cost += weight(MI);
        continue;
      }
      if (MI.readsVirtualRegister(VirtReg))
        Cost += weight(MI) * conflicts(MI, Moves);
    }
  }
  return Cost;
}

bool RISCVVortexBankReassign::canMoveTo(MCRegister From, MCRegister To) const {
  if (To == From || MRI->isReserved(To))
    return false;
  unsigned FromEnc = TRI->getEncodingValue(From);
  unsigned ToEnc = TRI->getEncodingValue(To);
  if (FromEnc / 32 != ToEnc / 32 || FromEnc % NumBanks == ToEnc % NumBanks)
    return false;
  const MCPhysReg *CSRs = MRI->getCalleeSavedRegs();
  for (unsigned I = 0; CSRs && CSRs[I]; ++I)
    if (TRI->regsOverlap(CSRs[I], To) && !isUsed(To))
      return false;
  return true;
}

// Move one virtual source register of MI to the register of another bank
// that lowers the weighted conflict cost the most: a free one, or one held by
// a single value that can take the moved register's place.
bool RISCVVortexBankReassign::tryFix(MachineInstr &MI) {
  Register BestReg, BestOther;
  MCRegister BestPhys;
  double BestGain = 0;
  SmallVector<Register, 4> Tried;
  for (const MachineOperand &MO : MI.explicit_uses()) {
    if (!MO.isReg() || !MO.getReg().isVirtual() || MO.isUndef())
      continue;
    Register Reg = MO.getReg();
    if (is_contained(Tried, Reg) || !VRM->hasPhys(Reg))
      continue;
    Tried.push_back(Reg);
    MCRegister Cur = VRM->getPhys(Reg);
    const LiveInterval &LI = LIS->getInterval(Reg);
    for (MCPhysReg Cand : RCI.getOrder(MRI->getRegClass(Reg))) {
      if (!canMoveTo(Cur, Cand))
        continue;
      // Register masks and fixed registers come from the live intervals,
      // not from the matrix's unions.
      if (LRM->checkRegMaskInterference(LI, Cand) ||
          LRM->checkRegUnitInterference(LI, Cand))
        continue;
      Register Other;
      SmallVector<Register, 2> Interf = interfering(LI, Cand);
      if (!Interf.empty()) {
        // Exchange with the one value that holds Cand where Reg is live, if
        // it can live in Cur and only Reg is in its way there.
        if (Interf.size() != 1)
          continue;
        Other = Interf[0];
        const LiveInterval &OtherLI = LIS->getInterval(Other);
        if (VRM->getPhys(Other) != Cand || !inOrder(Other, Cur) ||
            LRM->checkRegMaskInterference(OtherLI, Cur) ||
            LRM->checkRegUnitInterference(OtherLI, Cur))
          continue;
        SmallVector<Register, 2> Back = interfering(OtherLI, Cur);
        if (Back.size() != 1 || Back[0] != Reg)
          continue;
      }
      double Gain;
      if (Other) {
        std::pair<Register, MCRegister> Before[] = {{Reg, Cur}, {Other, Cand}};
        std::pair<Register, MCRegister> After[] = {{Reg, Cand}, {Other, Cur}};
        Gain = cost(Before) - cost(After);
      } else {
        std::pair<Register, MCRegister> Before[] = {{Reg, Cur}};
        std::pair<Register, MCRegister> After[] = {{Reg, Cand}};
        Gain = cost(Before) - cost(After);
      }
      if (Gain > BestGain + 1e-9) {
        BestGain = Gain;
        BestReg = Reg;
        BestOther = Other;
        BestPhys = Cand;
      }
    }
  }
  if (!BestReg)
    return false;
  MCRegister Cur = VRM->getPhys(BestReg);
  LLVM_DEBUG({
    dbgs() << "Moving " << printReg(BestReg, TRI) << " from "
           << printReg(Cur, TRI) << " to " << printReg(BestPhys, TRI);
    if (BestOther)
      dbgs() << ", " << printReg(BestOther, TRI) << " the other way";
    dbgs() << ", gain " << BestGain << '\n';
  });
  if (BestOther) {
    reassign(BestOther, Cur);
    ++NumReassigned;
  }
  reassign(BestReg, BestPhys);
  ++NumReassigned;
  return true;
}

bool RISCVVortexBankReassign::runOnMachineFunction(MachineFunction &MF) {
  if (skipFunction(MF.getFunction()))
    return false;
  const RISCVSubtarget &ST = MF.getSubtarget<RISCVSubtarget>();
  NumBanks = RISCVRegisterInfo::getVortexGPRBanks();
  if (!EnableBankReassign || !ST.hasVendorXVortex() || NumBanks < 2)
    return false;

  TRI = ST.getRegisterInfo();
  MRI = &MF.getRegInfo();
  VRM = &getAnalysis<VirtRegMapWrapperLegacy>().getVRM();
  LRM = &getAnalysis<LiveRegMatrixWrapperLegacy>().getLRM();
  LIS = &getAnalysis<LiveIntervalsWrapperPass>().getLIS();
  MBFI = &getAnalysis<MachineBlockFrequencyInfoWrapperPass>().getMBFI();
  RCI.runOnMachineFunction(MF);
  LRM->invalidateVirtRegs();

  UnitRegs.assign(TRI->getNumRegUnits(), {});
  for (unsigned I = 0, E = MRI->getNumVirtRegs(); I != E; ++I) {
    Register Reg = Register::index2VirtReg(I);
    if (VRM->hasPhys(Reg) && LIS->hasInterval(Reg) &&
        !LIS->getInterval(Reg).empty() && !MRI->reg_nodbg_empty(Reg))
      addUnits(Reg, VRM->getPhys(Reg));
  }

  // Instructions that read two sources from one bank, hottest first.
  SmallVector<std::pair<double, MachineInstr *>, 64> Work;
  for (MachineBasicBlock &MBB : MF) {
    double Freq = MBFI->getBlockFreqRelativeToEntryBlock(&MBB);
    for (MachineInstr &MI : MBB)
      if (!MI.isDebugInstr() && conflicts(MI))
        Work.push_back({Freq, &MI});
  }
  llvm::stable_sort(
      Work, [](const auto &A, const auto &B) { return A.first > B.first; });

  bool Changed = false;
  for (auto &[Freq, MI] : Work)
    if (conflicts(*MI))
      Changed |= tryFix(*MI);
  return Changed;
}
