/// Exact register provenance analysis.

#ifndef QUANTUM_MLIR_DIALECT_QUANTUM_ANALYSIS_REGISTERMAPPINGANALYSIS_H
#define QUANTUM_MLIR_DIALECT_QUANTUM_ANALYSIS_REGISTERMAPPINGANALYSIS_H

#include "quantum-mlir/Dialect/Quantum/Analysis/RegisterMapping.h"

#include <llvm/ADT/DenseSet.h>
#include <mlir/Analysis/DataFlow/SparseAnalysis.h>
#include <mlir/Interfaces/CallInterfaces.h>

namespace mlir::quantum::dataflow {

class RegisterMappingLattice
        : public mlir::dataflow::Lattice<RegisterMappingValue> {
public:
    using mlir::dataflow::Lattice<RegisterMappingValue>::Lattice;
};

/// Propagate exact ordered register mappings through SSA and control flow.
/// MLIR handles region and CFG joins. A value can progress only from
/// uninitialized to known to unknown, so loop convergence needs no widening.
/// Loop-dependent mappings become unknown rather than accumulating segments.
/// Calls substitute actual mappings into symbolic formal origins. Recursive,
/// external, and out-of-scope callees, and escaping local allocations, are
/// conservatively unsupported.
class RegisterMappingAnalysis
        : public mlir::dataflow::SparseForwardDataFlowAnalysis<
              RegisterMappingLattice> {
public:
    using SparseForwardDataFlowAnalysis::SparseForwardDataFlowAnalysis;

    LogicalResult initialize(Operation* top) override;

    /// Callable quantum arguments establish symbolic origins; other unmodeled
    /// entry values and unsupported producers have unknown provenance.
    void setToEntryState(RegisterMappingLattice* lattice) override;

    LogicalResult visitOperation(
        Operation* op,
        ArrayRef<const RegisterMappingLattice*> operands,
        ArrayRef<RegisterMappingLattice*> results) override;

protected:
    /// Keep formals symbolic instead of joining actuals from different callers.
    void visitCallableOperation(
        CallableOpInterface callable,
        ArrayRef<mlir::dataflow::AbstractSparseLattice*> arguments) override;

    /// Instantiate the live return mappings independently at each call site.
    LogicalResult visitCallOperation(
        CallOpInterface call,
        ArrayRef<const mlir::dataflow::AbstractSparseLattice*> operands,
        ArrayRef<mlir::dataflow::AbstractSparseLattice*> results) override;

private:
    Operation* root = nullptr;
    llvm::DenseSet<Operation*> recursiveCallables;
};

} // namespace mlir::quantum::dataflow

#endif // QUANTUM_MLIR_DIALECT_QUANTUM_ANALYSIS_REGISTERMAPPINGANALYSIS_H
