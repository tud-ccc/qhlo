//===---- QASMSemanticAnalysis.h - Shared QASM Semantic Analysis --------===//
//
// @author  Lars Schütze (lars.schuetze@tu-dresden.de)
//===----------------------------------------------------------------------===//

#ifndef QUANTUM_MLIR_FRONTEND_QASM_QASMSEMANTICANALYSIS_H
#define QUANTUM_MLIR_FRONTEND_QASM_QASMSEMANTICANALYSIS_H

namespace quantum::frontend {
namespace ast {
class ASTContext;
struct CompilationUnit;
} // namespace ast

/// Build scopes and resolve names in place; return false after reporting
/// errors. Type checking and constant evaluation are not implemented yet.
[[nodiscard]] bool
analyzeSemantics(ast::ASTContext &context, ast::CompilationUnit &root);

} // namespace quantum::frontend

#endif // QUANTUM_MLIR_FRONTEND_QASM_QASMSEMANTICANALYSIS_H
