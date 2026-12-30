//===-- RISCVSchedVortex.td - Vortex GPU scheduling model --*- tablegen -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// Vortex GPU core (https://github.com/vortexgpgpu/vortex), default
// configuration of VX_config.toml.
//
// The scheduler models one warp: it issues in order, IssueWidth 1, and the
// model is in order (MicroOpBufferSize = 0), so the scheduler fills a latency
// with independent work before it lets the warp stall. A warp does not issue
// every cycle, though: it fetches its next instruction only once the last one
// is decoded, so a warp running alone issues one instruction every ~5.5
// cycles, and with other warps sharing the issue port, less often. So the
// unit of every latency below is that issue slot, not the cycle: a latency is
// the issue-to-issue distance from an instruction to its first dependent
// one, in slots of a warp running alone, rounded. In cycles the model would
// put a dependent ALU operation right behind its producer (where it waits
// ~3.5 cycles) and a load's use 24 instructions later (where 4 cover it),
// and the scheduler would pack dependent ALU chains and stretch the lifetimes
// of loaded values for nothing.
//
// Measured on SimX and on rtlsim (the same cycles, to the cycle), default
// configuration, one warp and one thread: each kind of instruction in a chain
// of 16 dependent ones, looped 256 times, the cycles per instruction against
// a chain of independent ones (5.45 cycles a slot at XLEN 32 and 64).
// Issue-to-issue distance in cycles / slots:
//
//                           XLEN 32         XLEN 64
//   independent             5.45 / 1        5.45 / 1
//   integer ALU, compare    9.0  / 1.65     9.0  / 1.65   -> 2
//   CSR read -> use         7.7  / 1.4      7.7  / 1.4    -> 1
//   multiply                11.8 / 2.2      14.7 / 2.7    -> 2 / 3
//   multiply high           11.8 / 2.2      15.7 / 2.9    -> 2 / 3
//   divide / remainder      41.3 / 7.6      75.3 / 13.8   -> 8 / 14
//   FP add, mul, FMA        15.5 / 2.85     19.3 / 3.55   -> 3 / 4
//   FP divide, sqrt         24.3 / 4.5      39.3 / 7.2    -> 4 / 7
//   FP min/max, sign, cmp   9.9  / 1.8      9.9  / 1.8    -> 2
//   FP <-> integer convert  12.7 / 2.3      13.6 / 2.5    -> 2
//   load -> use, L1 hit     21.8 / 4.0      22.8 / 4.2
//   load -> use, expected   23.1 / 4.2      24.1 / 4.4    -> 4 / 5
//
// A load's expected latency weighs in the L1 misses: on SimX a miss adds ~26
// cycles to the load (37.6 against 11.5 cycles of LSU latency with all
// misses and with all hits), and the data cache read hit rate over 31
// regression and OpenCL kernels has a median of 95 % (97 % without the
// tensor kernels, whose staging loads stream through it), so a load costs
// 0.05 x 26 = ~1.3 cycles more than a hit. Shared memory (LMEM) loads take
// 18.8 / 19.8 cycles (3.5 / 3.6 slots) and never miss; they are not told
// apart from global loads here. At XLEN 64 the expected 4.4 slots sit near
// the rounding boundary: an L1 hit takes a cycle more than at XLEN 32, and
// the latency-bound GEMM and GEMV loops, which hit 93 % of the time, pay 4.5
// slots. Measured over the regression and OpenCL kernels at XLEN 64, 5 slots
// beat 4, so XLEN 64 keeps 5.
//
// The transcendental unit (TFU, SFU 2 + 9 cycles behind it) is not in the
// probe; its slots follow the same issue-to-issue rule: its 11 cycles plus
// the 7.5 cycles an FMA chain spends beyond the FMA's own 8-cycle pipeline
// (15.5 - 8, the issue, operand and writeback overhead of a dependent pair),
// (11 + 7.5) / 5.45 = 3.4 slots. MULW at XLEN 64 takes one pass through the
// 32-bit multiplier, as a multiply does at XLEN 32 (11.8 cycles, 2.2 slots),
// so it keeps two slots; the probe does not time it at XLEN 64.
// The divider takes one operation at a time, so it is held for its latency.
//
// An AMO (amoadd, amoswap, ..., the Vortex 64-bit pair AMOs) issues as an
// alignment check that stalls the warp until it resolves, then the memory
// operation. The same probe (SimX and rtlsim, the same cycles) times a run of
// independent AMOs (rd = x0) at 16.0 cycles each, 2.9 slots, to global or
// shared memory, XLEN 32 and 64 alike; with an independent ALU operation
// after each AMO, a pair takes 22.7 cycles (16.0 + 6.7), and with two, 29.6.
// One warp pays that whatever the order. The cost of the order is in the
// other warps: code after a barrier runs in every warp at once, and a run of
// AMOs to shared counters then queues each warp behind the others. So AMOs
// are spaced 3 slots apart on a resource of their own (AMO), and the
// scheduler puts independent work between two AMOs, where the other warps'
// AMOs drain, rather than ahead of them. The AMO takes one LSU slot, as a
// load, store, LR or SC does.
//
// Rounding to whole slots makes latencies that differ by up to a slot equal
// (an ALU pair, 2 x 1.65, ties with a load, 4.2), and the scheduler then
// breaks the tie with clustering or source order. A finer model (latencies
// in half slots, each instruction taking two units of issue) would tell
// them apart; that is future work, as it moves most schedules.
//
//===----------------------------------------------------------------------===//

class VortexModelBase : SchedMachineModel {
  let MicroOpBufferSize = 0;
  let IssueWidth = 1;
  let CompleteModel = false;
  let PostRAScheduler = false;
  let UnsupportedFeatures = [HasStdExtZbkb, HasStdExtZbkc, HasStdExtZbkx,
                             HasStdExtZcmt, HasStdExtZknd, HasStdExtZkne,
                             HasStdExtZknh, HasStdExtZksed, HasStdExtZksh,
                             HasStdExtZkr, HasVInstructions, HasVInstructionsI64];
}

// Slots from a load's issue to the issue of an instruction using its data,
// expected over the L1 hits and misses (see above). XLEN 64 is tuned, not
// rounded: the measured 4.4 slots would round to 4, but 5 slots ran faster
// on the regression and OpenCL kernels, the latency-bound loops paying 4.5
// slots. A re-measurement should keep 5 unless a benchmark run says
// otherwise.
def VortexRV32Model : VortexModelBase { let LoadLatency = 4; }
def VortexRV64Model : VortexModelBase { let LoadLatency = 5; }

// One issue port per functional unit class (the warp issues one instruction a
// slot); the divider takes one operation at a time.
foreach M = ["VortexRV32", "VortexRV64"] in {
let SchedModel = !cast<SchedMachineModel>(M # "Model") in {
let BufferSize = 0 in {
def M # "ALU" : ProcResource<1>;
def M # "LSU" : ProcResource<1>;
def M # "FPU" : ProcResource<1>;
def M # "SFU" : ProcResource<1>;
def M # "AMO" : ProcResource<1>;
}
let BufferSize = 1 in {
def M # "MUL" : ProcResource<1>;
def M # "DIV" : ProcResource<1>;
def M # "FDIV" : ProcResource<1>;
}
}
}

multiclass VortexSched<SchedMachineModel M, int XLen, ProcResource ALU,
                       ProcResource LSU, ProcResource FPU, ProcResource SFU,
                       ProcResource MUL, ProcResource DIV, ProcResource FDIV,
                       ProcResource AMO> {
defvar Rv64 = !eq(XLen, 64);
// Issue slots, see the table above.
defvar AluLat = 2;
defvar CsrLat = 1;
defvar Mul32Lat = 2;
defvar MulLat = !if(Rv64, 3, 2);
defvar DivLat = !if(Rv64, 14, 8);
defvar FmaLat = !if(Rv64, 4, 3);
defvar FDivLat = !if(Rv64, 7, 4);
defvar FCvtLat = 2;
defvar FNcpLat = 2;
defvar TfuLat = 3;
defvar AmoSlots = 3;

let SchedModel = M in {

let Latency = AluLat in {
def : WriteRes<WriteJmp, [ALU]>;
def : WriteRes<WriteJal, [ALU]>;
def : WriteRes<WriteJalr, [ALU]>;

def : WriteRes<WriteIALU32, [ALU]>;
def : WriteRes<WriteIALU, [ALU]>;
def : WriteRes<WriteShiftImm32, [ALU]>;
def : WriteRes<WriteShiftImm, [ALU]>;
def : WriteRes<WriteShiftReg32, [ALU]>;
def : WriteRes<WriteShiftReg, [ALU]>;
}

// MUL and MULH share a class; at XLEN 64 they take two or three passes
// through the 32-bit multiplier, MULW one. The unit is held for one slot, the
// default, not one per pass: three passes take less than a slot.
def : WriteRes<WriteIMul32, [MUL]> { let Latency = Mul32Lat; }
def : WriteRes<WriteIMul, [MUL]> { let Latency = MulLat; }

let Latency = DivLat, ReleaseAtCycles = [DivLat] in {
def : WriteRes<WriteIDiv32, [DIV]>;
def : WriteRes<WriteIDiv, [DIV]>;
def : WriteRes<WriteIRem32, [DIV]>;
def : WriteRes<WriteIRem, [DIV]>;
}

def : WriteRes<WriteSTB, [LSU]>;
def : WriteRes<WriteSTH, [LSU]>;
def : WriteRes<WriteSTW, [LSU]>;
def : WriteRes<WriteSTD, [LSU]>;
def : WriteRes<WriteFST32, [LSU]>;
def : WriteRes<WriteFST64, [LSU]>;
def : WriteRes<WriteAtomicSTW, [LSU]>;
def : WriteRes<WriteAtomicSTD, [LSU]>;

let Latency = M.LoadLatency in {
def : WriteRes<WriteLDB, [LSU]>;
def : WriteRes<WriteLDH, [LSU]>;
def : WriteRes<WriteLDW, [LSU]>;
def : WriteRes<WriteLDD, [LSU]>;
def : WriteRes<WriteFLD32, [LSU]>;
def : WriteRes<WriteFLD64, [LSU]>;
def : WriteRes<WriteAtomicLDW, [LSU]>;
def : WriteRes<WriteAtomicLDD, [LSU]>;
// AMOs are AmoSlots apart: see the AMO note at the top.
let ReleaseAtCycles = [1, AmoSlots] in {
def : WriteRes<WriteAtomicW, [LSU, AMO]>;
def : WriteRes<WriteAtomicD, [LSU, AMO]>;
}
}

let Latency = FmaLat in {
def : WriteRes<WriteFAdd32, [FPU]>;
def : WriteRes<WriteFAdd64, [FPU]>;
def : WriteRes<WriteFMul32, [FPU]>;
def : WriteRes<WriteFMul64, [FPU]>;
def : WriteRes<WriteFMA32, [FPU]>;
def : WriteRes<WriteFMA64, [FPU]>;
}

let Latency = FNcpLat in {
def : WriteRes<WriteFSGNJ32, [FPU]>;
def : WriteRes<WriteFSGNJ64, [FPU]>;
def : WriteRes<WriteFMinMax32, [FPU]>;
def : WriteRes<WriteFMinMax64, [FPU]>;
def : WriteRes<WriteFClass32, [FPU]>;
def : WriteRes<WriteFClass64, [FPU]>;
def : WriteRes<WriteFCmp32, [FPU]>;
def : WriteRes<WriteFCmp64, [FPU]>;
def : WriteRes<WriteFMovF32ToI32, [FPU]>;
def : WriteRes<WriteFMovI32ToF32, [FPU]>;
def : WriteRes<WriteFMovF64ToI64, [FPU]>;
def : WriteRes<WriteFMovI64ToF64, [FPU]>;
}

let Latency = FCvtLat in {
def : WriteRes<WriteFCvtI32ToF32, [FPU]>;
def : WriteRes<WriteFCvtI32ToF64, [FPU]>;
def : WriteRes<WriteFCvtI64ToF32, [FPU]>;
def : WriteRes<WriteFCvtI64ToF64, [FPU]>;
def : WriteRes<WriteFCvtF32ToI32, [FPU]>;
def : WriteRes<WriteFCvtF32ToI64, [FPU]>;
def : WriteRes<WriteFCvtF64ToI32, [FPU]>;
def : WriteRes<WriteFCvtF64ToI64, [FPU]>;
def : WriteRes<WriteFCvtF32ToF64, [FPU]>;
def : WriteRes<WriteFCvtF64ToF32, [FPU]>;
}

// The FP32 divide/square-root unit is pipelined (one batch of lanes a
// cycle); its latency is what matters here.
let Latency = FDivLat in {
def : WriteRes<WriteFDiv32, [FDIV]>;
def : WriteRes<WriteFDiv64, [FDIV]>;
def : WriteRes<WriteFSqrt32, [FDIV]>;
def : WriteRes<WriteFSqrt64, [FDIV]>;
}

def : WriteRes<WriteCSR, [SFU]> { let Latency = CsrLat; }
def : WriteRes<WriteVXTFU, [SFU]> { let Latency = TfuLat; }
def : WriteRes<WriteNop, []>;

def : InstRW<[WriteIALU], (instrs COPY)>;

def : ReadAdvance<ReadJmp, 0>;
def : ReadAdvance<ReadJalr, 0>;
def : ReadAdvance<ReadCSR, 0>;
def : ReadAdvance<ReadStoreData, 0>;
def : ReadAdvance<ReadMemBase, 0>;
def : ReadAdvance<ReadIALU, 0>;
def : ReadAdvance<ReadIALU32, 0>;
def : ReadAdvance<ReadShiftImm, 0>;
def : ReadAdvance<ReadShiftImm32, 0>;
def : ReadAdvance<ReadShiftReg, 0>;
def : ReadAdvance<ReadShiftReg32, 0>;
def : ReadAdvance<ReadIDiv, 0>;
def : ReadAdvance<ReadIDiv32, 0>;
def : ReadAdvance<ReadIRem, 0>;
def : ReadAdvance<ReadIRem32, 0>;
def : ReadAdvance<ReadIMul, 0>;
def : ReadAdvance<ReadIMul32, 0>;
def : ReadAdvance<ReadAtomicWA, 0>;
def : ReadAdvance<ReadAtomicWD, 0>;
def : ReadAdvance<ReadAtomicDA, 0>;
def : ReadAdvance<ReadAtomicDD, 0>;
def : ReadAdvance<ReadAtomicLDW, 0>;
def : ReadAdvance<ReadAtomicLDD, 0>;
def : ReadAdvance<ReadAtomicSTW, 0>;
def : ReadAdvance<ReadAtomicSTD, 0>;
def : ReadAdvance<ReadFStoreData, 0>;
def : ReadAdvance<ReadFMemBase, 0>;
def : ReadAdvance<ReadFAdd32, 0>;
def : ReadAdvance<ReadFAdd64, 0>;
def : ReadAdvance<ReadFMul32, 0>;
def : ReadAdvance<ReadFMul64, 0>;
def : ReadAdvance<ReadFMA32, 0>;
def : ReadAdvance<ReadFMA32Addend, 0>;
def : ReadAdvance<ReadFMA64, 0>;
def : ReadAdvance<ReadFMA64Addend, 0>;
def : ReadAdvance<ReadFDiv32, 0>;
def : ReadAdvance<ReadFDiv64, 0>;
def : ReadAdvance<ReadFSqrt32, 0>;
def : ReadAdvance<ReadFSqrt64, 0>;
def : ReadAdvance<ReadFCmp32, 0>;
def : ReadAdvance<ReadFCmp64, 0>;
def : ReadAdvance<ReadFSGNJ32, 0>;
def : ReadAdvance<ReadFSGNJ64, 0>;
def : ReadAdvance<ReadFMinMax32, 0>;
def : ReadAdvance<ReadFMinMax64, 0>;
def : ReadAdvance<ReadFCvtF32ToI32, 0>;
def : ReadAdvance<ReadFCvtF32ToI64, 0>;
def : ReadAdvance<ReadFCvtF64ToI32, 0>;
def : ReadAdvance<ReadFCvtF64ToI64, 0>;
def : ReadAdvance<ReadFCvtI32ToF32, 0>;
def : ReadAdvance<ReadFCvtI32ToF64, 0>;
def : ReadAdvance<ReadFCvtI64ToF32, 0>;
def : ReadAdvance<ReadFCvtI64ToF64, 0>;
def : ReadAdvance<ReadFCvtF32ToF64, 0>;
def : ReadAdvance<ReadFCvtF64ToF32, 0>;
def : ReadAdvance<ReadFMovF32ToI32, 0>;
def : ReadAdvance<ReadFMovI32ToF32, 0>;
def : ReadAdvance<ReadFMovF64ToI64, 0>;
def : ReadAdvance<ReadFMovI64ToF64, 0>;
def : ReadAdvance<ReadFClass32, 0>;
def : ReadAdvance<ReadFClass64, 0>;
def : ReadAdvance<ReadVXTFU, 0>;

defm : UnsupportedSchedV;
defm : UnsupportedSchedZabha;
defm : UnsupportedSchedZba;
defm : UnsupportedSchedZbb;
defm : UnsupportedSchedZbc;
defm : UnsupportedSchedZbs;
defm : UnsupportedSchedZbkb;
defm : UnsupportedSchedZbkx;
defm : UnsupportedSchedZfa;
defm : UnsupportedSchedZfhmin;
defm : UnsupportedSchedSFB;
defm : UnsupportedSchedXsfvcp;
defm : UnsupportedSchedZvk;
} // SchedModel = M
}

defm : VortexSched<VortexRV32Model, 32, VortexRV32ALU, VortexRV32LSU,
                   VortexRV32FPU, VortexRV32SFU, VortexRV32MUL, VortexRV32DIV,
                   VortexRV32FDIV, VortexRV32AMO>;
defm : VortexSched<VortexRV64Model, 64, VortexRV64ALU, VortexRV64LSU,
                   VortexRV64FPU, VortexRV64SFU, VortexRV64MUL, VortexRV64DIV,
                   VortexRV64FDIV, VortexRV64AMO>;
