/// Implements phase metadata and predicate proofs.
///
/// @file

#include "quantum-mlir/Dialect/Quantum/Analysis/AffinePhaseAnalysis.h"
#include "quantum-mlir/Dialect/Quantum/IR/QuantumOps.h"

#include <llvm/ADT/STLExtras.h>

namespace mlir::quantum {

std::optional<AffinePhaseGateKind> getAffinePhaseGateKind(Operation* operation)
{
    if (!operation || !isa<RzOp, TOp, TdgOp, SOp>(operation))
        return std::nullopt;
    if (isa<RzOp>(operation)) return AffinePhaseGateKind::Rz;
    if (isa<TOp>(operation)) return AffinePhaseGateKind::T;
    if (isa<TdgOp>(operation)) return AffinePhaseGateKind::Tdg;
    return AffinePhaseGateKind::S;
}

std::optional<AffinePhaseGateMetadata>
getAffinePhaseGateMetadata(Operation* operation)
{
    auto kind = getAffinePhaseGateKind(operation);
    if (!kind) return std::nullopt;
    switch (*kind) {
    case AffinePhaseGateKind::Rz:
        return RzPhaseMetadata{cast<RzOp>(operation).getTheta()};
    case AffinePhaseGateKind::T:
        return TPhaseMetadata{TOp::getAdjointOperationName()};
    case AffinePhaseGateKind::Tdg:
        return TdgPhaseMetadata{TdgOp::getAdjointOperationName()};
    case AffinePhaseGateKind::S: return SPhaseMetadata{};
    }
    llvm_unreachable("All eligible phase kinds are handled");
}

static bool validPhaseCandidate(const AffinePhaseCandidate &candidate)
{
    if (!candidate.context || !candidate.operation
        || candidate.predicates.empty())
        return false;
    if (!isa_and_nonnull<qpu::CircuitOp>(candidate.operation->getParentOp())
        || !getAffinePhaseGateKind(candidate.operation))
        return false;
    if (candidate.predicates.size()
        != static_cast<size_t>(
            cast<QubitType>(candidate.operation->getOperand(0).getType())
                .getSize()))
        return false;
    return llvm::all_of(candidate.predicates, [](const auto &lane) {
        return bool(lane);
    });
}

static llvm::FailureOr<gf2::GF2AffineRelation> phaseQueryContext(
    const AffinePhaseCandidate &candidate,
    const gf2::GF2AffineRelation* restriction)
{
    if (!validPhaseCandidate(candidate)) return llvm::failure();
    const auto &context = candidate.context->relation;
    if (restriction) return context.intersect(*restriction);
    return context;
}

llvm::FailureOr<gf2::PredicateProof> provePhasePredicatesEqual(
    const AffinePhaseCandidate &left,
    const AffinePhaseCandidate &right,
    const gf2::GF2AffineRelation* restriction)
{
    if (!validPhaseCandidate(right) || left.context != right.context
        || left.predicates.size() != right.predicates.size())
        return llvm::failure();
    auto context = phaseQueryContext(left, restriction);
    if (llvm::failed(context)) return llvm::failure();
    bool allProven = true;
    for (size_t lane = 0; lane < left.predicates.size(); ++lane) {
        auto proof = context->proveEqual(
            *left.predicates[lane],
            *right.predicates[lane]);
        if (llvm::failed(proof)) return llvm::failure();
        allProven &= *proof == gf2::PredicateProof::Proven;
    }
    // Validate every lane before reporting Unreachable.
    if (context->isBottom()) return gf2::PredicateProof::Unreachable;
    return allProven ? gf2::PredicateProof::Proven
                     : gf2::PredicateProof::NotProven;
}

llvm::FailureOr<gf2::PredicateProof> provePhasePredicatesZero(
    const AffinePhaseCandidate &candidate,
    const gf2::GF2AffineRelation* restriction)
{
    auto context = phaseQueryContext(candidate, restriction);
    if (llvm::failed(context)) return llvm::failure();
    bool allProven = true;
    for (const auto &lane : candidate.predicates) {
        auto proof = context->proveZero(*lane);
        if (llvm::failed(proof)) return llvm::failure();
        allProven &= *proof == gf2::PredicateProof::Proven;
    }
    if (context->isBottom()) return gf2::PredicateProof::Unreachable;
    return allProven ? gf2::PredicateProof::Proven
                     : gf2::PredicateProof::NotProven;
}

} // namespace mlir::quantum
