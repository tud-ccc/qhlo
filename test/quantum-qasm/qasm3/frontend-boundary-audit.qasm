// RUN: not quantum-qasm -split-input-file %s 2>&1 | FileCheck %s --implicit-check-not=qpu.module --implicit-check-not="QASM MLIR generation"

OPENQASM 3.0;
include "../Inputs/audit/constant.inc"; include "../Inputs/audit/constant.inc";
// CHECK: error: redeclaration of 'size'

// -----

OPENQASM 3.0;
include "../Inputs/audit/cycle-a.inc";
// CHECK: error: recursive include 'cycle-a.inc'

// -----

OPENQASM 3.0;
include "../Inputs/audit/bad.inc";
// CHECK: bad.inc:{{[0-9]+}}:{{[0-9]+}}: error: qubit and array allocations require global scope

// -----

OPENQASM 3.0;
qubit q; x q;
// CHECK: error: identifier 'x' is not visible in this scope

// -----

OPENQASM 3.0;
qubit q; if(false) U(0,0) q;
// CHECK: error: gate argument count does not match its signature

// -----

OPENQASM 3.0;
if(false) {int[0] n;}
// CHECK: error: widths and dimensions must be positive integers

// -----

OPENQASM 3.0;
if(true) {const int[8] n=128;}
// CHECK: error: integer initializer is outside the declared type's range

// -----

OPENQASM 3.0;
int n=2; if(false) {const int c=n;}
// CHECK: error: constant initializer depends on runtime values

// -----

OPENQASM 3.0;
qubit q; delay[1ns] q;
// CHECK: error: OpenQASM 3 construct 'delay' is not supported

// -----

OPENQASM 3.0;
cal {}
// CHECK: error: OpenQASM 3 construct 'cal' is not supported

// -----

OPENQASM 3.0;
defcalgrammar "openpulse";
// CHECK: error: OpenQASM 3 construct 'defcalgrammar' is not supported

// -----

OPENQASM 3.0;
angle theta;
// CHECK: error: angle types are not supported

// -----

OPENQASM 3.0;
reset $0;
// CHECK: error: hardware qubit operands are not supported

// -----

OPENQASM 3.0;
extern f();
// CHECK: error: OpenQASM 3 construct 'extern' is not supported

// -----

OPENQASM 3.0;
input int n;
// CHECK: error: OpenQASM 3 construct 'input' is not supported

// -----

OPENQASM 3.0;
output bit b;
// CHECK: error: OpenQASM 3 construct 'output' is not supported

// -----

OPENQASM 3.0;
if(false) {end;}
// CHECK: error: OpenQASM 3 construct 'end' is not supported

// -----

OPENQASM 2.0;
opaque f q;
// CHECK: error: opaque gate declarations are unsupported

// -----

OPENQASM 3.0;
array[int,1,1,1,1,1,1,1,1] too_many;
// CHECK: error: arrays support at most seven dimensions

// -----

OPENQASM 3.0;
def f(readonly array[int,1,1,1,1,1,1,1,1] a) {}
// CHECK: error: arrays support at most seven dimensions
