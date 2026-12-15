//===- StatePromotionUtils.h - Shared QILLR lifting utilities ----*- C++
//-*-===//
#pragma once

#include "quantum-mlir/Transforms/StatePromotionInterfaces.h"

namespace mlir::qillr {
/// Preserve source operand order, including interleaved classical operands.
SmallVector<Value> getQuantumOperands(Operation* op);
SmallVector<state_promotion::StateAccess>
getQuantumStateAccesses(Operation* op);

/// QILLR references must not cross unmodeled function or operation boundaries.
bool hasLegalStatePromotionTypes(Operation* op);

/// State accesses require a single-block modeled region or classical callable.
StringRef getScopeUnsupportedReason(Operation* op);

/// Erase consumed reference DAGs and temporary borrowed-reference arguments.
void cleanupQuantumStateRegions(
    Operation* converted,
    ConversionPatternRewriter &rewriter);
} // namespace mlir::qillr
