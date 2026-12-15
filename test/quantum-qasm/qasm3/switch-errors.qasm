// RUN: not quantum-qasm -split-input-file %s 2>&1 | FileCheck %s --implicit-check-not=qpu.module

OPENQASM 3.0;
switch(0) {}
// CHECK: error: switch requires at least one case arm

// -----

OPENQASM 3.0;
switch(0) {default {}}
// CHECK: error: switch requires at least one case arm

// -----

OPENQASM 3.0;
switch(0) {case 0 {} default {} default {}}
// CHECK: error: switch has multiple default arms

// -----

OPENQASM 3.0;
bool b; switch(b) {case 0 {}}
// CHECK: error: switch selector requires a scalar int or uint without implicit conversion

// -----

OPENQASM 3.0;
bit[2] b; switch(b) {case 0 {}}
// CHECK: error: switch selector requires a scalar int or uint without implicit conversion

// -----

OPENQASM 3.0;
float f; switch(f) {case 0 {}}
// CHECK: error: switch selector requires a scalar int or uint without implicit conversion

// -----

OPENQASM 3.0;
qubit q; switch(q) {case 0 {}}
// CHECK: error: switch selector requires a scalar int or uint without implicit conversion

// -----

OPENQASM 3.0;
array[int,2] a; switch(a) {case 0 {}}
// CHECK: error: switch selector requires a scalar int or uint without implicit conversion

// -----

OPENQASM 3.0;
int label; switch(0) {case label {}}
// CHECK: error: switch case label requires a compile-time integer

// -----

OPENQASM 3.0;
switch(0) {case true {}}
// CHECK: error: switch case label requires a compile-time integer

// -----

OPENQASM 3.0;
switch(0) {case 1.0 {}}
// CHECK: error: switch case label requires a compile-time integer

// -----

OPENQASM 3.0;
int[8] n; switch(n) {case 128 {}}
// CHECK: error: integer initializer is outside the declared type's range

// -----

OPENQASM 3.0;
uint[8] n; switch(n) {case -1 {}}
// CHECK: error: integer initializer is outside the declared type's range

// -----

OPENQASM 3.0;
uint[64] n; switch(n) {case 18446744073709551616 {}}
// CHECK: error: integer initializer is outside the declared type's range

// -----

OPENQASM 3.0;
switch(0) {case 1,1 {}}
// CHECK: error: duplicate switch case value

// -----

OPENQASM 3.0;
switch(0) {case 1 {} case 0x1 {}}
// CHECK: error: duplicate switch case value

// -----

OPENQASM 3.0;
uint[8] n; switch(n) {case 0 {} case uint[8](256) {}}
// CHECK: error: duplicate switch case value

// -----

OPENQASM 3.0;
switch(0) {case 1/0 {}}
// CHECK: error: division by zero

// -----

OPENQASM 3.0;
switch(0) {case 0 {int local=1;} case local {}}
// CHECK: error: identifier 'local' is not visible in this scope

// -----

OPENQASM 3.0;
switch(0) {case 0 {bool local=false;}} if(local) {}
// CHECK: error: identifier 'local' is not visible in this scope

// -----

OPENQASM 3.0;
switch(0) {case 0 {qubit q;}}
// CHECK: error: qubit and array allocations require global scope

// -----

OPENQASM 3.0;
switch(0) {case 0 {} default {array[int,2] a;}}
// CHECK: error: qubit and array allocations require global scope

// -----

OPENQASM 3.0;
switch(0) {case 0 {gate f a {}}}
// CHECK: error: gate declarations require global scope

// -----

OPENQASM 3.0;
switch(0) {case 0 {break;}}
// CHECK: error: OpenQASM 3 construct 'break' is not supported

// -----

OPENQASM 3.0;
def f(int n) {switch(n) {case 0 {return;}}}
// CHECK: error: early returns are not supported; return must terminate the subroutine body

// -----

OPENQASM 3.0;
bit b; switch(0) {case 0 {} case 1 {reset b;}}
// CHECK: error: reset requires a quantum reference

// -----

OPENQASM 3.0;
switch(0) {case 0 {include "must-not-be-resolved.inc";}}
// CHECK: error: could not resolve include 'must-not-be-resolved.inc'

// -----

OPENQASM 3.0;
switch(0) {case 0 {} default {include "../Inputs/while/allocation.inc";}}
// CHECK: error: qubit and array allocations require global scope
