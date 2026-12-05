//===---- QASMMLIRGen.cpp - Shared QASM AST to QILLR Generation ---------===//
//
// @author  Lars Schütze (lars.schuetze@tu-dresden.de)
//===----------------------------------------------------------------------===//

#include "qasm/codegen/QASMMLIRGen.h"

#include "qasm/ast/QASMAST.h"

#include <mlir/IR/Diagnostics.h>
#include <mlir/IR/MLIRContext.h>

namespace quantum::frontend {

mlir::OwningOpRef<mlir::ModuleOp> mlirCodeGen(
    const ast::ASTContext &astContext,
    const ast::CompilationUnit &root,
    mlir::MLIRContext &context)
{
    const auto* buffer = astContext.sources.getMemoryBuffer(root.sourceBuffer);
    mlir::emitError(
        mlir::FileLineColLoc::get(
            &context,
            buffer->getBufferIdentifier(),
            1,
            1))
        << "QASM MLIR generation is not implemented";
    return {};
}

} // namespace quantum::frontend
