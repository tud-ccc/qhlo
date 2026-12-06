// RUN: not quantum-qasm -split-input-file %s 2>&1 | FileCheck %s --implicit-check-not=qpu.module

OPENQASM 3.0;
for int i in [0:2] {}
int n = i;
// CHECK: error: identifier 'i' is not visible in this scope

// -----

// The loop variable is not visible in its iterable.
OPENQASM 3.0;
for int i in [i:2] {}
// CHECK: error: identifier 'i' is not visible in this scope

// -----

OPENQASM 3.0;
for int i in [0:1ns] {}
// CHECK: error: timing literals are not supported

// -----

OPENQASM 3.0;
for int i in {0,1ns} {}
// CHECK: error: timing literals are not supported

// -----

OPENQASM 3.0;
for angle i in [0:2] {}
// CHECK: error: angle types are not supported yet

// -----

OPENQASM 3.0;
for int i in [0:2] reset $0;
// CHECK: error: hardware qubit operands are not supported

// -----

OPENQASM 3.0;
for int i in [0:2] {break;}
// CHECK: error: OpenQASM 3 construct 'break' is not supported

// -----

OPENQASM 3.0;
for int i in [0:2] {continue;}
// CHECK: error: OpenQASM 3 construct 'continue' is not supported
