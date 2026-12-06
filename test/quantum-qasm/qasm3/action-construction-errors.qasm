// RUN: not quantum-qasm -split-input-file %s 2>&1 | FileCheck %s --implicit-check-not=qpu.module

OPENQASM 3.0;
reset missing;
// CHECK: error: identifier 'missing' is not visible in this scope

// -----

OPENQASM 3.0;
qubit q;
barrier q, missing;
// CHECK: error: identifier 'missing' is not visible in this scope

// -----

OPENQASM 3.0;
qubit[2] q;
reset q[1ns];
// CHECK: error: timing literals are not supported

// -----

// A failure after a successfully constructed operand must propagate.
OPENQASM 3.0;
qubit[2] q;
barrier q, q[1ns];
// CHECK: error: timing literals are not supported
