// RUN: not quantum-qasm -split-input-file %s 2>&1 | FileCheck %s --implicit-check-not=qpu.module

OPENQASM 3.0;
gate pair a,b {}
qubit[2] q; qubit[3] r; pair q,r;
// CHECK: error: broadcast register operands must have equal lengths

// -----

OPENQASM 3.0;
gate pair a,b {}
qubit[1] q; qubit[3] r; pair q,r;
// CHECK: error: broadcast register operands must have equal lengths

// -----

OPENQASM 3.0;
gate pair a,b {}
qubit[2] q; pair q;
// CHECK: error: gate argument count does not match its signature

// -----

OPENQASM 3.0;
gate pair a,b {}
qubit[3] q; pair q[0],q;
// CHECK: error: gate operands must refer to distinct qubits

// -----

OPENQASM 3.0;
gate pair a,b {}
qubit[3] q; let a=q; let b=a; pair a,b;
// CHECK: error: gate operands must refer to distinct qubits

// -----

OPENQASM 3.0;
gate pair a,b {}
qubit[3] q; let a=q[0:2]; let b=q[2:-1:0]; pair a,b;
// CHECK: error: gate operands must refer to distinct qubits

// -----

OPENQASM 3.0;
gate pair a,b {}
qubit[6] q; let a=q[{0,2,4}]; let b=q[{1,2,5}]; pair a,b;
// CHECK: error: gate operands must refer to distinct qubits

// -----

OPENQASM 3.0;
gate pair a,b {}
qubit[3] q; let a=q[0] ++ q[1]; let b=q[2] ++ q[1]; pair a,b;
// CHECK: error: gate operands must refer to distinct qubits
