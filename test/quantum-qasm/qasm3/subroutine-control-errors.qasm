// RUN: not quantum-qasm -split-input-file %s 2>&1 | FileCheck %s --implicit-check-not=qpu.module

OPENQASM 3.0;
def bad(bool b) -> int {if(b) return 1; return 0;}
// CHECK: error: early returns are not supported; return must terminate the subroutine body

// -----

OPENQASM 3.0;
def bad(bool b) -> int {if(b) return 1; else return 0;}
// CHECK: error: early returns are not supported; return must terminate the subroutine body

// -----

OPENQASM 3.0;
def bad(bool b) {while(b) return;}
// CHECK: error: early returns are not supported; return must terminate the subroutine body

// -----

OPENQASM 3.0;
def bad() {while(false) {if(true) return;}}
// CHECK: error: early returns are not supported; return must terminate the subroutine body

// -----

OPENQASM 3.0;
def bad() -> int {{return 1;} int n=2;}
// CHECK: error: early returns are not supported; return must terminate the subroutine body

// -----

OPENQASM 3.0;
def bad() {return; reset $0;}
// CHECK: error: hardware qubit operands are not supported

// -----

OPENQASM 3.0;
def bad(bool b) -> int {while(b) b=false;}
// CHECK: error: non-void subroutine may reach the end without returning a value

// -----

OPENQASM 3.0;
def bad() {if(1) {}}
// CHECK: error: condition requires a bool or a scalar bit

// -----

OPENQASM 3.0;
def bad() {while(1) {}}
// CHECK: error: condition requires a bool or a scalar bit

// -----

OPENQASM 3.0;
def bad(qubit q) {while(false) {if(false) {} else U(0,0) q;}}
// CHECK: error: gate argument count does not match its signature

// -----

OPENQASM 3.0;
def bad(bit b) {if(false) reset b;}
// CHECK: error: reset requires a quantum reference

// -----

OPENQASM 3.0;
def bad(bit b) {while(false) {b=measure b;}}
// CHECK: error: measurement requires quantum operands

// -----

OPENQASM 3.0;
def bad(bool b) {if(b) bool local=true; while(local) {}}
// CHECK: error: identifier 'local' is not visible in this scope

// -----

OPENQASM 3.0;
def bad() {while(false) {qubit q;}}
// CHECK: error: qubit and array allocations require global scope

// -----

OPENQASM 3.0;
def bad() {while(false) {array[int,2] a;}}
// CHECK: error: qubit and array allocations require global scope

// -----

OPENQASM 3.0;
def bad() {for int i in [0:2] {return;}}
// CHECK: error: early returns are not supported; return must terminate the subroutine body

// -----

OPENQASM 3.0;
def bad(qubit q) -> bit {bool retry=true; while(retry) {include "../Inputs/subroutine-control/tail.inc";} return 0;}
// CHECK: error: early returns are not supported; return must terminate the subroutine body

// -----

OPENQASM 3.0;
def bad() -> int {while(false) {} return 1.0im;}
// CHECK: error: incompatible implicit conversion

// -----

OPENQASM 3.0;
def bad() -> int {while(false) {} return;}
// CHECK: error: non-void subroutine must return a value

// -----

OPENQASM 3.0;
def bad(qubit ancilla) -> bit {bit retry=1; include "../Inputs/subroutine-control/tail.inc"; reset ancilla;}
// CHECK: error: early returns are not supported; return must terminate the subroutine body
