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

/// Bind names and resolve declaration types, including constant widths and
/// dimensions. Return false after reporting errors. General expression typing
/// and initializer conversion checks are not implemented yet.
[[nodiscard]] bool
analyzeSemantics(ast::ASTContext &context, ast::CompilationUnit &root);

} // namespace quantum::frontend

#endif // QUANTUM_MLIR_FRONTEND_QASM_QASMSEMANTICANALYSIS_H
