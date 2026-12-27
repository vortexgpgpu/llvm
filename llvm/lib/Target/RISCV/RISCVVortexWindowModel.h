//===-- RISCVVortexWindowModel.h - Vortex register-window cost model ------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// What each instruction needs from the Vortex register windows, and where the
// window writes (vx_rwin, vx_rpfx) go for a given register assignment: the
// exact per-block dynamic program and the cross-block dataflow of the window
// placement pass. The placement pass uses the model on the final code; a pass
// that changes the register assignment before the rewrite can use it to price
// an assignment with the placement's own cost (ReqMode::Estimate).
//
//===----------------------------------------------------------------------===//

#ifndef LLVM_LIB_TARGET_RISCV_RISCVVORTEXWINDOWMODEL_H
#define LLVM_LIB_TARGET_RISCV_RISCVVORTEXWINDOWMODEL_H

#include "llvm/ADT/ArrayRef.h"
#include "llvm/ADT/DenseMap.h"
#include "llvm/ADT/STLFunctionalExtras.h"
#include "llvm/ADT/SmallVector.h"
#include "llvm/MC/MCRegister.h"
#include <deque>
#include <memory>
#include <optional>
#include <vector>

namespace llvm {

class MachineBasicBlock;
class MachineFunction;
class MachineInstr;
class MachineOperand;
class MCCodeEmitter;
class MCSubtargetInfo;
class RISCVInstrInfo;
class TargetRegisterInfo;

namespace RISCVVortexWindows {

constexpr unsigned NumFields = 4; // rd, rs1, rs2, rs3
constexpr int8_t AnyWin = -1;
/// operandFields() of an operand the hardware names itself: no field
/// encodes it, so it needs no window.
constexpr int8_t HWNamed = -3;

/// The windows one instruction needs, field by field.
struct Req {
  int8_t W[NumFields] = {AnyWin, AnyWin, AnyWin, AnyWin};
  /// The warp's windows themselves must be W (calls, divergence, ...), so a
  /// one-shot prefix does not serve it.
  bool Fixed = false;
  /// Only set when estimating: the assignment puts a register above x31 where
  /// the instruction cannot name one, so the assignment is not usable.
  bool Illegal = false;
  /// A commutable instruction also fits with the windows of fields SwapA and
  /// SwapB exchanged, once its operands OpA and OpB are commuted.
  int8_t SwapA = -1, SwapB = -1;
  uint8_t OpA = 0, OpB = 0;

  bool any() const {
    for (auto W : this->W)
      if (W != AnyWin)
        return false;
    return true;
  }
  Req swapped() const {
    assert(SwapA >= 0 && SwapB >= 0 && "not commutable");
    Req R = *this;
    std::swap(R.W[SwapA], R.W[SwapB]);
    return R;
  }
};

/// The requirements of a block's instructions, in order.
using BlockReqs = SmallVector<std::pair<MachineInstr *, Req>, 32>;

/// Cost of one window write that fuses with the next instruction, in the
/// units of Plan::Cost; a write that does not fuse costs
/// WindowModel::aloneCost() of them, and a commuted instruction costs one
/// unit, so that ties go to the instruction as it is.
constexpr uint32_t OpUnit = 64;

/// Cost of a state that no placement reaches.
constexpr uint32_t Unreachable = UINT32_MAX / 2;

/// The fetch slots of a parity-aware block plan: the parity of the block's
/// first 4-byte slot, and what a window write in an odd slot (one that does
/// not fuse) costs, in OpUnits, against OpUnit in an even one.
struct SlotParity {
  unsigned First = 0;
  uint32_t Alone = OpUnit;
};

/// Forward tables of the per-block dynamic program (WindowModel::runBlockDP):
/// Cost[p * (NS + 1) + s], the cheapest cost of ending the block in state s
/// with the next slot at parity p (p is 0 without a slot model);
/// How[(i * NP + p) * (NS + 1) + s], how instruction i was reached in state s
/// with the slot after it at parity p (kept, after a vx_rwin into s, or under
/// a one-shot vx_rpfx); BestBefore[i * NP + p], the cheapest state before
/// instruction i at slot parity p; and Sz[i], the parity of instruction i's
/// size in 4-byte words.
struct BlockDP {
  std::optional<SlotParity> Par; // the slot model, if parity-aware
  std::vector<uint32_t> Cost;
  std::vector<uint8_t> How;
  std::vector<unsigned> BestBefore;
  std::vector<uint8_t> Sz;
  /// Slot parities tracked.
  unsigned numParities() const { return Par ? 2 : 1; }
};

/// The placement of one block for a given entry state and preferred exit.
struct Plan {
  uint32_t Cost = 0;
  /// Cost plus a write into the preferred exit state if the plan ends in
  /// another one: what the plan minimizes.
  uint32_t CostToTarget = 0;
  unsigned Exit = 0;
  unsigned Want = 0; // state at the first constrained instruction, or NS
  SmallVector<std::pair<MachineInstr *, unsigned>, 4> Inserts;
  SmallVector<std::pair<MachineInstr *, Req>, 4> Prefixes;
  SmallVector<std::pair<MachineInstr *, Req>, 4> Commutes;

  /// Window writes the plan inserts (vx_rwin and vx_rpfx).
  unsigned numOps() const { return Inserts.size() + Prefixes.size(); }
};

/// Every block's entry and exit state and placement, from the cross-block
/// dataflow.
struct FunctionPlan {
  DenseMap<const MachineBasicBlock *, unsigned> Entry, Exit, Want;
  DenseMap<const MachineBasicBlock *, Plan> Plans;
  /// After planParity(): the parity of each block's first 4-byte slot.
  DenseMap<const MachineBasicBlock *, unsigned> Slot;
  /// Work of the dynamic programs run: instructions times window states
  /// (times the two slot parities in a parity replan), summed over every
  /// block planning of the dataflow and of planParity().
  uint64_t Steps = 0;
};

/// How the registers of the code are read.
enum class ReqMode {
  /// Final code (the placement pass): an operand that cannot take its
  /// register is a fatal error, and pseudos still present need window zero.
  Exact,
  /// Code before the virtual registers are rewritten: a COPY is priced as the
  /// move it becomes (nothing if both sides get one register), other pseudos
  /// as an instruction with its definitions in rd and its uses in rs1..rs3,
  /// and an unusable register marks the requirement Illegal.
  Estimate,
};

/// The physical register an operand names, for the assignment being priced.
using RegOfFn = function_ref<MCRegister(const MachineOperand &)>;

/// The register an operand names: the RegOfFn of final code.
MCRegister namedReg(const MachineOperand &MO);

/// The size in bytes an instruction will have in the code being priced.
using SizeOfFn = function_ref<unsigned(const MachineInstr &)>;

/// What a window write that does not fuse costs in a block, in OpUnits.
using AloneCostFn = function_ref<uint32_t(const MachineBasicBlock &)>;

class WindowModel {
public:
  /// Windows of NumWindows per field (each field reaches 32 * NumWindows
  /// registers).
  WindowModel(const MachineFunction &MF, unsigned NumWindows);
  ~WindowModel();

  unsigned numWindows() const { return NB; }
  /// Window states; numStates() also stands for "unknown".
  unsigned numStates() const { return NS; }

  /// The state with window W[F] in field F (the inverse of field()).
  unsigned stateOf(ArrayRef<unsigned> W) const;
  /// Window of field F in state S.
  unsigned field(unsigned S, unsigned F) const {
    for (unsigned I = 0; I < F; ++I)
      S /= NB;
    return S % NB;
  }
  bool satisfies(unsigned S, const Req &R) const {
    if (S == NS)
      return R.any();
    for (unsigned F = 0; F < NumFields; ++F)
      if (R.W[F] != AnyWin && field(S, F) != unsigned(R.W[F]))
        return false;
    return true;
  }
  /// S satisfies R as it is or with its commutable fields swapped.
  bool fits(unsigned S, const Req &R) const {
    return satisfies(S, R) ||
           (R.SwapA >= 0 && S != NS && satisfies(S, R.swapped()));
  }

  /// Field (0..3 for rd, rs1, rs2, rs3, -1 for none, -2 for an encoding that
  /// keeps every operand in window zero, HWNamed for a register the hardware
  /// names itself) of each operand of MI's opcode. A frame index takes the
  /// field of the register frame lowering puts there.
  /// Cached per opcode; the array stays valid as long as the model.
  ArrayRef<int8_t> operandFields(const MachineInstr &MI);

  /// The window of Reg, or of every register of a register group (a tuple of
  /// consecutive registers, which a field names by its first): std::nullopt
  /// for a group that crosses a window boundary, which no field can name.
  std::optional<unsigned> windowOf(MCRegister Reg) const;

  /// The windows MI needs with its operands in the registers RegOf gives.
  Req requirement(const MachineInstr &MI, RegOfFn RegOf, ReqMode Mode);
  /// The same for the registers the operands name, in final code.
  Req requirement(const MachineInstr &MI);

  /// Instructions the COPY MI becomes with its operands in the registers
  /// RegOf gives: none between a register and itself, else one move per
  /// register of the value (a register group is one per register; both sides
  /// must be the same size).
  unsigned copyMoves(const MachineInstr &MI, RegOfFn RegOf) const;

  /// Lets a commutable instruction whose commutable operands sit in different
  /// windows also run with those two fields' windows swapped.
  void addCommutation(const MachineInstr &MI, Req &R);

  /// Adds the requirement Later of a block's later terminator to that of its
  /// first terminator, First: nothing can go between terminators.
  void foldTerminator(Req &First, const Req &Later, ReqMode Mode) const;

  /// The requirements of MBB's instructions; a block's first terminator takes
  /// the requirements of the terminators after it (see foldTerminator).
  BlockReqs blockRequirements(MachineBasicBlock &MBB, RegOfFn RegOf,
                              ReqMode Mode);

  /// Work of planBlock() on N instructions, in the units of
  /// FunctionPlan::Steps: with a Parity the states also hold the slot parity.
  uint64_t planSteps(size_t N, bool Parity = false) const {
    return uint64_t(N) * (NS + 1) * (Parity ? 2 : 1);
  }

  /// Cost of a window write that does not fuse with the next instruction,
  /// in OpUnits.
  uint32_t aloneCost() const;

  /// The forward pass of the exact placement of one block from state Entry
  /// (see BlockDP). With a slot model Par a write in an odd slot costs
  /// Par->Alone; SizeOf gives the instruction sizes (default: the
  /// instruction info's).
  BlockDP runBlockDP(ArrayRef<std::pair<MachineInstr *, Req>> Reqs,
                     unsigned Entry, std::optional<SlotParity> Par = std::nullopt,
                     SizeOfFn SizeOf = nullptr) const;
  /// The plan from the forward tables DP of runBlockDP over Reqs: the
  /// cheapest that ends in state Target, or in another state where that is
  /// cheaper than a write into Target at the end; with ForceExit, in Target.
  /// With ExitParity, the plan leaves the next slot at that parity, and its
  /// Cost is Inf when no plan does.
  Plan planFromDP(ArrayRef<std::pair<MachineInstr *, Req>> Reqs,
                  const BlockDP &DP, unsigned Target, bool ForceExit = false,
                  std::optional<unsigned> ExitParity = std::nullopt) const;
  /// Exact placement of one block from state Entry, preferring to end in
  /// Target (or forced to, with ForceExit): planFromDP of runBlockDP.
  Plan planBlock(ArrayRef<std::pair<MachineInstr *, Req>> Reqs, unsigned Entry,
                 unsigned Target, std::optional<SlotParity> Par = std::nullopt,
                 bool ForceExit = false, SizeOfFn SizeOf = nullptr) const;

  /// Entry and exit states of every block and their placements, from the
  /// cross-block dataflow over Reqs.
  FunctionPlan
  planFunction(MachineFunction &MF,
               const DenseMap<const MachineBasicBlock *, BlockReqs> &Reqs) const;

  /// The state MBB prefers to end in: what its only successor wants first.
  unsigned target(const FunctionPlan &FP, const MachineBasicBlock &MBB) const;

  /// The fetch slot of every instruction of MF is known: no compressed
  /// instructions, every size (SizeOf, default the instruction info's) a
  /// multiple of 4 bytes.
  bool parityKnown(const MachineFunction &MF, SizeOfFn SizeOf = nullptr) const;

  /// Fetch parity: with FP's entries and exits fixed, replans every block in
  /// layout order from the parity of its first 4-byte slot, as the placement
  /// does last, and records those parities in FP.Slot. The function starts
  /// at an 8-byte boundary, PrologueWords 4-byte words before its first
  /// block's first instruction (a prologue not inserted yet); a block aligned
  /// to 8 bytes starts an even slot. A branch the planned writes put out of
  /// reach grows by the jump the branch relaxation adds. AloneOf gives what
  /// an unfused write costs in each block (default: aloneCost()).
  void planParity(const MachineFunction &MF,
                  const DenseMap<const MachineBasicBlock *, BlockReqs> &Reqs,
                  FunctionPlan &FP, SizeOfFn SizeOf = nullptr,
                  unsigned PrologueWords = 0,
                  AloneCostFn AloneOf = nullptr) const;

private:
  /// Size of MI in bytes: SizeOf's if given, else the instruction info's.
  unsigned sizeOf(const MachineInstr &MI, SizeOfFn SizeOf) const;
  /// Bytes MI takes in the linked code: sizeOf, except a call the linker
  /// relaxes to a jal.
  unsigned slotSize(const MachineInstr &MI, SizeOfFn SizeOf) const;
  /// Bytes the branch relaxation adds to MBB, which ends at End, with every
  /// block starting at Start.
  unsigned
  relaxGrowth(const MachineBasicBlock &MBB, uint64_t End,
              const DenseMap<const MachineBasicBlock *, uint64_t> &Start,
              SizeOfFn SizeOf) const;
  /// A pseudo's requirement before the rewrite (see ReqMode::Estimate).
  Req pseudoEstimate(const MachineInstr &MI, RegOfFn RegOf) const;
  /// The requirement of a register group's spill or reload pseudo before the rewrite: that of the scalar accesses
  /// it becomes, one per register. std::nullopt for any other instruction.
  std::optional<Req> groupSpillEstimate(const MachineInstr &MI,
                                        RegOfFn RegOf) const;

  const RISCVInstrInfo *TII;
  const TargetRegisterInfo *TRI;
  const MCSubtargetInfo *STI;
  std::unique_ptr<MCCodeEmitter> CE;
  // operandFields() of each opcode seen: its index in FieldStore, whose
  // elements never move.
  DenseMap<unsigned, unsigned> FieldIndex;
  std::deque<SmallVector<int8_t, 8>> FieldStore;
  unsigned NB; // windows per field
  unsigned NS; // window states; NS also stands for "unknown"
};

} // namespace RISCVVortexWindows
} // namespace llvm

#endif // LLVM_LIB_TARGET_RISCV_RISCVVORTEXWINDOWMODEL_H
