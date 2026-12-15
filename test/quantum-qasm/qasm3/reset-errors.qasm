// RUN: not quantum-qasm -split-input-file %s 2>&1 | FileCheck %s --implicit-check-not=qpu.module

OPENQASM 3.0;
bit c; reset c;
// CHECK: error: reset requires a quantum reference

// -----

OPENQASM 3.0;
qubit[2] q; reset q[2];
// CHECK: error: index is outside the source extent

// -----

OPENQASM 3.0;
qubit[2] q; int i; reset q[i];
// CHECK: error: runtime quantum indexing is not supported

// -----

OPENQASM 3.0;
qubit[2] q; reset q[0:0:1];
// CHECK: error: range step cannot be zero

// -----

OPENQASM 3.0;
gate g q {reset q;}
// CHECK: error: statement is not supported in a gate body

// -----

OPENQASM 3.0;
bit c; if (false) { reset c; }
// CHECK: error: reset requires a quantum reference

// -----

OPENQASM 3.0;
reset $0;
// CHECK: error: hardware qubit operands are not supported
