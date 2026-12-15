//===- Passes.td - Quantum dialect passes ---------------------*- tablegen -*-===//
//
// This is the definitions file for the quantum-mlir dialect conversion passes.
//
//===----------------------------------------------------------------------===//

#ifndef QUANTUM_MLIR_CONVERSION_PASSES
#define QUANTUM_MLIR_CONVERSION_PASSES

include "mlir/Pass/PassBase.td"

def ConvertQILLRToQuantum : Pass<"convert-qillr-to-quantum", "mlir::ModuleOp"> {
    let summary = "Lift QILLR references to structured Quantum state flow";
    let description = [{
        Lift owned allocations, explicit quantum views, primitives with matching
        operand extents and disjoint selections, reset, barriers, and whole-root
        deallocation in straight-line classical functions and QPU circuits.
        Lift direct gate calls, gate definitions with proven-disjoint borrowed
        formals, and controlled regions with separate target bindings. Preserve
        classical argument positions and return quantum states in formal order.
        Measurements produce immutable QPU outcomes and successor quantum
        states. Classical bit materialization, initialization and updates retain
        their standard IR semantics. Thread whole-root states through scf.if,
        scf.for, scf.while and scf.index_switch, preserving ordinary results.
        Region-local allocations require balanced lifetimes; incoming roots are
        borrowed. Broadcasting and arbitrary CFG lifting remain unsupported.
    }];
    let constructor = "mlir::createConvertQILLRToQuantumPass()";
    let dependentDialects = [
        "quantum::QuantumDialect",
        "qillr::QILLRDialect",
        "qpu::QPUDialect",
        "scf::SCFDialect"
    ];
}

def ConvertQuantumToQILLR : Pass<"convert-quantum-to-qillr"> {
    let summary = "Perform a dialect conversion from Quantum to QILLR";

    let constructor = "mlir::createConvertQuantumToQILLRPass()";

    let dependentDialects = [
        "quantum::QuantumDialect",
        "qillr::QILLRDialect",
        "qpu::QPUDialect",
        "tensor::TensorDialect"
    ];
}

def ConvertQILLRToLLVM : Pass<"convert-qillr-to-llvm"> {
    let summary = "Perform a dialect conversion from QILLR to LLVM MLIR";

    let constructor = "mlir::createConvertQILLRToLLVMPass()";
    
    let dependentDialects = [
        "qillr::QILLRDialect",
        "qpu::QPUDialect",
        "LLVM::LLVMDialect",
        "tensor::TensorDialect"
    ];
}

#endif // QUANTUM_MLIR_CONVERSION_PASSES
