//===---- QASM3Frontend.h -  OpenQASM 3.x Quantum Frontend ----------------===//
//
// @author  Lars Schütze (lars.schuetze@tu-dresden.de)
//===----------------------------------------------------------------------===//

#ifndef QUANTUM_MLIR_FRONTEND_QASM_QASM3_QASM3FRONTEND_H
#define QUANTUM_MLIR_FRONTEND_QASM_QASM3_QASM3FRONTEND_H

#include "QASMAST.h"

#include <llvm/ADT/StringRef.h>

namespace quantum::frontend::qasm3 {

/// Create a context-owned root unit and copy its source buffer.
/// Scaffolding only: syntax validation, version and statements await visitor
/// migration.
ast::CompilationUnit* parseQASM3(
    llvm::StringRef source,
    llvm::StringRef filename,
    ast::ASTContext &context);

} // namespace quantum::frontend::qasm3

#endif // QUANTUM_MLIR_FRONTEND_QASM_QASM3_QASM3FRONTEND_H
