/// Observes solver facts and pass-manager contracts for MLIR lit tests.

#include "quantum-mlir/Dialect/Quantum/Analysis/AffinePhaseAnalysis.h"
#include "quantum-mlir/Dialect/Quantum/IR/QuantumOps.h"

#include <llvm/Support/raw_ostream.h>
#include <mlir/Pass/Pass.h>
#include <mlir/Pass/PassRegistry.h>

namespace {

llvm::StringRef
proof(llvm::FailureOr<mlir::quantum::gf2::PredicateProof> result)
{
    if (llvm::failed(result)) return "invalid";
    switch (*result) {
    case mlir::quantum::gf2::PredicateProof::Proven: return "proven";
    case mlir::quantum::gf2::PredicateProof::NotProven: return "not-proven";
    case mlir::quantum::gf2::PredicateProof::Unreachable: return "unreachable";
    }
    llvm_unreachable("Unknown predicate proof");
}

struct TestAffinePhase : mlir::PassWrapper<
                             TestAffinePhase,
                             mlir::OperationPass<mlir::ModuleOp>> {
    MLIR_DEFINE_EXPLICIT_INTERNAL_INLINE_TYPE_ID(TestAffinePhase)
    llvm::StringRef getArgument() const final { return "test-affine-phase"; }
    llvm::StringRef getDescription() const final
    { return "Print affine phase facts and summary observations"; }
    void runOnOperation() override
    {
        bool failed = false;
        getOperation().walk([&](mlir::qpu::CircuitOp circuit) {
            mlir::quantum::AffinePhaseAnalysis analysis(circuit);
            auto candidates = analysis.collectPhaseCandidates();
            if (llvm::failed(candidates)) {
                failed = true;
                return;
            }
            auto &os = llvm::outs();
            os << "circuit " << circuit.getSymName() << '\n';
            auto &block = circuit.getBody().front();
            auto* entry = analysis.getEntryState(&block);
            for (auto [i, candidate] : llvm::enumerate(*candidates)) {
                for (auto arg : block.getArguments()) {
                    auto* input = entry->lookup(arg);
                    if (!input) continue;
                    for (auto [lane, predicate] : llvm::enumerate(input->lanes))
                        os << "candidate " << i << " input "
                           << arg.getArgNumber() << " lane " << lane << " = "
                           << proof(candidate.context->proveEqual(
                                  *candidate.predicates.front(),
                                  *predicate))
                           << '\n';
                }
                for (size_t j = i + 1; j < candidates->size(); ++j) {
                    os << "candidates " << i << ',' << j << " = "
                       << proof(
                              mlir::quantum::provePhasePredicatesEqual(
                                  candidate,
                                  (*candidates)[j]))
                       << '\n';
                    auto outputParity = candidate.predicates.front()->xorWith(
                        *(*candidates)[j].predicates.front());
                    if (llvm::failed(outputParity)) continue;
                    for (auto arg : block.getArguments()) {
                        auto* input = entry->lookup(arg);
                        if (!input || input->lanes.size() != 2) continue;
                        auto inputParity =
                            input->lanes[0]->xorWith(*input->lanes[1]);
                        if (llvm::failed(inputParity)) continue;
                        os << "parity " << i << ',' << j << " input "
                           << arg.getArgNumber() << " = "
                           << proof(candidate.context->proveEqual(
                                  *outputParity,
                                  *inputParity))
                           << '\n';
                    }
                }
            }
        });
        if (failed) return signalPassFailure();
        markAllAnalysesPreserved();
    }
};

struct TestAffinePhaseCache : mlir::PassWrapper<
                                  TestAffinePhaseCache,
                                  mlir::OperationPass<mlir::ModuleOp>> {
    MLIR_DEFINE_EXPLICIT_INTERNAL_INLINE_TYPE_ID(TestAffinePhaseCache)
    llvm::StringRef getArgument() const final
    { return "test-affine-phase-cache"; }
    llvm::StringRef getDescription() const final
    { return "Observe and populate managed affine phase analyses"; }
    void runOnOperation() override
    {
        bool failed = false;
        getOperation().walk([&](mlir::qpu::CircuitOp circuit) {
            auto manager = getAnalysisManager().nest(circuit);
            llvm::outs()
                << circuit.getSymName() << " cached="
                << manager
                       .getCachedAnalysis<mlir::quantum::AffinePhaseAnalysis>()
                       .has_value()
                << '\n';
            failed |= mlir::failed(
                getChildAnalysis<mlir::quantum::AffinePhaseAnalysis>(circuit)
                    .analyze());
        });
        if (failed) return signalPassFailure();
        markAllAnalysesPreserved();
    }
};

} // namespace

void registerTestAffinePhasePasses()
{
    mlir::PassRegistration<TestAffinePhase>();
    mlir::PassRegistration<TestAffinePhaseCache>();
}
