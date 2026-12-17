//===-- RISCVScheduleXVortex.td - Scheduling XVortex -------*- tablegen -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// This file describes the scheduling information for the Vortex extensions.
//
//===----------------------------------------------------------------------===//

/// Transcendental Function Unit (xvortextfu)
def WriteVXTFU : SchedWrite;
def ReadVXTFU  : SchedRead;

multiclass UnsupportedSchedXVortexTFU {
let Unsupported = true in {
def : WriteRes<WriteVXTFU, []>;

def : ReadAdvance<ReadVXTFU, 0>;
} // Unsupported = true
}
