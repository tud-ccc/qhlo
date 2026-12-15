// RUN: not quantum-qasm -split-input-file %s 2>&1 | FileCheck %s --implicit-check-not=qpu.module

OPENQASM 3.0;
while(1) {}
// CHECK: error: condition requires a bool or a scalar bit

// -----

OPENQASM 3.0;
bit[1] b; while(b) {}
// CHECK: error: condition requires a bool or a scalar bit

// -----

OPENQASM 3.0;
bit[2] b; while(b) {}
// CHECK: error: condition requires a bool or a scalar bit

// -----

OPENQASM 3.0;
qubit q; while(q) {}
// CHECK: error: condition requires a bool or a scalar bit

// -----

OPENQASM 3.0;
while(local) {bool local=false;}
// CHECK: error: identifier 'local' is not visible in this scope

// -----

OPENQASM 3.0;
while(false) bool local=true; if(local) {}
// CHECK: error: identifier 'local' is not visible in this scope

// -----

OPENQASM 3.0;
while(false) {bool local=true;} if(local) {}
// CHECK: error: identifier 'local' is not visible in this scope

// -----

OPENQASM 3.0;
while(false) {int n=1/0;}
// CHECK: error: division by zero

// -----

OPENQASM 3.0;
bit b; while(false) reset b;
// CHECK: error: reset requires a quantum reference

// -----

OPENQASM 3.0;
qubit q; while(false) {while(true) U(0,0) q;}
// CHECK: error: gate argument count does not match its signature

// -----

OPENQASM 3.0;
qubit q; bit b; while(false) {if(true) b=measure b;}
// CHECK: error: measurement requires quantum operands

// -----

OPENQASM 3.0;
while(false) qubit local;
// CHECK: error: qubit and array allocations require global scope

// -----

OPENQASM 3.0;
while(false) {if(true) qubit local;}
// CHECK: error: qubit and array allocations require global scope

// -----

OPENQASM 3.0;
while(false) {array[int,2] local;}
// CHECK: error: qubit and array allocations require global scope

// -----

OPENQASM 3.0;
while(false) {gate f a {}}
// CHECK: error: gate declarations require global scope

// -----

OPENQASM 3.0;
while(false) {const int n=1; n=2;}
// CHECK: error: assignment target is not writable classical storage

// -----

OPENQASM 3.0;
while(false) {break;}
// CHECK: error: OpenQASM 3 construct 'break' is not supported

// -----

OPENQASM 3.0;
while(false) {if(true) continue;}
// CHECK: error: OpenQASM 3 construct 'continue' is not supported

// -----

OPENQASM 3.0;
while(false) {return;}
// CHECK: error: return requires a subroutine body

// -----

OPENQASM 3.0;
while(false) {end;}
// CHECK: error: OpenQASM 3 construct 'end' is not supported

// -----

OPENQASM 3.0;
while(false) {include "../Inputs/while/allocation.inc";}
// CHECK: error: qubit and array allocations require global scope
