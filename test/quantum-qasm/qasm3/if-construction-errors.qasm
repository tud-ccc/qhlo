// RUN: not quantum-qasm -split-input-file %s 2>&1 | FileCheck %s --implicit-check-not=qpu.module

OPENQASM 3.0;
if(1ns) {}
// CHECK: error: timing literals are not supported

// -----

OPENQASM 3.0;
if(true) reset $0;
// CHECK: error: hardware qubit operands are not supported

// -----

OPENQASM 3.0;
if(true) {} else reset $0;
// CHECK: error: hardware qubit operands are not supported

// -----

OPENQASM 3.0;
bool cond;
if(cond) int local;
int later = local;
// CHECK: error: identifier 'local' is not visible in this scope
