// RUN: not quantum-qasm -split-input-file %s 2>&1 | FileCheck %s --implicit-check-not=qpu.module --implicit-check-not="error:"

OPENQASM 3.0;
{qubit q;}
// CHECK: error: qubit and array allocations require global scope

// -----

OPENQASM 3.0;
{array[int,2] a;}
// CHECK: error: qubit and array allocations require global scope

// -----

OPENQASM 3.0;
if(true) qubit q;
// CHECK: error: qubit and array allocations require global scope

// -----

OPENQASM 3.0;
if(false) {} else qubit q;
// CHECK: error: qubit and array allocations require global scope

// -----

OPENQASM 3.0;
if(false) {array[int,2] a;}
// CHECK: error: qubit and array allocations require global scope

// -----

OPENQASM 3.0;
if(true) {} else {array[int,2] a;}
// CHECK: error: qubit and array allocations require global scope

// -----

OPENQASM 3.0;
if(true) {{qubit q;}}
// CHECK: error: qubit and array allocations require global scope

// -----

OPENQASM 3.0;
if(true) include "../Inputs/while/allocation.inc";
// CHECK: error: qubit and array allocations require global scope

// -----

OPENQASM 3.0;
{include "../Inputs/while/allocation.inc";}
// CHECK: error: qubit and array allocations require global scope

// -----

OPENQASM 3.0;
while(false) {if(true) {} else qubit q;}
// CHECK: error: qubit and array allocations require global scope

// -----

OPENQASM 3.0;
for int i in [0:0] {if(false) array[int,2] a;}
// CHECK: error: qubit and array allocations require global scope

// -----

OPENQASM 3.0;
def bad() {if(false) array[int,2] a;}
// CHECK: error: qubit and array allocations require global scope
