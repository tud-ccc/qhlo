//===---- QASMMLIRGen.h - Shared QASM AST to QILLR Generation -----------===//
//
// @author  Lars Schütze (lars.schuetze@tu-dresden.de)
//===----------------------------------------------------------------------===//

#ifndef QUANTUM_MLIR_FRONTEND_QASM_QASMMLIRGEN_H
#define QUANTUM_MLIR_FRONTEND_QASM_QASMMLIRGEN_H

#include <mlir/IR/BuiltinOps.h>
#include <mlir/IR/OwningOpRef.h>

namespace quantum::frontend {
namespace ast {
class ASTContext;
struct CompilationUnit;
} // namespace ast

/// Generate QILLR from a semantically checked AST; return empty on failure.
[[nodiscard]] mlir::OwningOpRef<mlir::ModuleOp> mlirCodeGen(
    const ast::ASTContext &astContext,
    const ast::CompilationUnit &root,
    mlir::MLIRContext &context);

} // namespace quantum::frontend

#endif // QUANTUM_MLIR_FRONTEND_QASM_QASMMLIRGEN_H
