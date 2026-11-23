/// Implements joint state and interface contracts for affine-phase analysis.
///
/// @file

#include "quantum-mlir/Dialect/Quantum/Analysis/AffinePhaseAnalysisState.h"

#include "quantum-mlir/Dialect/Quantum/IR/QuantumTypes.h"

#include <limits>
#include <llvm/ADT/DenseSet.h>
#include <llvm/ADT/STLExtras.h>
#include <mlir/IR/BuiltinTypes.h>

namespace mlir::quantum {

llvm::FailureOr<gf2::GF2AffineRelation> alignAffinePhaseRelation(
    const gf2::GF2AffineRelation &relation,
    const gf2::RelationSignature &target,
    llvm::ArrayRef<size_t> inputOrder,
    llvm::ArrayRef<size_t> outputOrder)
{
    const auto &source = relation.getSignature();
    if (source.getNumInputs() != target.getNumInputs()
        || source.getNumOutputs() != target.getNumOutputs()
        || inputOrder.size() != source.getNumInputs()
        || outputOrder.size() != source.getNumOutputs())
        return llvm::failure();
    auto ordered = relation.project(inputOrder, outputOrder);
    if (llvm::failed(ordered)) return llvm::failure();
    if (ordered->isBottom()) return gf2::GF2AffineRelation::bottom(target);
    auto form = ordered->toGenerators();
    auto aligned = gf2::AffineGeneratorForm::create(
        target,
        *form.getBasePoint(),
        form.getDirections());
    if (llvm::failed(aligned)) return llvm::failure();
    return gf2::GF2AffineRelation::fromGenerators(*aligned);
}

llvm::FailureOr<bool>
AffinePhaseRelationState::join(const gf2::GF2AffineRelation &incoming)
{
    if (!(incoming.getSignature() == signature)) return llvm::failure();
    auto next = relation ? relation->join(incoming)
                         : llvm::FailureOr<gf2::GF2AffineRelation>(incoming);
    if (llvm::failed(next)) return llvm::failure();
    if (relation && *relation == *next) return false;
    relation = std::move(*next);
    ++version;
    published.reset();
    return true;
}

llvm::FailureOr<AffinePhaseRelationSnapshotRef>
AffinePhaseRelationState::publish()
{
    if (!relation) return llvm::failure();
    if (!published)
        published = std::make_shared<const AffinePhaseRelationSnapshot>(
            AffinePhaseRelationSnapshot{*relation, version});
    return published;
}

bool AffinePhaseRelationState::isCurrent(
    const AffinePhaseRelationSnapshotRef &snapshot) const
{ return snapshot && snapshot == published; }

static llvm::FailureOr<size_t> quantumWidth(Type type)
{
    if (!type) return llvm::failure();
    if (auto qubit = dyn_cast<QubitType>(type)) {
        if (qubit.getSize() <= 0) return llvm::failure();
        return static_cast<size_t>(qubit.getSize());
    }
    if (isa<IntegerType, FloatType, IndexType>(type)) return size_t(0);
    return llvm::failure();
}

llvm::FailureOr<std::shared_ptr<const AffinePhaseValueBundle>>
AffinePhaseValueBundle::create(
    AffinePhaseRelationSnapshotRef context,
    ValueRange outputs,
    llvm::ArrayRef<AffineQuantumValueState> values)
{
    if (!context || context->relation.isBottom()) return llvm::failure();
    llvm::DenseSet<Value> seen;
    size_t index = 0;
    for (Value output : outputs) {
        if (!output || !seen.insert(output).second) return llvm::failure();
        auto width = quantumWidth(output.getType());
        if (llvm::failed(width)) return llvm::failure();
        if (!*width) continue;
        if (index >= values.size()) return llvm::failure();
        const auto &state = values[index++];
        if (output != state.value || state.lanes.size() != *width)
            return llvm::failure();
        for (const auto &lane : state.lanes)
            if (!lane || llvm::failed(context->relation.normalize(*lane)))
                return llvm::failure();
    }
    if (index != values.size()) return llvm::failure();
    return std::shared_ptr<const AffinePhaseValueBundle>(
        new AffinePhaseValueBundle(std::move(context), values));
}

const AffineQuantumValueState* AffinePhaseValueBundle::lookup(Value value) const
{
    auto found = llvm::find_if(values, [&](const auto &state) {
        return state.value == value;
    });
    return found == values.end() ? nullptr : &*found;
}

llvm::FailureOr<AffinePhaseEdgeMapping> AffinePhaseEdgeMapping::create(
    TypeRange sourceTypes,
    TypeRange targetTypes,
    llvm::ArrayRef<size_t> sourceForTarget)
{
    if (targetTypes.size() != sourceForTarget.size()) return llvm::failure();
    llvm::SmallVector<size_t> offsets;
    size_t count = 0;
    for (Type type : sourceTypes) {
        auto width = quantumWidth(type);
        if (llvm::failed(width)
            || *width > std::numeric_limits<size_t>::max() - count)
            return llvm::failure();
        offsets.push_back(count);
        count += *width;
    }
    for (auto [target, source] : llvm::zip_equal(targetTypes, sourceForTarget))
        if (source >= sourceTypes.size() || target != sourceTypes[source])
            return llvm::failure();
    llvm::SmallVector<size_t> mapping;
    for (auto [target, source] :
         llvm::zip_equal(targetTypes, sourceForTarget)) {
        auto width = quantumWidth(target);
        if (llvm::failed(width)) return llvm::failure();
        for (size_t lane = 0; lane < *width; ++lane)
            mapping.push_back(offsets[source] + lane);
    }
    return AffinePhaseEdgeMapping(count, sourceForTarget, mapping);
}

llvm::FailureOr<AffineLaneTuple>
AffinePhaseEdgeMapping::map(llvm::ArrayRef<AffineExprRef> lanes) const
{
    if (lanes.size() != numSourceLanes) return llvm::failure();
    for (const auto &lane : lanes)
        if (!lane
            || !(lane->getEnvironment() == lanes.front()->getEnvironment()))
            return llvm::failure();
    AffineLaneTuple result;
    for (size_t source : sourceLanes) result.push_back(lanes[source]);
    return result;
}

} // namespace mlir::quantum
