// RUN: not quantum-qasm -split-input-file %s 2>&1 | FileCheck %s --implicit-check-not=qpu.module

OPENQASM 2.0;
creg c[1]; reset c;
// CHECK: error: reset requires a quantum reference

// -----

OPENQASM 2.0;
creg c[1]; reset c[0];
// CHECK: error: reset requires a quantum reference

// -----

OPENQASM 2.0;
qreg q[2]; reset q[2];
// CHECK: error: index is outside the source extent
