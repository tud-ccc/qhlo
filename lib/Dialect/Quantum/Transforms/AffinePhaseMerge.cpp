//===- AffinePhaseMerge.cpp - Affine phase merging
//--------------------------===//

#include "mlir/Dialect/Arith/IR/Arith.h"
#include "mlir/IR/BuiltinOps.h"
#include "mlir/Pass/PassManager.h"
#include "quantum-mlir/Dialect/QPU/IR/QPUOps.h"
#include "quantum-mlir/Dialect/Quantum/Analysis/AffinePhaseAnalysis.h"
#include "quantum-mlir/Dialect/Quantum/IR/Quantum.h"
#include "quantum-mlir/Dialect/Quantum/Transforms/Passes.h"

#define DEBUG_TYPE "quantum-affine-phase-merge"

namespace mlir::quantum {

#define GEN_PASS_DEF_AFFINEPHASEMERGE
#include "quantum-mlir/Dialect/Quantum/Transforms/Passes.h.inc"

namespace {

struct AffinePhaseMergePass : impl::AffinePhaseMergeBase<AffinePhaseMergePass> {
    using AffinePhaseMergeBase::AffinePhaseMergeBase;

    void runOnOperation() override;
};

} // namespace

void AffinePhaseMergePass::runOnOperation()
{
    size_t circuitIndex = 0;
    getOperation().walk<WalkOrder::PreOrder>([&](qpu::CircuitOp circuit) {
        AffinePhaseAnalysis analysis(circuit);
        if (dumpAnalysis)
            analysis.print(llvm::errs(), circuitIndex);
        else
            analysis.analyze();
        ++circuitIndex;
    });
    markAllAnalysesPreserved();
}

std::unique_ptr<Pass> createAffinePhaseMergePass()
{ return std::make_unique<AffinePhaseMergePass>(); }

} // namespace mlir::quantum
