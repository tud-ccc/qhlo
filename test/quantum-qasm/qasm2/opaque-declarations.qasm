// RUN: not quantum-qasm -split-input-file %s 2>&1 | FileCheck %s --implicit-check-not=qpu.module

OPENQASM 2.0;
opaque g a;
// CHECK: error: opaque gate declarations are unsupported

// -----

OPENQASM 2.0;
opaque g(theta, phi) a, b;
// CHECK: error: opaque gate declarations are unsupported
