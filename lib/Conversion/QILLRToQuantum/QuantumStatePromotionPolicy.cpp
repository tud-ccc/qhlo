//===- QuantumStatePromotionPolicy.cpp - Quantum state construction -------===//
#include "quantum-mlir/Conversion/QILLRToQuantum/QuantumStatePromotionPolicy.h"

#include "quantum-mlir/Dialect/QILLR/IR/QILLRTypes.h"
#include "quantum-mlir/Dialect/Quantum/IR/QuantumOps.h"

namespace mlir::qillr {
Type QuantumStatePromotionPolicy::getStateType(
    Type referenceType,
    int64_t extent) const
{
    assert(isa<QRegType>(referenceType));
    return quantum::QubitType::get(referenceType.getContext(), extent);
}

Value QuantumStatePromotionPolicy::createInitialState(
    state_promotion::StateRoot root,
    ConversionPatternRewriter &rewriter) const
{
    Operation* source = root.reference.getDefiningOp();
    auto allocation = quantum::AllocOp::create(
        rewriter,
        source->getLoc(),
        getStateType(root.reference.getType(), root.extent));
    allocation->setAttrs(source->getAttrs());
    return allocation.getResult();
}

SmallVector<Value> QuantumStatePromotionPolicy::split(
    Location loc,
    Value input,
    ArrayRef<int64_t> counts,
    ConversionPatternRewriter &rewriter) const
{
    if (counts.size() == 1) return {input};
    SmallVector<Type> types;
    for (int64_t count : counts)
        types.push_back(quantum::QubitType::get(rewriter.getContext(), count));
    auto split = quantum::SplitOp::create(rewriter, loc, types, input);
    return SmallVector<Value>(split.getResults());
}

Value QuantumStatePromotionPolicy::merge(
    Location loc,
    Type type,
    ValueRange inputs,
    ConversionPatternRewriter &rewriter) const
{
    if (inputs.size() == 1) return inputs.front();
    return quantum::MergeOp::create(rewriter, loc, type, inputs).getResult();
}

} // namespace mlir::qillr
