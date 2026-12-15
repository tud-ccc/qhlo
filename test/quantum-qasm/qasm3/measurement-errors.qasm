// RUN: not quantum-qasm -split-input-file %s 2>&1 | FileCheck %s --implicit-check-not=qpu.module

OPENQASM 3.0;
qubit[2] q; bit c; measure q[2] -> c;
// CHECK: error: index is outside the source extent

// -----

OPENQASM 3.0;
qubit q; bit[2] c; measure q -> c[2];
// CHECK: error: index is outside the source extent

// -----

OPENQASM 3.0;
qubit[2] q; bit[2] c; measure q[0:0:1] -> c;
// CHECK: error: range step cannot be zero

// -----

OPENQASM 3.0;
qubit[2] q; bit c; measure q -> c;
// CHECK: error: measurement source and destination shapes must match

// -----

OPENQASM 3.0;
qubit q; bit[1] c; c = measure q;
// CHECK: error: measurement source and destination shapes must match

// -----

OPENQASM 3.0;
qubit[1] q; bit c; c = measure q;
// CHECK: error: measurement source and destination shapes must match

// -----

OPENQASM 3.0;
qubit[2] q; bit[3] c = measure q;
// CHECK: error: measurement source and destination shapes must match

// -----

OPENQASM 3.0;
qubit[2] q; bit[3] c; c = measure q;
// CHECK: error: measurement source and destination shapes must match

// -----

OPENQASM 3.0;
qubit q; bool c = measure q;
// CHECK: error: measurement destination must have bit type

// -----

OPENQASM 3.0;
qubit q; uint[1] c; measure q -> c;
// CHECK: error: measurement destination must have bit type

// -----

OPENQASM 3.0;
qubit q; const bit c = measure q;
// CHECK: error: constant initializer depends on runtime values

// -----

OPENQASM 3.0;
qubit q; const bit c = 0; c = measure q;
// CHECK: error: assignment target is not writable classical storage

// -----

OPENQASM 3.0;
qubit q; const bit[2] c = "00"; measure q -> c[0];
// CHECK: error: assignment target is not writable classical storage

// -----

OPENQASM 3.0;
qubit[2] q; int i; measure q[i];
// CHECK: error: runtime quantum indexing is not supported

// -----

OPENQASM 3.0;
bit c; measure c;
// CHECK: error: measurement requires quantum operands

// -----

OPENQASM 3.0;
qubit q; bit c; c += measure q;
// CHECK: error: measurement compound assignment is not supported

// -----

OPENQASM 3.0;
qubit q; bit c; c ^= measure q;
// CHECK: error: measurement compound assignment is not supported

// -----

OPENQASM 3.0;
qubit q; gate g a {} bit c; c = g() q;
// CHECK: error: gate applications do not produce expression values

// -----

OPENQASM 3.0;
qubit q; gate g a {} bit c; g() q -> c;
// CHECK: error: gate applications do not produce expression values

// -----

OPENQASM 3.0;
qubit q; float f; f = sin(1) q;
// CHECK: error: built-in functions do not accept quantum operands

// -----

OPENQASM 3.0;
qubit q; bit c; sin(1) q -> c;
// CHECK: error: built-in functions do not accept quantum operands

// -----

OPENQASM 3.0;
qubit q; bit c; measure q -> q;
// CHECK: error: assignment target is not writable classical storage

// -----

OPENQASM 3.0;
measure $0;
// CHECK: error: hardware qubit operands are not supported
