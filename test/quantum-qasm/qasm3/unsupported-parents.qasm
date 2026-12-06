// RUN: not quantum-qasm -split-input-file %s 2>&1 | FileCheck %s --implicit-check-not=qpu.module

// Reject the parent before trying to resolve the child's include.
OPENQASM 3.0;
def f() {include "must-not-be-resolved.inc";}
// CHECK: error: OpenQASM 3 construct 'def' is not supported

// -----

OPENQASM 3.0;
box {include "must-not-be-resolved.inc";}
// CHECK: error: OpenQASM 3 construct 'box' is not supported

// -----

// An annotation must not disappear while its attached statement is built.
OPENQASM 3.0;
@tag
include "must-not-be-resolved.inc";
// CHECK: error: OpenQASM 3 construct '@tag' is not supported

// -----

OPENQASM 3.0;
return 1;
// CHECK: error: OpenQASM 3 construct 'return' is not supported

// -----

OPENQASM 3.0;
switch(1) {case 1 {reset $0;}}
// CHECK: error: OpenQASM 3 construct 'switch' is not supported

// -----

OPENQASM 3.0;
input int n;
// CHECK: error: OpenQASM 3 construct 'input' is not supported

// -----

OPENQASM 3.0;
extern f();
// CHECK: error: OpenQASM 3 construct 'extern' is not supported

// -----

OPENQASM 3.0;
1+2;
// CHECK: error: OpenQASM 3 construct '1' is not supported
