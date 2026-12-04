//===---- QASM2Frontend.h -  OpenQASM 2.0 Quantum Frontend ----------------===//
//
// @author  Lars Schütze (lars.schuetze@tu-dresden.de)
//===----------------------------------------------------------------------===//

#ifndef QUANTUM_MLIR_FRONTEND_QASM_QASM2_QASM2FRONTEND_H
#define QUANTUM_MLIR_FRONTEND_QASM_QASM2_QASM2FRONTEND_H

#include "QASMAST.h"

#include <llvm/ADT/StringRef.h>

namespace quantum::frontend::qasm2 {

/// Create a context-owned root unit and copy its source buffer.
/// Scaffolding only: syntax validation, version and statements await visitor
/// migration.
ast::CompilationUnit* parseQASM2(
    llvm::StringRef source,
    llvm::StringRef filename,
    ast::ASTContext &context);

} // namespace quantum::frontend::qasm2

#endif // QUANTUM_MLIR_FRONTEND_QASM_QASM2_QASM2FRONTEND_H
