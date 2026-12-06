// RUN: not quantum-qasm -split-input-file %s 2>&1 | FileCheck %s --implicit-check-not=qpu.module

OPENQASM 3.0;
int a;
a = 1ns;
// CHECK: error: timing literals are not supported

// -----

OPENQASM 3.0;
array[int,2] a;
a[1ns] += 1;
// CHECK: error: timing literals are not supported

// -----

OPENQASM 3.0;
qubit[2] q;
bit c;
c = measure q[1ns];
// CHECK: error: timing literals are not supported

// -----

OPENQASM 3.0;
bit c;
c = measure $0;
// CHECK: error: hardware qubit operands are not supported

// -----

OPENQASM 3.0;
bit c;
c = f(1ns) q;
// CHECK: error: timing literals are not supported
