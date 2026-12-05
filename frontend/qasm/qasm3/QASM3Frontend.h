//===---- QASM3Frontend.h -  OpenQASM 3.x Quantum Frontend ----------------===//
//
// @author  Lars Schütze (lars.schuetze@tu-dresden.de)
//===----------------------------------------------------------------------===//

#ifndef QUANTUM_MLIR_FRONTEND_QASM_QASM3_QASM3FRONTEND_H
#define QUANTUM_MLIR_FRONTEND_QASM_QASM3_QASM3FRONTEND_H

#include "qasm/ast/QASMAST.h"

#include <llvm/ADT/StringRef.h>

namespace quantum::frontend::qasm3 {

/// Parse and visit a context-owned source unit; return null on failure.
/// Statement construction awaits the AST visitor implementations.
ast::CompilationUnit* parseQASM3(
    llvm::StringRef source,
    llvm::StringRef filename,
    ast::ASTContext &context);

} // namespace quantum::frontend::qasm3

#endif // QUANTUM_MLIR_FRONTEND_QASM_QASM3_QASM3FRONTEND_H
