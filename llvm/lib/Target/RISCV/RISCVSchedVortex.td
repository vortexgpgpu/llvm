//===-- RISCVSchedVortex.td - Vortex GPU scheduling model --*- tablegen -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// Vortex GPU core (https://github.com/vortexgpgpu/vortex), default
// configuration of VX_config.toml. A warp issues in order, one instruction a
// cycle; the latencies are the cycles from an instruction's execute stage to
// its result, against one for the integer ALU, as the RTL and SimX build them:
//
//   integer ALU, branches      1
//   multiply                   1 + LATENCY_IMUL (3); at XLEN 64 one more
//                              cycle, after 1 (MULW), 3 (MUL) or 4 (MULH)
//                              passes through the 32-bit multiplier
//   divide / remainder         1 + XLEN steps + 1 (iterative, one at a time;
//                              XLEN 64 adds a sign step on each side)
//   FP fused multiply-add      VX_CFG_FMA_LATENCY: 8 at FLEN 32, 12 with D
//   FP divide, square root     VX_CFG_FDIV/FSQRT_LATENCY: 17, 32 with D
//   FP conversions             VX_CFG_FCVT_LATENCY (5), plus 1 at XLEN 64
//   FP sign/min/max/compare    VX_CFG_FNCP_LATENCY (2)
//   CSR read (SFU)             2
//   transcendental (TFU)       SFU 2 + VX_TFU_LATENCY (9)
//   load, L1 hit               24, 25 at XLEN 64 (measured, see below)
//
// The default configuration ties FLEN to XLEN (no D at XLEN 32), so there is
// one model per XLEN. A warp issues in order and waits on its scoreboard for
// an operand that is not ready, so the model is in order (MicroOpBufferSize =
// 0): the scheduler fills a latency with independent work before it lets the
// warp stall, the register pressure heuristics still ordering the ready
// instructions. Other warps hide some of the stall; the model keeps the
// latencies of one warp running alone.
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

// Cycles from a load's issue to the issue of an instruction using its data,
// on an L1 data cache hit: a chain of dependent loads in a 4 KiB footprint
// (tests/regression/chase) issues one load every 24 cycles at XLEN 32 and
// every 25 at XLEN 64 (one more address stage), on SimX and on rtlsim, in the
// default configuration.
def VortexRV32Model : VortexModelBase { let LoadLatency = 24; }
def VortexRV64Model : VortexModelBase { let LoadLatency = 25; }

// One issue port per functional unit class (the warp scheduler issues one
// instruction a cycle); at XLEN 64 a multiply holds the multiplier for each of
// its passes, and the divider takes one operation at a time.
foreach M = ["VortexRV32", "VortexRV64"] in {
let SchedModel = !cast<SchedMachineModel>(M # "Model") in {
let BufferSize = 0 in {
def M # "ALU" : ProcResource<1>;
def M # "LSU" : ProcResource<1>;
def M # "FPU" : ProcResource<1>;
def M # "SFU" : ProcResource<1>;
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
                       ProcResource MUL, ProcResource DIV, ProcResource FDIV> {
defvar Rv64 = !eq(XLen, 64);
defvar Mul32Lat = !if(Rv64, 5, 4);
defvar MulPasses = !if(Rv64, 3, 1);
defvar DivLat = !if(Rv64, 68, 34);
defvar FmaLat = !if(Rv64, 12, 8);
defvar FDivLat = !if(Rv64, 32, 17);
defvar FCvtLat = !if(Rv64, 6, 5);

let SchedModel = M in {

def : WriteRes<WriteJmp, [ALU]>;
def : WriteRes<WriteJal, [ALU]>;
def : WriteRes<WriteJalr, [ALU]>;

def : WriteRes<WriteIALU32, [ALU]>;
def : WriteRes<WriteIALU, [ALU]>;
def : WriteRes<WriteShiftImm32, [ALU]>;
def : WriteRes<WriteShiftImm, [ALU]>;
def : WriteRes<WriteShiftReg32, [ALU]>;
def : WriteRes<WriteShiftReg, [ALU]>;

// MULH takes one pass more than MUL at XLEN 64; they share a class.
def : WriteRes<WriteIMul32, [MUL]> { let Latency = Mul32Lat; }
def : WriteRes<WriteIMul, [MUL]> {
  let Latency = !add(Mul32Lat, !sub(MulPasses, 1));
  let ReleaseAtCycles = [MulPasses];
}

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
def : WriteRes<WriteAtomicW, [LSU]>;
def : WriteRes<WriteAtomicD, [LSU]>;
def : WriteRes<WriteAtomicLDW, [LSU]>;
def : WriteRes<WriteAtomicLDD, [LSU]>;
}

let Latency = FmaLat in {
def : WriteRes<WriteFAdd32, [FPU]>;
def : WriteRes<WriteFAdd64, [FPU]>;
def : WriteRes<WriteFMul32, [FPU]>;
def : WriteRes<WriteFMul64, [FPU]>;
def : WriteRes<WriteFMA32, [FPU]>;
def : WriteRes<WriteFMA64, [FPU]>;
}

let Latency = 2 in {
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

def : WriteRes<WriteCSR, [SFU]> { let Latency = 2; }
def : WriteRes<WriteVXTFU, [SFU]> { let Latency = 11; }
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
                   VortexRV32FDIV>;
defm : VortexSched<VortexRV64Model, 64, VortexRV64ALU, VortexRV64LSU,
                   VortexRV64FPU, VortexRV64SFU, VortexRV64MUL, VortexRV64DIV,
                   VortexRV64FDIV>;
