// RUN: not quantum-qasm -split-input-file %s 2>&1 | FileCheck %s --implicit-check-not=qpu.module

OPENQASM 3.0;
int runtime = 2;
const int n = runtime;
// CHECK: error: constant initializer depends on runtime values

// -----

OPENQASM 3.0;
const int[8] n = 128;
// CHECK: error: integer initializer is outside the declared type's range

// -----

// A named constant must participate in dimension evaluation.
OPENQASM 3.0;
const int n = 0;
qubit[n] q;
// CHECK: error: widths and dimensions must be positive integers

// -----

OPENQASM 3.0;
const int n = 1ns;
// CHECK: error: timing literals are not supported

// -----

OPENQASM 3.0;
const int n = n;
// CHECK: error: identifier 'n' is not visible in this scope
