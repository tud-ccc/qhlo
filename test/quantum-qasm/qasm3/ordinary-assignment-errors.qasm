// RUN: not quantum-qasm -split-input-file %s 2>&1 | FileCheck %s --implicit-check-not=qpu.module

OPENQASM 3.0;
const int n = 1;
n = 2;
// CHECK: error: assignment target is not writable classical storage

// -----

OPENQASM 3.0;
const bit[2] c = "01";
c[0] = true;
// CHECK: error: assignment target is not writable classical storage

// -----

OPENQASM 3.0;
qubit q;
qubit r;
q = r;
// CHECK: error: assignment target is not writable classical storage

// -----

OPENQASM 3.0;
bit[1] b;
bit c;
c = b;
// CHECK: error: incompatible implicit conversion

// -----

OPENQASM 3.0;
int[8] n;
n = 128;
// CHECK: error: integer initializer is outside the declared type's range

// -----

OPENQASM 3.0;
array[int,2] a;
array[int,3] b;
a = b;
// CHECK: error: incompatible implicit conversion

// -----

OPENQASM 3.0;
const int n = 1;
n += 1;
// CHECK: error: assignment target is not writable classical storage

// -----

OPENQASM 3.0;
qubit q;
bit b;
b = measure q;
// CHECK: error: measurement assignment validation is not implemented yet
