//===- StatePromotionModels.h - QILLR promotion models -----------*- C++
//-*-===//
#pragma once

#include "quantum-mlir/Transforms/StatePromotion.h"

namespace mlir {
namespace qillr {

/// Conversion-owned structured models and shared source-identity cleanup.
void registerSCFStatePromotionModels(DialectRegistry &registry);
void cleanupQuantumStateRegions(
    Operation* converted,
    ConversionPatternRewriter &rewriter);

class QuantumStatePromotionPolicy final
        : public state_promotion::StatePromotionPolicy {
public:
    Type getStateType(Type referenceType, int64_t extent) const override;
    Value createInitialState(
        state_promotion::StateRoot root,
        ConversionPatternRewriter &rewriter) const override;
    SmallVector<Value> split(
        Location loc,
        Value input,
        ArrayRef<int64_t> counts,
        ConversionPatternRewriter &rewriter) const override;
    Value merge(
        Location loc,
        Type type,
        ValueRange inputs,
        ConversionPatternRewriter &rewriter) const override;
};
} // namespace qillr
} // namespace mlir
