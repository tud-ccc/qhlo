//===- QuantumStatePromotionPolicy.h - Quantum construction ------*- C++
//-*-===//
#pragma once

#include "quantum-mlir/Transforms/StatePromotion.h"

namespace mlir::qillr {
/// Implements StatePromotionPolicy using Quantum state operations.
///
/// Each source allocation creates one Quantum allocation of the same extent.
/// Split and merge operations express access wiring without introducing new
/// storage. Current-state lookup and ownership remain with the generic driver.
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
} // namespace mlir::qillr
