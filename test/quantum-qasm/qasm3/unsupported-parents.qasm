// RUN: not quantum-qasm -split-input-file %s 2>&1 | FileCheck %s --implicit-check-not=qpu.module

// Subroutines construct their bodies and propagate include failures.
OPENQASM 3.0;
def f() {include "must-not-be-resolved.inc";}
// CHECK: error: could not resolve include 'must-not-be-resolved.inc'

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
// CHECK: error: return requires a subroutine body

// -----

OPENQASM 3.0;
switch(1) {case 1 {reset $0;}}
// CHECK: error: hardware qubit operands are not supported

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
// CHECK: error: unsupported expression action
