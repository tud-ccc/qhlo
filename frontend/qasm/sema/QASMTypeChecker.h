//===---- QASMTypeChecker.h - Shared QASM Semantic Analysis
//----------------===//
//
// @author  Lars Schütze (lars.schuetze@tu-dresden.de)
//===----------------------------------------------------------------------===//

#ifndef QUANTUM_MLIR_FRONTEND_QASM_SEMA_QASMTYPECHECKER_H
#define QUANTUM_MLIR_FRONTEND_QASM_SEMA_QASMTYPECHECKER_H

namespace quantum::frontend {
namespace ast {
class ASTContext;
struct CompilationUnit;
} // namespace ast

[[nodiscard]] bool
checkTypes(ast::ASTContext &context, ast::CompilationUnit &root);

} // namespace quantum::frontend

#endif // QUANTUM_MLIR_FRONTEND_QASM_SEMA_QASMTYPECHECKER_H
