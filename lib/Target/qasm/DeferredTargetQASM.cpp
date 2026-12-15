// Temporary boundary until the explicit-reference backend migration (prompt
// 10).
#include "mlir/IR/Operation.h"
#include "quantum-mlir/Target/qasm/TargetQASM.h"

mlir::LogicalResult
mlir::qillr::QILLRTranslateToQASM(Operation* op, llvm::raw_ostream &)
{
    return op->emitError(
        "QILLR-to-QASM is unavailable during the explicit-reference "
        "migration; backend adaptation is deferred to design prompt 10");
}
