/// Exact register provenance analysis.

#ifndef QUANTUM_MLIR_DIALECT_QUANTUM_ANALYSIS_REGISTERMAPPINGANALYSIS_H
#define QUANTUM_MLIR_DIALECT_QUANTUM_ANALYSIS_REGISTERMAPPINGANALYSIS_H

#include "quantum-mlir/Dialect/Quantum/Analysis/RegisterMapping.h"

#include <mlir/Analysis/DataFlow/SparseAnalysis.h>

namespace mlir::quantum::dataflow {

class RegisterMappingLattice
        : public mlir::dataflow::Lattice<RegisterMappingValue> {
public:
    using mlir::dataflow::Lattice<RegisterMappingValue>::Lattice;
};

/// Propagate exact ordered register mappings through SSA and control flow.
class RegisterMappingAnalysis
        : public mlir::dataflow::SparseForwardDataFlowAnalysis<
              RegisterMappingLattice> {
public:
    using SparseForwardDataFlowAnalysis::SparseForwardDataFlowAnalysis;

    /// Unsupported producers and unmodeled entry values have unknown
    /// provenance.
    void setToEntryState(RegisterMappingLattice* lattice) override
    {
        propagateIfChanged(
            lattice,
            lattice->join(RegisterMappingValue::unknown()));
    }

    LogicalResult visitOperation(
        Operation* op,
        ArrayRef<const RegisterMappingLattice*> operands,
        ArrayRef<RegisterMappingLattice*> results) override;
};

} // namespace mlir::quantum::dataflow

#endif // QUANTUM_MLIR_DIALECT_QUANTUM_ANALYSIS_REGISTERMAPPINGANALYSIS_H
