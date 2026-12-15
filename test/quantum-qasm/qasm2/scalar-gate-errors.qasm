// RUN: not quantum-qasm -split-input-file %s 2>&1 | FileCheck %s --implicit-check-not=qpu.module

OPENQASM 2.0;
qreg q[1];
U(0,0) q[0];
// CHECK: error: gate argument count does not match its signature

// -----

OPENQASM 2.0;
qreg q[2];
CX q[0],q[0];
// CHECK: error: gate operands must refer to distinct qubits

// -----

OPENQASM 2.0;
creg c[1];
U(0,0,0) c[0];
// CHECK: error: gate operand requires a quantum reference
