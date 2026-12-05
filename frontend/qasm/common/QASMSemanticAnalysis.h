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

/// Bind names, resolve declaration and expression types, and check initializer
/// conversions. Accepted implicit conversions are recorded as casts in the AST.
/// Return false after reporting errors.
[[nodiscard]] bool
analyzeSemantics(ast::ASTContext &context, ast::CompilationUnit &root);

} // namespace quantum::frontend

#endif // QUANTUM_MLIR_FRONTEND_QASM_QASMSEMANTICANALYSIS_H
