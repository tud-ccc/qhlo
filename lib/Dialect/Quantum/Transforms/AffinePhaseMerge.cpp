/// Merges straight-line Rz gates with equal affine predicates.
///
/// @file

#include "quantum-mlir/Dialect/QPU/IR/QPUOps.h"
#include "quantum-mlir/Dialect/Quantum/Analysis/AffinePhaseAnalysis.h"
#include "quantum-mlir/Dialect/Quantum/IR/QuantumOps.h"
#include "quantum-mlir/Dialect/Quantum/Transforms/Passes.h"

#include <cassert>
#include <llvm/ADT/MapVector.h>
#include <llvm/ADT/STLExtras.h>
#include <llvm/Support/Debug.h>
#include <mlir/Dialect/Arith/IR/Arith.h>
#include <mlir/IR/Builders.h>
#include <mlir/IR/BuiltinOps.h>
#include <mlir/IR/Dominance.h>
#include <mlir/Interfaces/CallInterfaces.h>

#define DEBUG_TYPE "quantum-affine-phase-merge"

namespace mlir::quantum {

#define GEN_PASS_DEF_AFFINEPHASEMERGE
#include "quantum-mlir/Dialect/Quantum/Transforms/Passes.h.inc"

namespace {

/// A frozen plan; predicate facts are read only before mutation.
struct RotationGroup {
    explicit RotationGroup(const AffinePhaseCandidate &candidate)
            : first(candidate),
              rotations{cast<RzOp>(candidate.operation)}
    {}

    bool tryAppend(
        const AffinePhaseCandidate &candidate,
        const DominanceInfo &dominance)
    {
        auto rotation = cast<RzOp>(candidate.operation);
        auto survivor = rotations.front();
        if (rotation->getBlock() != survivor->getBlock()
            || !rotations.back()->isBeforeInBlock(rotation)
            || rotation.getTheta().getType() != survivor.getTheta().getType()
            || !dominance.properlyDominates(rotation.getTheta(), survivor))
            return false;
        for (auto* operation = rotations.back()->getNextNode();
             operation != rotation.getOperation();
             operation = operation->getNextNode())
            if (operation->getNumRegions() || isa<CallOpInterface>(operation))
                return false;
        auto equal = provePhasePredicatesEqual(first, candidate);
        if (failed(equal) || *equal != gf2::PredicateProof::Proven)
            return false;
        rotations.push_back(rotation);
        return true;
    }

    bool merge()
    {
        if (rotations.size() < 2) return false;
        auto survivor = rotations.front();
        OpBuilder builder(survivor);
        Value theta = survivor.getTheta();
        // Match the dialect's angle-addition convention, in lexical order.
        for (auto rotation : llvm::drop_begin(rotations))
            theta = builder.createOrFold<arith::AddFOp>(
                survivor.getLoc(),
                theta,
                rotation.getTheta());
        survivor.getThetaMutable().assign(theta);
        for (auto rotation : llvm::drop_begin(rotations)) {
            rotation.getResult().replaceAllUsesWith(rotation.getInput());
            rotation.erase();
        }
        return true;
    }

    AffinePhaseCandidate first;
    llvm::SmallVector<RzOp> rotations;
};

static bool
mergeRotations(qpu::CircuitOp circuit, AffinePhaseAnalysis &analysis)
{
    DominanceInfo dominance(circuit);
    using Key = llvm::SmallVector<const gf2::AffineExpr*>;
    llvm::MapVector<Key, llvm::SmallVector<RotationGroup>> groups;
    auto candidates = analysis.collectPhaseCandidates();
    assert(
        succeeded(candidates) && "Analysis succeeded before planning rewrites");
    for (const auto &candidate : *candidates) {
        if (!isa<RzOp>(candidate.operation)) continue;
        Key key;
        for (const auto &predicate : candidate.predicates)
            key.push_back(predicate.get());
        // Normalize only after convergence; interning preserves structural
        // identity.
        auto &compatible = groups[key];
        if (llvm::none_of(compatible, [&](RotationGroup &group) {
                return group.tryAppend(candidate, dominance);
            }))
            compatible.emplace_back(candidate);
    }
    bool changed = false;
    // No analysis queries after the first edit.
    for (auto &[key, compatible] : groups)
        for (auto &group : compatible) changed |= group.merge();
    return changed;
}

struct AffinePhaseMergePass : impl::AffinePhaseMergeBase<AffinePhaseMergePass> {
    using AffinePhaseMergeBase::AffinePhaseMergeBase;

    void runOnOperation() override;
};

} // namespace

void AffinePhaseMergePass::runOnOperation()
{
    [[maybe_unused]] size_t circuitIndex = 0;
    bool changed = false;
    auto result =
        getOperation().walk<WalkOrder::PreOrder>([&](qpu::CircuitOp circuit) {
            auto &analysis = getChildAnalysis<AffinePhaseAnalysis>(circuit);
            auto analyzed = analysis.analyze();
            LLVM_DEBUG(analysis.print(llvm::dbgs(), circuitIndex++));
            if (failed(analyzed)) {
                const auto &failure = *analysis.getFailure();
                auto* operation = failure.operation ? failure.operation
                                                    : circuit.getOperation();
                operation->emitOpError("affine phase analysis failed: ")
                    << failure.reason;
                return WalkResult::interrupt();
            }
            changed |= mergeRotations(circuit, analysis);
            return WalkResult::advance();
        });
    if (!changed) markAllAnalysesPreserved();
    if (result.wasInterrupted()) signalPassFailure();
}

std::unique_ptr<Pass> createAffinePhaseMergePass()
{ return std::make_unique<AffinePhaseMergePass>(); }

} // namespace mlir::quantum
