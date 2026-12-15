#include "qasm/sema/ReferenceAnalysis.h"

#include "qasm/ast/AST.h"

#include <algorithm>
#include <llvm/ADT/DynamicAPInt.h>
#include <llvm/ADT/SmallVector.h>
#include <llvm/Support/CheckedArithmetic.h>
#include <mlir/Analysis/Presburger/IntegerRelation.h>

namespace quantum::frontend {
namespace {
using llvm::DynamicAPInt;
namespace presburger = mlir::presburger;

std::optional<int64_t> narrow(const DynamicAPInt &value)
{
    if (value < INT64_MIN || value > INT64_MAX) return std::nullopt;
    return static_cast<int64_t>(value);
}

bool ownsStorage(const ast::Symbol &symbol)
{
    auto* declaration = symbol.declaration
                            ? std::get_if<ast::Stmt::VariableDeclaration>(
                                  &symbol.declaration->payload)
                            : nullptr;
    return declaration && declaration->kind == ast::SymbolKind::Variable
           && declaration->type.kind == ast::Type::Kind::Qubit
           && declaration->type.direction == ast::Direction::None;
}

ReferenceRelation compareRoots(const ast::Symbol* lhs, const ast::Symbol* rhs)
{
    if (!lhs || !rhs) return ReferenceRelation::Unknown;
    if (lhs == rhs) return ReferenceRelation::Overlapping;
    if (ownsStorage(*lhs) && ownsStorage(*rhs))
        return ReferenceRelation::Disjoint;
    // Checked callable arguments bind distinct locations to quantum formals.
    if (lhs->parameterOf && lhs->parameterOf == rhs->parameterOf
        && (lhs->parameterOf->kind == ast::SymbolKind::Gate
            || lhs->parameterOf->kind == ast::SymbolKind::Subroutine))
        return ReferenceRelation::Disjoint;
    return ReferenceRelation::Unknown;
}

bool progressionsOverlap(
    const ast::ReferenceSegment &lhs,
    const ast::ReferenceSegment &rhs,
    std::optional<int64_t> positionDifference)
{
    presburger::IntegerPolyhedron intersection(
        presburger::PresburgerSpace::getSetSpace(2));
    intersection.addBound(presburger::BoundType::LB, 0, 0);
    intersection.addBound(
        presburger::BoundType::UB,
        0,
        static_cast<int64_t>(lhs.size() - 1));
    intersection.addBound(presburger::BoundType::LB, 1, 0);
    intersection.addBound(
        presburger::BoundType::UB,
        1,
        static_cast<int64_t>(rhs.size() - 1));
    // Equal locations require a bounded integer solution for both positions.
    intersection.addEquality(
        llvm::SmallVector<DynamicAPInt>{
            DynamicAPInt(lhs.stride),
            -DynamicAPInt(rhs.stride),
            DynamicAPInt(lhs.start) - DynamicAPInt(rhs.start)});
    if (positionDifference)
        intersection.addEquality(
            llvm::SmallVector<DynamicAPInt>{
                DynamicAPInt(1),
                DynamicAPInt(-1),
                DynamicAPInt(*positionDifference)});
    return !intersection.isIntegerEmpty();
}

std::optional<ast::ReferenceSegment> selectSegment(
    const ast::ReferenceSegment &segment,
    int64_t base,
    int64_t start,
    int64_t stride,
    uint64_t count)
{
    DynamicAPInt step(stride);
    auto offset = DynamicAPInt(start) - base;
    auto low = -offset;
    auto high = DynamicAPInt(segment.size() - 1) - offset;
    // Clip the selection's positions to this segment's logical interval.
    auto first =
        std::max(DynamicAPInt(0), llvm::ceilDiv(stride > 0 ? low : high, step));
    auto last = std::min(
        DynamicAPInt(count - 1),
        llvm::floorDiv(stride > 0 ? high : low, step));
    if (first > last) return std::nullopt;
    auto physicalIndex = [&](const DynamicAPInt &position) {
        return narrow(
            DynamicAPInt(segment.start)
            + (offset + step * position) * DynamicAPInt(segment.stride));
    };
    auto physicalStart = physicalIndex(first);
    auto physicalEnd = physicalIndex(last);
    auto physicalStride = first == last
                              ? std::optional<int64_t>(1)
                              : narrow(step * DynamicAPInt(segment.stride));
    if (!physicalStart || !physicalEnd || !physicalStride) return std::nullopt;
    return ast::ReferenceSegment{
        segment.root,
        *physicalStart,
        *physicalStride,
        *physicalEnd};
}

ReferenceRelation compareSegments(
    const ast::ReferenceSegment &lhs,
    const ast::ReferenceSegment &rhs,
    std::optional<int64_t> positionDifference = std::nullopt)
{
    auto roots = compareRoots(lhs.root, rhs.root);
    if (roots != ReferenceRelation::Overlapping) return roots;
    return progressionsOverlap(lhs, rhs, positionDifference)
               ? ReferenceRelation::Overlapping
               : ReferenceRelation::Disjoint;
}
} // namespace

std::optional<uint64_t> normalizeIndex(int64_t index, uint64_t extent)
{
    if (extent > uint64_t(INT64_MAX)) return std::nullopt;
    auto normalized =
        index < 0 ? llvm::checkedAdd(index, static_cast<int64_t>(extent))
                  : std::optional<int64_t>(index);
    if (!normalized || *normalized < 0 || uint64_t(*normalized) >= extent)
        return std::nullopt;
    return static_cast<uint64_t>(*normalized);
}

std::optional<ast::ReferenceLocation>
resolveElement(const ast::ReferenceView &view, uint64_t position)
{
    if (position >= view.extent) return std::nullopt;
    for (const auto &segment : view.segments) {
        if (position < segment.size()) {
            auto index = narrow(
                DynamicAPInt(segment.start)
                + DynamicAPInt(segment.stride) * DynamicAPInt(position));
            if (!index) return std::nullopt;
            return ast::ReferenceLocation{segment.root, *index};
        }
        position -= segment.size();
    }
    return std::nullopt;
}

bool appendReference(
    ast::ReferenceView &target,
    const ast::ReferenceView &source)
{
    auto extent = llvm::checkedAddUnsigned(target.extent, source.extent);
    if (!extent || *extent > uint64_t(INT64_MAX)) return false;
    target.segments.insert(
        target.segments.end(),
        source.segments.begin(),
        source.segments.end());
    target.extent = *extent;
    return true;
}

std::optional<ast::ReferenceView> selectReference(
    const ast::ReferenceView &view,
    int64_t start,
    int64_t stride,
    uint64_t count)
{
    if (!stride || !count || count > uint64_t(INT64_MAX)
        || view.extent > uint64_t(INT64_MAX) || start < 0
        || uint64_t(start) >= view.extent)
        return std::nullopt;
    auto last = narrow(
        DynamicAPInt(start) + DynamicAPInt(stride) * DynamicAPInt(count - 1));
    if (!last || *last < 0 || uint64_t(*last) >= view.extent)
        return std::nullopt;
    ast::ReferenceView result;
    int64_t base = 0;
    for (const auto &segment : view.segments) {
        if (auto selected =
                selectSegment(segment, base, start, stride, count)) {
            result.segments.push_back(*selected);
            result.extent += selected->size();
        }
        base += segment.size();
    }
    if (stride < 0)
        std::reverse(result.segments.begin(), result.segments.end());
    if (result.extent != count) return std::nullopt;
    return result;
}

ReferenceRelation
compareLocations(ast::ReferenceLocation lhs, ast::ReferenceLocation rhs)
{
    auto roots = compareRoots(lhs.root, rhs.root);
    if (roots != ReferenceRelation::Overlapping) return roots;
    return lhs.index == rhs.index ? ReferenceRelation::Overlapping
                                  : ReferenceRelation::Disjoint;
}

ReferenceRelation
compareOverlap(const ast::ReferenceView &lhs, const ast::ReferenceView &rhs)
{
    auto result = ReferenceRelation::Disjoint;
    for (const auto &a : lhs.segments)
        for (const auto &b : rhs.segments) {
            auto relation = compareSegments(a, b);
            if (relation == ReferenceRelation::Overlapping) return relation;
            if (relation == ReferenceRelation::Unknown) result = relation;
        }
    return result;
}

ReferenceRelation
compareBroadcastOverlap(const ast::Expr &lhs, const ast::Expr &rhs)
{
    bool scalar = lhs.type->shape.empty() || rhs.type->shape.empty();
    auto result = ReferenceRelation::Disjoint;
    uint64_t lhsBase = 0;
    for (const auto &a : lhs.reference->segments) {
        uint64_t lhsEnd = lhsBase + a.size();
        uint64_t rhsBase = 0;
        for (const auto &b : rhs.reference->segments) {
            uint64_t rhsEnd = rhsBase + b.size();
            if (scalar
                || std::max(lhsBase, rhsBase) < std::min(lhsEnd, rhsEnd)) {
                // Register positions advance together; scalars repeat in every
                // lane.
                auto difference =
                    scalar ? std::nullopt
                           : std::optional<int64_t>(
                                 int64_t(lhsBase) - int64_t(rhsBase));
                auto relation = compareSegments(a, b, difference);
                if (relation == ReferenceRelation::Overlapping) return relation;
                if (relation == ReferenceRelation::Unknown) result = relation;
            }
            rhsBase = rhsEnd;
        }
        lhsBase = lhsEnd;
    }
    return result;
}

ReferenceRelation internalOverlap(const ast::ReferenceView &view)
{
    auto result = ReferenceRelation::Disjoint;
    for (size_t i = 0; i < view.segments.size(); ++i)
        for (size_t j = 0; j < i; ++j) {
            auto relation = compareSegments(view.segments[i], view.segments[j]);
            if (relation == ReferenceRelation::Overlapping) return relation;
            if (relation == ReferenceRelation::Unknown) result = relation;
        }
    return result;
}
} // namespace quantum::frontend
