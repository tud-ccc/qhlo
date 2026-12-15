//===- StatePromotionInterfaces.h - State promotion contracts ----*- C++
//-*-===//
#pragma once

#include "mlir/IR/OpDefinition.h"
#include "mlir/IR/ValueRange.h"
#include "mlir/Support/LogicalResult.h"

#include "llvm/ADT/SmallVector.h"
#include "llvm/ADT/StringRef.h"

#include <cstdint>

namespace mlir {
class ConversionPatternRewriter;

namespace state_promotion {
struct StateRoot {
    Value reference;
    int64_t extent;
};

/// A borrowed source root and its incoming state in a converted region.
struct StateBinding {
    StateRoot root;
    Value incoming;
};

/// One atomic rewrite's successor states and ordinary source-result
/// replacements.
struct StateAccessRewrite {
    SmallVector<Value> states;
    SmallVector<Value> replacements;
};

/// One region's explicit incoming environment. Captured roots retain their
/// source identity while incoming states may be captures or region arguments.
struct StateRegionBinding {
    Region* region;
    SmallVector<StateBinding> bindings;
};

struct StateRegionSetup {
    Operation* converted;
    SmallVector<StateRegionBinding> regions;
};

struct StateRegionExit {
    Region* region;
    SmallVector<Value> states;
};

struct StateSegment {
    Value root;
    int64_t start;
    int64_t stride;
    uint64_t count;
};

struct StateReference {
    SmallVector<StateSegment> segments;
    uint64_t count = 0;
    bool hasUnknownProvenance = false;
    bool hasDistinctLocations = false;
};

/// Disjoint accesses preserve logical operands. Union accesses receive each
/// selected partition piece once, in first-encounter order, without retaining
/// duplicate logical operand groupings.
enum class StateOverlapPolicy { Disjoint, Union };

enum class StateAccessKind { Transition, LifetimeEnd };

struct StateAccess {
    Value reference;
    StateAccessKind kind;
};
} // namespace state_promotion
} // namespace mlir

#include "quantum-mlir/Transforms/StatePromotionInterfaces.h.inc"
