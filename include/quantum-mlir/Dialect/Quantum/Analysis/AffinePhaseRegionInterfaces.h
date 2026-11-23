/// Declares formal interfaces for affine conditional summaries.

#ifndef QUANTUM_MLIR_DIALECT_QUANTUM_ANALYSIS_AFFINEPHASEREGIONINTERFACES_H
#define QUANTUM_MLIR_DIALECT_QUANTUM_ANALYSIS_AFFINEPHASEREGIONINTERFACES_H

#include "quantum-mlir/Dialect/Quantum/Analysis/AffinePhaseAnalysisState.h"

#include <mlir/Dialect/SCF/IR/SCF.h>

namespace mlir::quantum {

struct AffinePhaseIfArm {
    Region* region;
    /// Parent inputs to block arguments followed by implicit captures.
    AffinePhaseEdgeMapping entry;
    /// Terminator successor operands to the complete operation result tuple.
    AffinePhaseEdgeMapping exit;
};

/// Borrowed IR interfaces; no execution or summary facts are published here.
class AffinePhaseIfInterface {
public:
    static llvm::FailureOr<AffinePhaseIfInterface> create(scf::IfOp operation);

    /// Explicit operands followed by captures, in first-use order, without
    /// duplicates.
    llvm::ArrayRef<Value> getInputs() const { return inputs; }
    llvm::ArrayRef<Value> getCaptures() const { return captures; }
    llvm::ArrayRef<AffinePhaseIfArm> getArms() const { return arms; }
    const std::optional<AffinePhaseEdgeMapping> &getParentEdge() const
    { return parentEdge; }

private:
    llvm::SmallVector<Value> inputs;
    llvm::SmallVector<Value> captures;
    llvm::SmallVector<AffinePhaseIfArm, 2> arms;
    std::optional<AffinePhaseEdgeMapping> parentEdge;
};

} // namespace mlir::quantum

#endif // QUANTUM_MLIR_DIALECT_QUANTUM_ANALYSIS_AFFINEPHASEREGIONINTERFACES_H
