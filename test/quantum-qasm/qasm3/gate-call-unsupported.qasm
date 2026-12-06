// RUN: not quantum-qasm -split-input-file %s 2>&1 | FileCheck %s --implicit-check-not=qpu.module

OPENQASM 3.0;
U(0,0,0)[20ns] $0;
// CHECK: error: gate-call durations are not supported

// -----

OPENQASM 3.0;
gphase(pi)[20ns];
// CHECK: error: gate-call durations are not supported

// -----

OPENQASM 3.0;
pow(1ns) @ U(0,0,0) $0;
// CHECK: error: timing literals are not supported
