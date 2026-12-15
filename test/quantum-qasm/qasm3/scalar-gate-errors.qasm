// RUN: not quantum-qasm -split-input-file %s 2>&1 | FileCheck %s --implicit-check-not=qpu.module

OPENQASM 3.0;
qubit q;
U(0,0) q;
// CHECK: error: gate argument count does not match its signature

// -----

OPENQASM 3.0;
qubit q;
int f;
f q;
// CHECK: error: gate application requires a declared gate

// -----

OPENQASM 3.0;
bit c;
U(0,0,0) c;
// CHECK: error: gate operand requires a quantum reference

// -----

OPENQASM 3.0;
qubit q;
U(q,0,0) q;
// CHECK: error: incompatible implicit conversion

// -----

OPENQASM 3.0;
qubit[1] q;
qubit[2] r;
gate pair a,b {}
pair q,r;
// CHECK: error: broadcast register operands must have equal lengths

// -----

OPENQASM 3.0;
qubit q;
ctrl @ U(0,0,0) q;
// CHECK: error: gate argument count does not match its signature

// -----

OPENQASM 3.0;
qubit[4] q;
gate f a,b {}
f q[-1],q[3];
// CHECK: error: gate operands must refer to distinct qubits

// -----

OPENQASM 3.0;
gphase;
// CHECK: error: gate argument count does not match its signature
