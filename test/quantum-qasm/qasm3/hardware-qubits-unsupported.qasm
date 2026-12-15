// RUN: not quantum-qasm -split-input-file %s 2>&1 | FileCheck %s --implicit-check-not=qpu.module

OPENQASM 3.0;
reset $0;
// CHECK: error: hardware qubit operands are not supported

// -----

OPENQASM 3.0;
barrier $1;
// CHECK: error: hardware qubit operands are not supported

// -----

OPENQASM 3.0;
measure $2;
// CHECK: error: hardware qubit operands are not supported

// -----

OPENQASM 3.0;
U(0,0,0) $3;
// CHECK: error: hardware qubit operands are not supported

// -----

// Hardware qubits must also be rejected through the literal-expression rule.
OPENQASM 3.0;
bit c = $4;
// CHECK: error: hardware qubit operands are not supported
