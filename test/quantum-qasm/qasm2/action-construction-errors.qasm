// RUN: not quantum-qasm -split-input-file %s 2>&1 | FileCheck %s --implicit-check-not=qpu.module

OPENQASM 2.0;
reset missing;
// CHECK: error: identifier 'missing' is not visible in this scope

// -----

OPENQASM 2.0;
qreg q[1];
barrier q, missing;
// CHECK: error: identifier 'missing' is not visible in this scope
