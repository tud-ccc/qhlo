//===- CallableBindingAnalysis.h - Borrowed entry contracts -------*- C++
//-*-===//
#ifndef QUANTUM_MLIR_CONVERSION_QILLRTOQUANTUM_CALLABLEBINDINGANALYSIS_H
#define QUANTUM_MLIR_CONVERSION_QILLRTOQUANTUM_CALLABLEBINDINGANALYSIS_H

#include "mlir/IR/Operation.h"
#include "mlir/Support/LogicalResult.h"

#include "llvm/ADT/DenseSet.h"

namespace mlir::qillr {
/// Proves entry-root disjointness from the closed set of private gate callers.
/// The result is valid only for the unmodified source IR.
class CallableBindingAnalysis {
public:
    explicit CallableBindingAnalysis(Operation* scope);
    LogicalResult check() const;

private:
    Operation* scope;
    llvm::DenseSet<Operation*> proven;
    bool areDisjoint(ValueRange references) const;
    bool distinctRoots(Value lhs, Value rhs) const;
};
} // namespace mlir::qillr
#endif
