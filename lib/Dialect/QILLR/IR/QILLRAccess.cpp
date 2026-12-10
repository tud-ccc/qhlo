//===- QILLRAccess.cpp - Constant register access resolution
//---------------===//
//
//===----------------------------------------------------------------------===//

#include "quantum-mlir/Dialect/QILLR/IR/QILLRAccess.h"

#include "mlir/Analysis/Presburger/IntegerRelation.h"
#include "mlir/IR/BuiltinAttributes.h"
#include "quantum-mlir/Dialect/QILLR/IR/QILLROps.h"

#include "llvm/Support/CheckedArithmetic.h"
#include "llvm/Support/MathExtras.h"

#include <optional>

namespace mlir::qillr {

std::pair<Value, int64_t>
ResolvedRegisterAccess::getElement(uint64_t position) const
{
    if (count == 1) position = 0;
    for (const auto &segment : segments) {
        if (position < segment.count)
            return {
                segment.reg,
                segment.start
                    + static_cast<int64_t>(position) * segment.stride};
        position -= segment.count;
    }
    llvm_unreachable("logical register access is out of bounds");
}

namespace {
std::optional<int64_t> getReferenceSize(Type type)
{
    if (auto quantum = llvm::dyn_cast<QRegType>(type)) return quantum.getSize();
    if (auto result = llvm::dyn_cast<RRegType>(type)) return result.getSize();
    return std::nullopt;
}

bool validSelection(
    int64_t extent,
    int64_t offset,
    int64_t size,
    int64_t stride)
{
    if (extent <= 0 || size <= 0 || stride == 0 || offset < 0
        || offset >= extent)
        return false;
    if (stride > 0) return size - 1 <= (extent - 1 - offset) / stride;
    return uint64_t(size - 1)
           <= uint64_t(offset) / (uint64_t(0) - uint64_t(stride));
}

LogicalResult appendReference(
    ResolvedRegisterAccess &dest,
    const ResolvedRegisterAccess &source)
{
    if (source.count > uint64_t(INT64_MAX) - dest.count) return failure();
    dest.count += source.count;
    dest.hasUnknownProvenance |= source.hasUnknownProvenance;
    llvm::append_range(dest.segments, source.segments);
    return success();
}
} // namespace

FailureOr<ResolvedRegisterAccess> selectRegisterReference(
    const ResolvedRegisterAccess &reference,
    int64_t offset,
    int64_t size,
    int64_t stride)
{
    if (reference.count > uint64_t(INT64_MAX)
        || !validSelection(reference.count, offset, size, stride))
        return failure();
    ResolvedRegisterAccess selected;
    selected.count = size;
    selected.hasUnknownProvenance = reference.hasUnknownProvenance;
    // A singleton's stride does not affect its mapping, including INT64_MIN.
    if (size == 1) stride = 1;
    int64_t begin = 0;
    for (const auto &segment : reference.segments) {
        int64_t end = begin + static_cast<int64_t>(segment.count) - 1;
        int64_t first, last;
        if (stride > 0) {
            first = std::max(
                int64_t(0),
                llvm::divideCeilSigned(begin - offset, stride));
            last = std::min(
                size - 1,
                llvm::divideFloorSigned(end - offset, stride));
        } else {
            first = std::max(
                int64_t(0),
                llvm::divideCeilSigned(offset - end, -stride));
            last = std::min(
                size - 1,
                llvm::divideFloorSigned(offset - begin, -stride));
        }
        if (first <= last) {
            int64_t index = offset + first * stride - begin;
            auto start =
                llvm::checkedMulAdd(index, segment.stride, segment.start);
            auto step = first == last
                            ? std::optional<int64_t>(1)
                            : llvm::checkedMul(stride, segment.stride);
            if (!start || !step) return failure();
            selected.segments.push_back(
                {segment.reg, *start, *step, uint64_t(last - first + 1)});
        }
        begin = end + 1;
    }
    if (stride < 0)
        std::reverse(selected.segments.begin(), selected.segments.end());
    return selected;
}

FailureOr<ResolvedRegisterAccess> resolveRegisterReference(Value value)
{
    if (!value) return failure();
    auto extent = getReferenceSize(value.getType());
    if (!extent || *extent <= 0) return failure();
    if (auto concat = value.getDefiningOp<ConcatOp>()) {
        if (concat.getInputs().empty()) return failure();
        ResolvedRegisterAccess resolved;
        for (Value input : concat.getInputs()) {
            if (input.getType().getTypeID() != value.getType().getTypeID())
                return failure();
            auto child = resolveRegisterReference(input);
            if (failed(child) || failed(appendReference(resolved, *child)))
                return failure();
        }
        if (resolved.count != uint64_t(*extent)) return failure();
        return resolved;
    }
    if (auto subview = value.getDefiningOp<SubviewOp>()) {
        auto size = subview.getStaticSize();
        if (failed(size)
            || subview.getSource().getType().getTypeID()
                   != value.getType().getTypeID()
            || *size != *extent)
            return failure();
        auto source = resolveRegisterReference(subview.getSource());
        if (failed(source)
            || uint64_t(subview.getStopAttr().getInt()) >= source->count)
            return failure();
        return selectRegisterReference(
            *source,
            subview.getStartAttr().getInt(),
            *extent,
            subview.getStrideAttr().getInt());
    }
    ResolvedRegisterAccess resolved;
    resolved.count = *extent;
    resolved.segments.push_back({value, 0, 1, uint64_t(*extent)});
    resolved.hasUnknownProvenance = !llvm::isa<BlockArgument>(value)
                                    && !value.getDefiningOp<AllocOp>()
                                    && !value.getDefiningOp<AllocResultOp>();
    return resolved;
}

static bool segmentsProvablyOverlap(
    const RegisterAccessSegment &lhs,
    const RegisterAccessSegment &rhs)
{
    if (lhs.reg != rhs.reg) return false;
    presburger::IntegerPolyhedron intersection(
        presburger::PresburgerSpace::getSetSpace(2));
    intersection.addBound(presburger::BoundType::LB, 0, 0);
    intersection.addBound(
        presburger::BoundType::UB,
        0,
        static_cast<int64_t>(lhs.count - 1));
    intersection.addBound(presburger::BoundType::LB, 1, 0);
    intersection.addBound(
        presburger::BoundType::UB,
        1,
        static_cast<int64_t>(rhs.count - 1));
    llvm::SmallVector<llvm::DynamicAPInt> equation{
        llvm::DynamicAPInt(lhs.stride),
        -llvm::DynamicAPInt(rhs.stride),
        llvm::DynamicAPInt(lhs.start) - llvm::DynamicAPInt(rhs.start)};
    intersection.addEquality(equation);
    return !intersection.isIntegerEmpty();
}

namespace {
ReferenceOverlap getSegmentOverlap(
    const RegisterAccessSegment &lhs,
    const RegisterAccessSegment &rhs)
{
    if (lhs.reg == rhs.reg)
        return segmentsProvablyOverlap(lhs, rhs) ? ReferenceOverlap::Overlapping
                                                 : ReferenceOverlap::Disjoint;
    if (lhs.reg.getType().getTypeID() != rhs.reg.getType().getTypeID())
        return ReferenceOverlap::Disjoint;
    bool lhsAllocation = lhs.reg.getDefiningOp<AllocOp>()
                         || lhs.reg.getDefiningOp<AllocResultOp>();
    bool rhsAllocation = rhs.reg.getDefiningOp<AllocOp>()
                         || rhs.reg.getDefiningOp<AllocResultOp>();
    if (lhsAllocation && rhsAllocation) return ReferenceOverlap::Disjoint;
    return ReferenceOverlap::Unknown;
}
} // namespace

ReferenceOverlap getRegisterOverlap(
    const ResolvedRegisterAccess &lhs,
    const ResolvedRegisterAccess &rhs)
{
    auto relation = ReferenceOverlap::Disjoint;
    for (const auto &a : lhs.segments)
        for (const auto &b : rhs.segments) {
            auto overlap = getSegmentOverlap(a, b);
            if (overlap == ReferenceOverlap::Overlapping) return overlap;
            if (overlap == ReferenceOverlap::Unknown) relation = overlap;
        }
    return relation;
}

ReferenceOverlap getRegisterSelfOverlap(const ResolvedRegisterAccess &reference)
{
    auto relation = ReferenceOverlap::Disjoint;
    for (size_t i = 0; i < reference.segments.size(); ++i)
        for (size_t j = 0; j < i; ++j) {
            auto overlap =
                getSegmentOverlap(reference.segments[i], reference.segments[j]);
            if (overlap == ReferenceOverlap::Overlapping) return overlap;
            if (overlap == ReferenceOverlap::Unknown) relation = overlap;
        }
    return relation;
}

} // namespace mlir::qillr
