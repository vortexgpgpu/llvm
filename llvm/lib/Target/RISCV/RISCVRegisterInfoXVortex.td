//===-- RISCVRegisterInfoXVortex.td -------------------------*- tablegen -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// Aligned register-group tuples for the Vortex GPGPU vendor extension.
// Adds GPRG2/G4/G8 (integer) and FPRG2/G4/G8 (single-precision float) register
// classes. All definitions are gated by HasVendorXVortex at the instruction
// level; the register classes themselves are always present (cost: only
// TableGen-generated tables grow) but are inert unless instructions reference
// them.
//
// Group-N means N consecutive aligned XLen-wide GPRs (or 32-bit FPRs).
// On RV32 a group-4 GPR is 128 bits (v4i32); on RV64 it is 256 bits (v4i64).
// ISel registers the integer groups with XLen lanes on each (v2i32/v4i32/v8i32
// on RV32, v2i64/v4i64/v8i64 on RV64); the FPR groups hold f32 lanes on both.
//
//===----------------------------------------------------------------------===//

let Namespace = "RISCV" in {

//===----------------------------------------------------------------------===//
// SubRegIndices for grouped GPR tuples
//===----------------------------------------------------------------------===//

// The lanes of the GPR tuples wider than a pair: lane L is the XLen register
// at L x XLen bits. One family serves every tuple size (as AMDGPU's sub0..31):
// a family per size would overflow the 64-bit lane masks once the tuples of
// 16 and 32 registers exist. The pairs keep upstream sub_gpr_even/odd.
foreach L = 0-31 in
def sub_gpr_lane#L : SubRegIndex<32, !mul(32, L)> {
  let SubRegRanges = SubRegRangeByHwMode<[RV32, RV64],
                                         [SubRegRange<32, !mul(32, L)>,
                                          SubRegRange<64, !mul(64, L)>]>;
}

//===----------------------------------------------------------------------===//
// SubRegIndices for grouped FPR32 tuples
//===----------------------------------------------------------------------===//

def sub_fpr32_g2_0 : SubRegIndex<32>;
def sub_fpr32_g2_1 : SubRegIndex<32, 32>;

def sub_fpr32_g4_0 : SubRegIndex<32>;
def sub_fpr32_g4_1 : SubRegIndex<32, 32>;
def sub_fpr32_g4_2 : SubRegIndex<32, 64>;
def sub_fpr32_g4_3 : SubRegIndex<32, 96>;

def sub_fpr32_g8_0 : SubRegIndex<32>;
def sub_fpr32_g8_1 : SubRegIndex<32, 32>;
def sub_fpr32_g8_2 : SubRegIndex<32, 64>;
def sub_fpr32_g8_3 : SubRegIndex<32, 96>;
def sub_fpr32_g8_4 : SubRegIndex<32, 128>;
def sub_fpr32_g8_5 : SubRegIndex<32, 160>;
def sub_fpr32_g8_6 : SubRegIndex<32, 192>;
def sub_fpr32_g8_7 : SubRegIndex<32, 224>;

} // Namespace = "RISCV"

// The lane indices of a tuple of N registers.
class VortexTupleLanes<int N> {
  list<SubRegIndex> Idx = !foreach(L, !range(N),
                                   !cast<SubRegIndex>("sub_gpr_lane"#L));
}

//===----------------------------------------------------------------------===//
// RegInfo records for grouped tuples
//===----------------------------------------------------------------------===//

// group-4 GPR: 4 × XLen bits (128 on RV32, 256 on RV64).
def XLenG4RI : RegInfoByHwMode<
      [RV32,                  RV64],
      [RegInfo<128, 128, 32>, RegInfo<256, 256, 64>]>;

// group-8 GPR: 8 × XLen bits (256 on RV32, 512 on RV64).
def XLenG8RI : RegInfoByHwMode<
      [RV32,                  RV64],
      [RegInfo<256, 256, 32>, RegInfo<512, 512, 64>]>;

// group-16 and group-32 GPR: 16 and 32 × XLen bits.
def XLenG16RI : RegInfoByHwMode<
      [RV32,                  RV64],
      [RegInfo<512, 512, 32>, RegInfo<1024, 1024, 64>]>;
def XLenG32RI : RegInfoByHwMode<
      [RV32,                    RV64],
      [RegInfo<1024, 1024, 32>, RegInfo<2048, 2048, 64>]>;

//===----------------------------------------------------------------------===//
// Group-4 GPR register tuples (X0_X1_X2_X3, X4_X5_X6_X7, ..., X28_X29_X30_X31)
//===----------------------------------------------------------------------===//

let RegAltNameIndices = [ABIRegAltName] in {
  foreach I = 0-7 in {
    defvar Index = !shl(I, 2);
    defvar Reg0 = !cast<Register>("X"#Index);
    defvar Reg1 = !cast<Register>("X"#!add(Index, 1));
    defvar Reg2 = !cast<Register>("X"#!add(Index, 2));
    defvar Reg3 = !cast<Register>("X"#!add(Index, 3));
    def "X" # Index # "_X" # !add(Index, 1) # "_X" # !add(Index, 2) # "_X" # !add(Index, 3)
        : RISCVRegWithSubRegs<Index, Reg0.AsmName,
                              [Reg0, Reg1, Reg2, Reg3], Reg0.AltNames> {
      let SubRegIndices = VortexTupleLanes<4>.Idx;
      let CoveredBySubRegs = 1;
    }
  }
}

//===----------------------------------------------------------------------===//
// Group-8 GPR register tuples (X0..X7, X8..X15, X16..X23, X24..X31)
//===----------------------------------------------------------------------===//

let RegAltNameIndices = [ABIRegAltName] in {
  foreach I = 0-3 in {
    defvar Index = !shl(I, 3);
    defvar Reg0 = !cast<Register>("X"#Index);
    defvar Reg1 = !cast<Register>("X"#!add(Index, 1));
    defvar Reg2 = !cast<Register>("X"#!add(Index, 2));
    defvar Reg3 = !cast<Register>("X"#!add(Index, 3));
    defvar Reg4 = !cast<Register>("X"#!add(Index, 4));
    defvar Reg5 = !cast<Register>("X"#!add(Index, 5));
    defvar Reg6 = !cast<Register>("X"#!add(Index, 6));
    defvar Reg7 = !cast<Register>("X"#!add(Index, 7));
    def "X" # Index # "_X" # !add(Index, 1) # "_X" # !add(Index, 2) # "_X" # !add(Index, 3)
       # "_X" # !add(Index, 4) # "_X" # !add(Index, 5) # "_X" # !add(Index, 6) # "_X" # !add(Index, 7)
        : RISCVRegWithSubRegs<Index, Reg0.AsmName,
                              [Reg0, Reg1, Reg2, Reg3, Reg4, Reg5, Reg6, Reg7],
                              Reg0.AltNames> {
      let SubRegIndices = VortexTupleLanes<8>.Idx;
      let CoveredBySubRegs = 1;
    }
  }
}

//===----------------------------------------------------------------------===//
// Group-2 FPR32 tuples (F0_F1, F2_F3, ..., F30_F31)
//===----------------------------------------------------------------------===//

let RegAltNameIndices = [ABIRegAltName] in {
  foreach I = 0-15 in {
    defvar Index = !shl(I, 1);
    defvar Reg0 = !cast<Register>("F"#Index#"_F");
    defvar Reg1 = !cast<Register>("F"#!add(Index, 1)#"_F");
    def "F" # Index # "_F" # !add(Index, 1) # "_FPair"
        : RISCVRegWithSubRegs<Index, Reg0.AsmName, [Reg0, Reg1], Reg0.AltNames> {
      let SubRegIndices = [sub_fpr32_g2_0, sub_fpr32_g2_1];
      let CoveredBySubRegs = 1;
    }
  }
}

//===----------------------------------------------------------------------===//
// Group-4 FPR32 tuples (F0..F3, F4..F7, ..., F28..F31)
//===----------------------------------------------------------------------===//

let RegAltNameIndices = [ABIRegAltName] in {
  foreach I = 0-7 in {
    defvar Index = !shl(I, 2);
    defvar Reg0 = !cast<Register>("F"#Index#"_F");
    defvar Reg1 = !cast<Register>("F"#!add(Index, 1)#"_F");
    defvar Reg2 = !cast<Register>("F"#!add(Index, 2)#"_F");
    defvar Reg3 = !cast<Register>("F"#!add(Index, 3)#"_F");
    def "F" # Index # "_F" # !add(Index, 1) # "_F" # !add(Index, 2) # "_F" # !add(Index, 3) # "_FQuad"
        : RISCVRegWithSubRegs<Index, Reg0.AsmName,
                              [Reg0, Reg1, Reg2, Reg3], Reg0.AltNames> {
      let SubRegIndices = [sub_fpr32_g4_0, sub_fpr32_g4_1, sub_fpr32_g4_2, sub_fpr32_g4_3];
      let CoveredBySubRegs = 1;
    }
  }
}

//===----------------------------------------------------------------------===//
// Group-8 FPR32 tuples (F0..F7, F8..F15, F16..F23, F24..F31)
//===----------------------------------------------------------------------===//

let RegAltNameIndices = [ABIRegAltName] in {
  foreach I = 0-3 in {
    defvar Index = !shl(I, 3);
    defvar Reg0 = !cast<Register>("F"#Index#"_F");
    defvar Reg1 = !cast<Register>("F"#!add(Index, 1)#"_F");
    defvar Reg2 = !cast<Register>("F"#!add(Index, 2)#"_F");
    defvar Reg3 = !cast<Register>("F"#!add(Index, 3)#"_F");
    defvar Reg4 = !cast<Register>("F"#!add(Index, 4)#"_F");
    defvar Reg5 = !cast<Register>("F"#!add(Index, 5)#"_F");
    defvar Reg6 = !cast<Register>("F"#!add(Index, 6)#"_F");
    defvar Reg7 = !cast<Register>("F"#!add(Index, 7)#"_F");
    def "F" # Index # "_F" # !add(Index, 1) # "_F" # !add(Index, 2) # "_F" # !add(Index, 3)
       # "_F" # !add(Index, 4) # "_F" # !add(Index, 5) # "_F" # !add(Index, 6) # "_F" # !add(Index, 7) # "_FOct"
        : RISCVRegWithSubRegs<Index, Reg0.AsmName,
                              [Reg0, Reg1, Reg2, Reg3, Reg4, Reg5, Reg6, Reg7],
                              Reg0.AltNames> {
      let SubRegIndices = [sub_fpr32_g8_0, sub_fpr32_g8_1, sub_fpr32_g8_2, sub_fpr32_g8_3,
                           sub_fpr32_g8_4, sub_fpr32_g8_5, sub_fpr32_g8_6, sub_fpr32_g8_7];
      let CoveredBySubRegs = 1;
    }
  }
}

//===----------------------------------------------------------------------===//
// Register classes
//===----------------------------------------------------------------------===//

// The vector type of each integer group has XLen lanes. A register class's
// first type is the one an inline-asm operand bound to it ("cg") is copied
// in, so it must be the HwMode's own type, not the other XLen's.
def XLenG2VT : ValueTypeByHwMode<[RV32, RV64], [v2i32, v2i64]>;
def XLenG4VT : ValueTypeByHwMode<[RV32, RV64], [v4i32, v4i64]>;
def XLenG8VT : ValueTypeByHwMode<[RV32, RV64], [v8i32, v8i64]>;

//===----------------------------------------------------------------------===//
// Register tuples above x31 (Vortex register windows)
//===----------------------------------------------------------------------===//
//
// An instruction field names one register of a 32-register window, so a group
// operand (a wide or matrix access, a TCU fragment) names its first register
// and the group must lie in that register's window: a tuple never straddles a
// 32-register boundary. Like the RVV register groups (VRM2/4/8) and the AMDGPU
// VGPR tuples, the tuples are synthesized by RegisterTuples, and take their
// encoding (8 bits, the window above the field) from their first register.
// Pairs and quads are aligned to their size; octets exist at every even base
// of a window (GPRG8A2), the 8-aligned ones forming GPRG8. Those of the
// windows -riscv-vortex-max-regs does not reach are reserved with their
// registers.

// Asm names of the tuples synthesized from Regs: the name of the first
// register of each.
class VortexTupleNames<int First, int Last, int Step> {
  list<string> Names = !foreach(I, !range(First, !add(Last, 1), Step), "x" # I);
}

def GPRHiPairs : RegisterTuples<[sub_gpr_even, sub_gpr_odd],
    [(decimate (sequence "X%u", 32, 255), 2),
     (decimate (sequence "X%u", 33, 255), 2)],
    VortexTupleNames<32, 254, 2>.Names>;

def GPRHiQuads : RegisterTuples<VortexTupleLanes<4>.Idx,
    !foreach(L, !range(4), (decimate (sequence "X%u", !add(32, L), 255), 4)),
    VortexTupleNames<32, 252, 4>.Names>;

// The quads of window W (1..7) at a base of 2 mod 4, 32W+2 .. 32W+26: a TCU
// A fragment of an XLEN-64 core, which packs two words per register.
foreach W = 1-7 in
def GPRHiQuadsA2W#W : RegisterTuples<VortexTupleLanes<4>.Idx,
    !foreach(L, !range(4), (decimate (sequence "X%u", !add(!mul(32, W), 2, L),
                                               !add(!mul(32, W), 26, L)), 4)),
    VortexTupleNames<!add(!mul(32, W), 2), !add(!mul(32, W), 26), 4>.Names>;

defvar GPRHiQuadsA2 = (add GPRHiQuadsA2W1, GPRHiQuadsA2W2, GPRHiQuadsA2W3,
                           GPRHiQuadsA2W4, GPRHiQuadsA2W5, GPRHiQuadsA2W6,
                           GPRHiQuadsA2W7);

// The octets of window W (1..7) at every even base 32W .. 32W+24.
foreach W = 1-7 in
def GPRHiOcts#W : RegisterTuples<VortexTupleLanes<8>.Idx,
    !foreach(L, !range(8), (decimate (sequence "X%u", !add(!mul(32, W), L),
                                               !add(!mul(32, W), 31)), 2)),
    VortexTupleNames<!mul(32, W), !add(!mul(32, W), 24), 2>.Names>;

// The 8-aligned octets above x31: every fourth even base of each window.
defvar GPRHiOctsAligned = (add (decimate GPRHiOcts1, 4), (decimate GPRHiOcts2, 4),
                               (decimate GPRHiOcts3, 4), (decimate GPRHiOcts4, 4),
                               (decimate GPRHiOcts5, 4), (decimate GPRHiOcts6, 4),
                               (decimate GPRHiOcts7, 4));
defvar GPRHiOctsAll = (add GPRHiOcts1, GPRHiOcts2, GPRHiOcts3, GPRHiOcts4,
                           GPRHiOcts5, GPRHiOcts6, GPRHiOcts7);

// The tuples of 16 and 32 registers (WGMMA accumulators, whole windows),
// aligned to their size: x16..x31 and those above x31. A tuple takes the
// fields of its first register, and one starting at x0 would be a constant
// register (the call-preserved masks would then keep every register of it);
// it holds x0 and sp, so no instruction could name it anyway.
def GPRTuples16 : RegisterTuples<VortexTupleLanes<16>.Idx,
    !foreach(L, !range(16), (decimate (sequence "X%u", !add(16, L), 255), 16)),
    VortexTupleNames<16, 240, 16>.Names>;
def GPRTuples32 : RegisterTuples<VortexTupleLanes<32>.Idx,
    !foreach(L, !range(32), (decimate (sequence "X%u", !add(32, L), 255), 32)),
    VortexTupleNames<32, 224, 32>.Names>;

// The group classes that reach above x31 generate no pressure sets of their
// own (as the AMDGPU tuple classes): their units are GPR units, and sets
// synthesized from them would move the GPR pressure limits the schedulers use.
//
// A group class lists window 0 first, then x32 up, as GPR and GPRF32 do.

// The group classes take the f32 vectors too, which Zfinx keeps in them (the
// lanes are the registers' sub_32); the XLen vector comes first, the type of
// an inline-asm operand bound to the class ("cg").

// GPRG2 — even-aligned pairs. Window 0 has the registers of upstream GPRPair.
// Carries v2i32 on RV32 (2 × 32b) and v2i64 on RV64 (2 × 64b).
let RegInfos = XLenPairRI in {
def GPRG2 : RISCVRegisterClass<[XLenG2VT, v2f32], 64, (add GPRPair, GPRHiPairs)> {
  let GeneratePressureSet = 0;
}
// Window 0 only: inline-asm operands, which run in window 0.
def GPRG2Lo : RISCVRegisterClass<[XLenG2VT, v2f32], 64, (add GPRPair)>;
}

defvar GPRLoQuads = (add
    X8_X9_X10_X11,
    X12_X13_X14_X15,
    X16_X17_X18_X19,
    X20_X21_X22_X23,
    X24_X25_X26_X27,
    X28_X29_X30_X31,
    X4_X5_X6_X7,
    X0_X1_X2_X3
);

// GPRG4 — 4-aligned tuple of 4 XLen regs. Carries v4i32 on RV32, v4i64 on RV64.
// Allocation order: caller-save groups first, then callee-save.
let RegInfos = XLenG4RI in {
def GPRG4 : RISCVRegisterClass<[XLenG4VT, v4f32], 128, (add GPRLoQuads, GPRHiQuads)> {
  let GeneratePressureSet = 0;
}
def GPRG4Lo : RISCVRegisterClass<[XLenG4VT, v4f32], 128, GPRLoQuads>;
// GPRG4A2 adds the quads at a base of 2 mod 4 above x31 (an XLEN-64 TCU A
// fragment): the class that copies and spills every quad.
def GPRG4A2 : RISCVRegisterClass<[XLenG4VT, v4f32], 128,
                                 (add GPRLoQuads, GPRHiQuads, GPRHiQuadsA2)> {
  let GeneratePressureSet = 0;
}
}

defvar GPRLoOcts = (add
    X8_X9_X10_X11_X12_X13_X14_X15,
    X16_X17_X18_X19_X20_X21_X22_X23,
    X24_X25_X26_X27_X28_X29_X30_X31,
    X0_X1_X2_X3_X4_X5_X6_X7
);

// GPRG8 — 8-aligned tuple of 8 XLen regs. Carries v8i32 on RV32, v8i64 on RV64.
// GPRG8A2 adds the octets at the other even bases above x31, for operands that
// name a group at any even register of a window (a TCU fragment).
let RegInfos = XLenG8RI in {
def GPRG8 : RISCVRegisterClass<[XLenG8VT, v8f32], 256, (add GPRLoOcts, GPRHiOctsAligned)> {
  let GeneratePressureSet = 0;
}
def GPRG8Lo : RISCVRegisterClass<[XLenG8VT, v8f32], 256, GPRLoOcts>;
def GPRG8A2 : RISCVRegisterClass<[XLenG8VT, v8f32], 256, (add GPRLoOcts, GPRHiOctsAll)> {
  let GeneratePressureSet = 0;
}
}

// GPRG16, GPRG32 — tuples of 16 and 32 XLen registers, window 0 (x16..x31,
// which holds ABI registers) last. No value type is legal in them; they hold
// the operands of that size of the instructions that name them (WGMMA
// accumulators).
let GeneratePressureSet = 0 in {
let RegInfos = XLenG16RI in
def GPRG16 : RISCVRegisterClass<[untyped], 512, (rotl GPRTuples16, 1)>;
let RegInfos = XLenG32RI in
def GPRG32 : RISCVRegisterClass<[untyped], 1024, (add GPRTuples32)>;
}

// The FPR groups spill as one flw/fsw per register (like the GPR groups'
// XLen accesses), so their spill slots need only 4-byte alignment; a larger
// one would require stack realignment after the frame pointer was decided.

// FPRG2 — 2-aligned tuple of 2 FPR32 regs. Carries v2f32.
def FPRG2 : RISCVRegisterClass<[v2f32], 32, (add
    F10_F11_FPair, F12_F13_FPair, F14_F15_FPair,
    F0_F1_FPair, F2_F3_FPair, F4_F5_FPair, F6_F7_FPair,
    F16_F17_FPair, F28_F29_FPair, F30_F31_FPair,
    F8_F9_FPair, F18_F19_FPair, F20_F21_FPair, F22_F23_FPair,
    F24_F25_FPair, F26_F27_FPair
)>;

// FPRG4 — 4-aligned tuple of 4 FPR32 regs. Carries v4f32.
def FPRG4 : RISCVRegisterClass<[v4f32], 32, (add
    F8_F9_F10_F11_FQuad, F12_F13_F14_F15_FQuad,
    F16_F17_F18_F19_FQuad, F20_F21_F22_F23_FQuad,
    F24_F25_F26_F27_FQuad, F28_F29_F30_F31_FQuad,
    F0_F1_F2_F3_FQuad, F4_F5_F6_F7_FQuad
)>;

// FPRG8 — 8-aligned tuple of 8 FPR32 regs. Carries v8f32.
def FPRG8 : RISCVRegisterClass<[v8f32], 32, (add
    F8_F9_F10_F11_F12_F13_F14_F15_FOct,
    F16_F17_F18_F19_F20_F21_F22_F23_FOct,
    F24_F25_F26_F27_F28_F29_F30_F31_FOct,
    F0_F1_F2_F3_F4_F5_F6_F7_FOct
)>;

//===----------------------------------------------------------------------===//
// The tensor-core group at fixed registers
//===----------------------------------------------------------------------===//
//
// The group the tensor core names itself: the WGMMA register A fragment at
// x56..x59. One tuple, so the operand pins that group; RISCVRegisterInfo
// inflates a value away from the instruction to the whole class (GPRG4).
let GeneratePressureSet = 0, RegInfos = XLenG4RI in
def GPRG4X56 : RISCVRegisterClass<[XLenG4VT, v4f32], 128,
                                  (trunc (shl GPRHiQuads, 6), 1)>;
// On XLEN 64 the fragment packs two words per register: x56..x57.
let GeneratePressureSet = 0, RegInfos = XLenPairRI in
def GPRG2X56 : RISCVRegisterClass<[XLenG2VT, v2f32], 64,
                                  (trunc (shl GPRHiPairs, 12), 1)>;
