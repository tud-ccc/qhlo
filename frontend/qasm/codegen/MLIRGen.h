//===---- MLIRGen.h - Shared QASM AST to QILLR Generation -----------===//
//
// @author  Lars Schütze (lars.schuetze@tu-dresden.de)
//===----------------------------------------------------------------------===//

#ifndef QUANTUM_MLIR_FRONTEND_QASM_MLIRGEN_H
#define QUANTUM_MLIR_FRONTEND_QASM_MLIRGEN_H

#include <mlir/IR/BuiltinOps.h>
#include <mlir/IR/OwningOpRef.h>

namespace quantum::frontend {
namespace ast {
class ASTContext;
struct CompilationUnit;
} // namespace ast

/// Generate QILLR from a semantically checked AST; return empty on failure.
///
/// Gate broadcasting emission contract (the generator is currently a stub):
/// preserve checked references as subviews/concats. Emit qillr.broadcast for
/// register applications of user-defined scalar gates and for mixed-extent
/// primitive applications. Access-map results are constant zero for scalar
/// operands and the lane dimension for register operands. Lane-selected input
/// extents infer the checked Stmt::Gate::broadcastExtent; no explicit count is
/// emitted. Bind singleton body arguments to the local primitive or
/// exactly typed gate call, capture evaluated classical parameters, and finish
/// with qillr.yield. Equal-extent primitives may remain direct operations.
[[nodiscard]] mlir::OwningOpRef<mlir::ModuleOp> mlirCodeGen(
    const ast::ASTContext &astContext,
    const ast::CompilationUnit &root,
    mlir::MLIRContext &context);

} // namespace quantum::frontend

#endif // QUANTUM_MLIR_FRONTEND_QASM_MLIRGEN_H
