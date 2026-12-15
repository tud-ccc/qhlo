// RUN: not quantum-qasm %s 2>&1 | FileCheck %s --implicit-check-not="error:"
// CHECK: error: QASM MLIR generation is not implemented
// Semantic validation succeeds; code generation remains a separate stage.
OPENQASM 3.0;
def measure_one(qubit q) -> bit {reset q; return measure q;}
def empty() {return;}
qubit q;
bit b = measure_one(q);
empty();
