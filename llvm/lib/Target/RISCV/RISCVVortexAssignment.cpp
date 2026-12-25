//===-- RISCVVortexAssignment.cpp - Register assignment before the rewrite ===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#include "RISCVVortexAssignment.h"
#include "llvm/CodeGen/LiveIntervals.h"
#include "llvm/CodeGen/LiveRegMatrix.h"
#include "llvm/CodeGen/MachineFunction.h"
#include "llvm/CodeGen/MachineRegisterInfo.h"
#include "llvm/CodeGen/RegisterClassInfo.h"
#include "llvm/CodeGen/TargetRegisterInfo.h"
#include "llvm/CodeGen/TargetSubtargetInfo.h"
#include "llvm/CodeGen/VirtRegMap.h"

using namespace llvm;

void VortexAssignment::init(MachineFunction &MF, VirtRegMap &VRM,
                            LiveIntervals &LIS, LiveRegMatrix &LRM,
                            const RegisterClassInfo &RCI) {
  TRI = MF.getSubtarget().getRegisterInfo();
  MRI = &MF.getRegInfo();
  this->VRM = &VRM;
  this->LIS = &LIS;
  this->LRM = &LRM;
  this->RCI = &RCI;
  LRM.invalidateVirtRegs();
  CSRegs.clear();
  CSRegs.resize(TRI->getNumRegs());
  if (const MCPhysReg *CSRs = MRI->getCalleeSavedRegs())
    for (unsigned I = 0; CSRs[I]; ++I)
      for (MCRegAliasIterator AI(CSRs[I], TRI, /*IncludeSelf=*/true);
           AI.isValid(); ++AI)
        CSRegs.set(*AI);
  UnitRegs.assign(TRI->getNumRegUnits(), {});
  for (unsigned I = 0, E = MRI->getNumVirtRegs(); I != E; ++I) {
    Register Reg = Register::index2VirtReg(I);
    if (VRM.hasPhys(Reg) && LIS.hasInterval(Reg) &&
        !LIS.getInterval(Reg).empty() && !MRI->reg_nodbg_empty(Reg))
      addUnits(Reg, VRM.getPhys(Reg));
  }
}

void VortexAssignment::addUnits(Register VirtReg, MCRegister PhysReg) {
  for (MCRegUnit Unit : TRI->regunits(PhysReg))
    UnitRegs[Unit].push_back(VirtReg);
}

void VortexAssignment::removeUnits(Register VirtReg, MCRegister PhysReg) {
  for (MCRegUnit Unit : TRI->regunits(PhysReg))
    llvm::erase(UnitRegs[Unit], VirtReg);
}

MCRegister VortexAssignment::physOf(Register VirtReg, Moves M) const {
  for (const auto &[Reg, PhysReg] : M)
    if (Reg == VirtReg)
      return PhysReg;
  return VRM->hasPhys(VirtReg) ? VRM->getPhys(VirtReg) : MCRegister();
}

void VortexAssignment::reassign(Register VirtReg, MCRegister PhysReg) {
  removeUnits(VirtReg, VRM->getPhys(VirtReg));
  VRM->clearVirt(VirtReg);
  VRM->assignVirt2Phys(VirtReg, PhysReg);
  addUnits(VirtReg, PhysReg);
}

bool VortexAssignment::isUsed(MCRegister PhysReg) const {
  return any_of(TRI->regunits(PhysReg),
                [&](MCRegUnit Unit) { return !UnitRegs[Unit].empty(); });
}

SmallVector<Register, 2>
VortexAssignment::interfering(const LiveInterval &LI, MCRegister PhysReg,
                              unsigned Limit) const {
  SmallVector<Register, 2> Out;
  for (MCRegUnit Unit : TRI->regunits(PhysReg))
    for (Register Other : UnitRegs[Unit]) {
      if (Other == LI.reg() || is_contained(Out, Other))
        continue;
      const LiveInterval &OtherLI = LIS->getInterval(Other);
      if (OtherLI.empty() || !OtherLI.overlaps(LI))
        continue;
      Out.push_back(Other);
      if (Out.size() > Limit)
        return Out;
    }
  return Out;
}

SmallVector<Register, 4> VortexAssignment::valuesOn(MCRegister PhysReg) const {
  SmallVector<Register, 4> Out;
  for (MCRegUnit Unit : TRI->regunits(PhysReg))
    for (Register Reg : UnitRegs[Unit])
      if (!is_contained(Out, Reg))
        Out.push_back(Reg);
  return Out;
}

bool VortexAssignment::inOrder(Register VirtReg, MCRegister PhysReg) const {
  return is_contained(RCI->getOrder(MRI->getRegClass(VirtReg)), PhysReg);
}

bool VortexAssignment::fixedInterference(const LiveInterval &LI,
                                         MCRegister PhysReg) const {
  return LRM->checkRegMaskInterference(LI, PhysReg) ||
         LRM->checkRegUnitInterference(LI, PhysReg);
}

bool VortexAssignment::isUnusedCSR(MCRegister PhysReg) const {
  return CSRegs.test(PhysReg.id()) && !isUsed(PhysReg);
}

std::optional<VortexAssignment::Exchange> VortexAssignment::exchangeFor(
    const LiveInterval &LI, MCRegister PhysReg,
    function_ref<MCRegister(Register Other)> BackOf) const {
  SmallVector<Register, 2> In = interfering(LI, PhysReg, 1);
  if (In.empty())
    return Exchange();
  if (In.size() != 1)
    return std::nullopt;
  Register Other = In[0];
  MCRegister Back = BackOf(Other);
  if (!Back)
    return std::nullopt;
  SmallVector<Register, 2> BackIn =
      interfering(LIS->getInterval(Other), Back, 1);
  if (BackIn.size() != 1 || BackIn[0] != LI.reg())
    return std::nullopt;
  return Exchange{Other, Back};
}
