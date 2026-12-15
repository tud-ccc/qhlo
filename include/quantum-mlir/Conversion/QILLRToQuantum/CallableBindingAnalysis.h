//===- CallableBindingAnalysis.h - Borrowed entry contracts -------*- C++
//-*-===//
#ifndef QUANTUM_MLIR_CONVERSION_QILLRTOQUANTUM_CALLABLEBINDINGANALYSIS_H
#define QUANTUM_MLIR_CONVERSION_QILLRTOQUANTUM_CALLABLEBINDINGANALYSIS_H

#include "mlir/IR/Operation.h"
#include "mlir/Support/LogicalResult.h"

#include "llvm/ADT/DenseSet.h"

namespace mlir::qillr {
/// Proves the borrowed-root contracts of QILLR gates.
///
/// Private gates acquire disjoint-formal proofs when all symbol uses are calls
/// with disjoint actual arguments. Proofs propagate between gates to a fixed
/// point. Controlled calls additionally require a proven-unitary callee.
///
/// @pre    The source IR remains unchanged while the analysis is used.
class CallableBindingAnalysis {
public:
    /// Collects disjoint-formal proofs for gates within @p scope .
    explicit CallableBindingAnalysis(Operation* scope);

    /// Diagnoses missing disjointness and controlled-callee unitarity proofs.
    ///
    /// @return Success if all required callable contracts are proven.
    LogicalResult check() const;

private:
    Operation* scope;
    llvm::DenseSet<Operation*> proven;
    bool areDisjoint(ValueRange references) const;
    bool distinctRoots(Value lhs, Value rhs) const;
};
} // namespace mlir::qillr
#endif
