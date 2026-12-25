//===-- RISCVVortexAssignment.h - Register assignment before the rewrite --===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// The physical register of each virtual register between allocation and the
// rewrite, for the Vortex passes that move values to other registers there
// (bank reassignment, window recoloring). The spiller's clean-up after
// allocation shrinks and erases intervals without updating the live register
// matrix, whose unions can then point at freed intervals, so the assignment
// keeps its own index of the values on each register unit and takes only
// register-mask and fixed-register interference from the matrix, which reads
// those from the live intervals.
//
//===----------------------------------------------------------------------===//

#ifndef LLVM_LIB_TARGET_RISCV_RISCVVORTEXASSIGNMENT_H
#define LLVM_LIB_TARGET_RISCV_RISCVVORTEXASSIGNMENT_H

#include "llvm/ADT/ArrayRef.h"
#include "llvm/ADT/BitVector.h"
#include "llvm/ADT/STLFunctionalExtras.h"
#include "llvm/ADT/SmallVector.h"
#include "llvm/CodeGen/Register.h"
#include "llvm/MC/MCRegister.h"
#include <optional>
#include <vector>

namespace llvm {

class LiveInterval;
class LiveIntervals;
class LiveRegMatrix;
class MachineFunction;
class MachineRegisterInfo;
class RegisterClassInfo;
class TargetRegisterInfo;
class VirtRegMap;

class VortexAssignment {
public:
  /// Virtual registers with the physical register each would move to.
  using Moves = ArrayRef<std::pair<Register, MCRegister>>;

  /// Indexes the assigned virtual registers of MF that are still in use.
  void init(MachineFunction &MF, VirtRegMap &VRM, LiveIntervals &LIS,
            LiveRegMatrix &LRM, const RegisterClassInfo &RCI);

  /// The physical register of VirtReg, or the one Moves gives it.
  MCRegister physOf(Register VirtReg, Moves M = {}) const;

  /// Moves VirtReg to PhysReg.
  void reassign(Register VirtReg, MCRegister PhysReg);

  /// Some value is assigned to a unit of PhysReg.
  bool isUsed(MCRegister PhysReg) const;

  /// The values on the units of PhysReg that overlap LI, other than LI's own;
  /// stops once more than Limit are found.
  SmallVector<Register, 2> interfering(const LiveInterval &LI,
                                       MCRegister PhysReg,
                                       unsigned Limit = 2) const;

  /// The values assigned to the units of PhysReg.
  SmallVector<Register, 4> valuesOn(MCRegister PhysReg) const;

  /// PhysReg is in VirtReg's allocation order (so not reserved).
  bool inOrder(Register VirtReg, MCRegister PhysReg) const;

  /// A register mask or a fixed register keeps LI out of PhysReg.
  bool fixedInterference(const LiveInterval &LI, MCRegister PhysReg) const;

  /// PhysReg is callee-saved and nothing uses it yet, so a value moved there
  /// would add a save and a restore.
  bool isUnusedCSR(MCRegister PhysReg) const;

  /// The value a move displaces, and the register it takes in exchange.
  struct Exchange {
    Register Other;  // none: the register is free
    MCRegister Back; // Other's new register
  };

  /// How the value of LI can take PhysReg: free (Other is none) if no value
  /// holds PhysReg over LI, else by exchange with the single value Other that
  /// does, if BackOf(Other) gives it a register (none: Other cannot move)
  /// where only LI's value is in its way. std::nullopt if neither. Register
  /// masks and fixed registers are the caller's to check, for PhysReg and in
  /// BackOf.
  std::optional<Exchange>
  exchangeFor(const LiveInterval &LI, MCRegister PhysReg,
              function_ref<MCRegister(Register Other)> BackOf) const;

private:
  void addUnits(Register VirtReg, MCRegister PhysReg);
  void removeUnits(Register VirtReg, MCRegister PhysReg);

  const TargetRegisterInfo *TRI = nullptr;
  const MachineRegisterInfo *MRI = nullptr;
  VirtRegMap *VRM = nullptr;
  LiveIntervals *LIS = nullptr;
  LiveRegMatrix *LRM = nullptr;
  const RegisterClassInfo *RCI = nullptr;
  // The assigned virtual registers that use each register unit.
  std::vector<SmallVector<Register, 4>> UnitRegs;
  // The registers that overlap a callee-saved register.
  BitVector CSRegs;
};

} // namespace llvm

#endif // LLVM_LIB_TARGET_RISCV_RISCVVORTEXASSIGNMENT_H
