// RUN: not quantum-qasm -split-input-file %s 2>&1 | FileCheck %s --implicit-check-not=qpu.module

OPENQASM 2.0;
creg c[1]; measure c -> c;
// CHECK: error: measurement requires quantum operands

// -----

OPENQASM 2.0;
qreg q[2]; creg c[1]; measure q -> c;
// CHECK: error: measurement source and destination shapes must match

// -----

OPENQASM 2.0;
qreg q[1]; creg c[1]; measure q[0] -> c;
// CHECK: error: measurement source and destination shapes must match

// -----

OPENQASM 2.0;
qreg q[1]; creg c[1]; measure q -> c[0];
// CHECK: error: measurement source and destination shapes must match

// -----

OPENQASM 2.0;
qreg q[1]; creg c[1]; measure q[1] -> c[0];
// CHECK: error: index is outside the source extent

// -----

OPENQASM 2.0;
qreg q[1]; creg c[1]; measure q[0] -> q[0];
// CHECK: error: assignment target is not writable classical storage
