/// Implements joint state and interface contracts for affine-phase analysis.
///
/// @file

#include "quantum-mlir/Dialect/Quantum/Analysis/AffinePhaseAnalysisState.h"

#include "quantum-mlir/Dialect/Quantum/IR/QuantumTypes.h"

#include <cassert>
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

void AffinePhaseLattice::prepareBindings(
    llvm::ArrayRef<AffineQuantumValueState> bindings)
{
    assert(
        !context && values.empty()
        && "Bindings are prepared once before solving");
    values.assign(bindings.begin(), bindings.end());
}

ChangeResult AffinePhaseLattice::join(const AbstractDenseLattice &incoming)
{
    const auto &other = static_cast<const AffinePhaseLattice &>(incoming);
    if (!other.isInitialized()) return ChangeResult::NoChange;
    llvm::SmallVector<Value> outputs;
    for (const auto &value : other.values) outputs.push_back(value.value);
    auto changed = join(other.context, outputs, other.values);
    assert(
        llvm::succeeded(changed)
        && "Dense joins require aligned bindings and signatures");
    return *changed;
}

llvm::FailureOr<ChangeResult> AffinePhaseLattice::join(
    AffinePhaseRelationRef incoming,
    ValueRange outputs,
    llvm::ArrayRef<AffineQuantumValueState> incomingValues)
{
    if (!incoming) return llvm::failure();
    llvm::DenseSet<Value> seen;
    size_t index = 0;
    for (Value output : outputs) {
        if (!output || !seen.insert(output).second) return llvm::failure();
        auto width = quantumWidth(output.getType());
        if (llvm::failed(width)) return llvm::failure();
        if (!*width) continue;
        if (index >= incomingValues.size()) return llvm::failure();
        const auto &value = incomingValues[index++];
        if (output != value.value || value.lanes.size() != *width)
            return llvm::failure();
        for (const auto &lane : value.lanes)
            if (!lane || llvm::failed(incoming->normalize(*lane)))
                return llvm::failure();
    }
    if (index != incomingValues.size()) return llvm::failure();
    if (!context) {
        // Setup may reserve only the results declared fresh by the interface.
        for (const auto &prepared : values) {
            auto binding =
                llvm::find_if(incomingValues, [&](const auto &value) {
                    return value.value == prepared.value;
                });
            if (binding == incomingValues.end()
                || binding->lanes != prepared.lanes)
                return llvm::failure();
        }
        values.assign(incomingValues.begin(), incomingValues.end());
        context = std::move(incoming);
        return ChangeResult::Change;
    }
    // Relation growth must not rebind existing producer lanes.
    if (values.size() != incomingValues.size()) return llvm::failure();
    for (auto [left, right] : llvm::zip_equal(values, incomingValues))
        if (left.value != right.value || left.lanes != right.lanes)
            return llvm::failure();
    if (context == incoming) return ChangeResult::NoChange;
    auto next = context->join(*incoming);
    if (llvm::failed(next)) return llvm::failure();
    if (*context == *next) return ChangeResult::NoChange;
    context = std::make_shared<const gf2::GF2AffineRelation>(std::move(*next));
    return ChangeResult::Change;
}

const AffineQuantumValueState* AffinePhaseLattice::lookup(Value value) const
{
    if (!context) return nullptr;
    auto found = llvm::find_if(values, [&](const auto &state) {
        return state.value == value;
    });
    return found == values.end() ? nullptr : &*found;
}

void AffinePhaseLattice::print(llvm::raw_ostream &stream) const
{
    if (!context)
        stream << "uninitialized";
    else
        stream << "quantum tuple: " << values.size() << " values";
}

} // namespace mlir::quantum
