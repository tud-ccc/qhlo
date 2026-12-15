// RUN: not quantum-qasm -split-input-file %s 2>&1 | FileCheck %s --implicit-check-not=qpu.module

OPENQASM 2.0;
creg c[1]; barrier c;
// CHECK: error: barrier requires a quantum reference

// -----

OPENQASM 2.0;
qreg q[1]; creg c[1]; barrier q,c[0];
// CHECK: error: barrier requires a quantum reference

// -----

OPENQASM 2.0;
qreg q[1]; barrier q[1];
// CHECK: error: index is outside the source extent
