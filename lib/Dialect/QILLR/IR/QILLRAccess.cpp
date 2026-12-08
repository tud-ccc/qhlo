//===- QILLRAccess.cpp - Constant register access resolution
//---------------===//
//
//===----------------------------------------------------------------------===//

#include "quantum-mlir/Dialect/QILLR/IR/QILLRAccess.h"

#include "mlir/Analysis/Presburger/IntegerRelation.h"
#include "mlir/IR/BuiltinAttributes.h"
#include "mlir/IR/PatternMatch.h"
#include "quantum-mlir/Dialect/QILLR/IR/QILLRAttributes.h"
#include "quantum-mlir/Dialect/QILLR/IR/QILLROps.h"

#include "llvm/ADT/TypeSwitch.h"
#include "llvm/Support/MathExtras.h"

#include <limits>

namespace mlir::qillr {

std::pair<Value, int64_t>
ResolvedRegisterAccess::getElement(uint64_t position) const
{
    if (scalar) position = 0;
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

llvm::SmallVector<RegisterOperandGroup>
getRegisterOperandGroups(Operation* operation)
{
    llvm::SmallVector<RegisterOperandGroup> groups;
    llvm::TypeSwitch<Operation*>(operation)
        .Case<
            HOp,
            XOp,
            ZOp,
            YOp,
            SOp,
            SXOp,
            SdgOp,
            TOp,
            TdgOp,
            IdOp,
            RxOp,
            RzOp,
            RyOp,
            PhaseOp,
            U3Op,
            U2Op,
            U1Op,
            ResetOp,
            DeallocateOp>([&](auto op) {
            groups.push_back(
                {op.getInput(),
                 op.getInputAccessesAttr(),
                 op.getIndex(),
                 "inputAccesses",
                 "index"});
        })
        .Case<CNOTOp, CZOp, CRzOp, CRyOp, CU1Op>([&](auto op) {
            groups.push_back(
                {op.getControl(),
                 op.getControlAccessesAttr(),
                 op.getControlIndex(),
                 "controlAccesses",
                 "controlIndex"});
            groups.push_back(
                {op.getTarget(),
                 op.getTargetAccessesAttr(),
                 op.getTargetIndex(),
                 "targetAccesses",
                 "targetIndex"});
        })
        .Case<SwapOp>([&](auto op) {
            groups.push_back(
                {op.getLhs(),
                 op.getLhsAccessesAttr(),
                 op.getLhsIndex(),
                 "lhsAccesses",
                 "lhsIndex"});
            groups.push_back(
                {op.getRhs(),
                 op.getRhsAccessesAttr(),
                 op.getRhsIndex(),
                 "rhsAccesses",
                 "rhsIndex"});
        })
        .Case<CCXOp>([&](auto op) {
            groups.push_back(
                {op.getControl1(),
                 op.getControl1AccessesAttr(),
                 op.getControl1Index(),
                 "control1Accesses",
                 "control1Index"});
            groups.push_back(
                {op.getControl2(),
                 op.getControl2AccessesAttr(),
                 op.getControl2Index(),
                 "control2Accesses",
                 "control2Index"});
            groups.push_back(
                {op.getTarget(),
                 op.getTargetAccessesAttr(),
                 op.getTargetIndex(),
                 "targetAccesses",
                 "targetIndex"});
        })
        .Case<CSwapOp>([&](auto op) {
            groups.push_back(
                {op.getControl(),
                 op.getControlAccessesAttr(),
                 op.getControlIndex(),
                 "controlAccesses",
                 "controlIndex"});
            groups.push_back(
                {op.getLhs(),
                 op.getLhsAccessesAttr(),
                 op.getLhsIndex(),
                 "lhsAccesses",
                 "lhsIndex"});
            groups.push_back(
                {op.getRhs(),
                 op.getRhsAccessesAttr(),
                 op.getRhsIndex(),
                 "rhsAccesses",
                 "rhsIndex"});
        })
        .Case<BarrierOp>([&](auto op) {
            groups.push_back(
                {op.getInput(),
                 op.getInputAccessesAttr(),
                 std::nullopt,
                 "inputAccesses",
                 "index"});
        })
        .Case<MeasureOp>([&](auto op) {
            groups.push_back(
                {op.getInput(),
                 op.getInputAccessesAttr(),
                 op.getInputIndex(),
                 "inputAccesses",
                 "inputIndex"});
            groups.push_back(
                {op.getResult(),
                 op.getResultAccessesAttr(),
                 op.getResultIndex(),
                 "resultAccesses",
                 "resultIndex"});
        })
        .Default([](Operation*) {});
    return groups;
}

FailureOr<ResolvedRegisterAccess>
resolveRegisterAccess(Operation* op, const RegisterOperandGroup &group)
{
    if (group.registers.empty()) {
        op->emitOpError("register operand groups must not be empty");
        return failure();
    }
    ArrayAttr accesses = group.accesses;
    if (auto barrier = llvm::dyn_cast<BarrierOp>(op)) {
        if (barrier.getIndices()) {
            if (accesses) {
                op->emitOpError("cannot combine indices and inputAccesses");
                return failure();
            }
            accesses = *barrier.getIndices();
        }
    }
    if (accesses && group.legacyIndex) {
        op->emitOpError() << "cannot combine " << group.accessName << " and "
                          << group.indexName;
        return failure();
    }
    if (accesses && accesses.size() != group.registers.size()) {
        op->emitOpError()
            << group.accessName << " must have one entry per register operand";
        return failure();
    }
    if (group.legacyIndex && group.registers.size() != 1) {
        op->emitOpError()
            << group.indexName << " requires exactly one register operand";
        return failure();
    }
    ResolvedRegisterAccess access;
    for (auto [position, reg] : llvm::enumerate(group.registers)) {
        Attribute descriptor = accesses ? accesses[position] : Attribute();
        int64_t extent = llvm::isa<QRegType>(reg.getType())
                             ? llvm::cast<QRegType>(reg.getType()).getSize()
                             : llvm::cast<RRegType>(reg.getType()).getSize();
        RegisterAccessSegment segment{reg, 0, 1, static_cast<uint64_t>(extent)};
        bool scalar = false;
        if (group.legacyIndex) {
            segment.start = *group.legacyIndex;
            segment.count = 1;
            scalar = true;
        } else if (
            auto index = llvm::dyn_cast_if_present<IntegerAttr>(descriptor)) {
            // The old barrier index list uses i64 attributes.
            if (!index.getType().isIndex() && !llvm::isa<BarrierOp>(op)) {
                op->emitOpError("scalar accesses must have index type");
                return failure();
            }
            segment.start = index.getInt();
            segment.count = 1;
            scalar = true;
        } else if (
            auto range = llvm::dyn_cast_if_present<RangeAttr>(descriptor)) {
            segment.start = range.getStart();
            segment.stride = range.getStride();
            segment.count = range.getNumElements();
        } else if (descriptor && !llvm::isa<UnitAttr>(descriptor)) {
            op->emitOpError(
                "access entries must be index integers, ranges, or unit");
            return failure();
        }
        int64_t last =
            segment.start
            + static_cast<int64_t>(segment.count - 1) * segment.stride;
        if (segment.start < 0 || segment.start >= extent || last < 0
            || last >= extent) {
            op->emitOpError("register access is out of bounds");
            return failure();
        }
        if (segment.count
            > static_cast<uint64_t>(std::numeric_limits<int64_t>::max())
                  - access.count) {
            op->emitOpError("logical register extent overflows int64");
            return failure();
        }
        access.count += segment.count;
        access.scalar = group.registers.size() == 1 && scalar;
        access.segments.push_back(segment);
    }
    return access;
}

FailureOr<llvm::SmallVector<ResolvedRegisterAccess>>
resolveRegisterAccesses(Operation* op)
{
    llvm::SmallVector<ResolvedRegisterAccess> resolved;
    for (const auto &group : getRegisterOperandGroups(op)) {
        auto access = resolveRegisterAccess(op, group);
        if (failed(access)) return failure();
        resolved.push_back(std::move(*access));
    }
    return resolved;
}

/// Detect repeated locations within the same backing SSA register without
/// enumerating its elements. Different SSA registers may still alias; this is
/// a verifier for provable duplicates, not a general alias analysis.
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
int64_t getReferenceSize(Type type)
{
    if (auto quantum = llvm::dyn_cast<QRegType>(type)) return quantum.getSize();
    return llvm::cast<RRegType>(type).getSize();
}

// Resolve view provenance without enumerating register elements. A subview's
// progression intersects each source segment in a progression of its own.
SmallVector<RegisterAccessSegment> resolveReference(Value value)
{
    if (auto concat = value.getDefiningOp<ConcatOp>()) {
        SmallVector<RegisterAccessSegment> segments;
        for (Value input : concat.getInputs())
            llvm::append_range(segments, resolveReference(input));
        return segments;
    }
    auto subview = value.getDefiningOp<SubviewOp>();
    if (!subview)
        return {
            {value, 0, 1, uint64_t(getReferenceSize(value.getType()))}
        };
    auto source = resolveReference(subview.getSource());
    SmallVector<RegisterAccessSegment> selected;
    int64_t offset = subview.getOffsetAttr().getInt();
    int64_t size = subview.getSizeAttr().getInt();
    int64_t stride = size == 1 ? 1 : subview.getStrideAttr().getInt();
    int64_t begin = 0;
    for (const auto &segment : source) {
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
            selected.push_back(
                {segment.reg,
                 segment.start + index * segment.stride,
                 first == last ? 1 : stride * segment.stride,
                 uint64_t(last - first + 1)});
        }
        begin = end + 1;
    }
    if (stride < 0) std::reverse(selected.begin(), selected.end());
    return selected;
}
} // namespace

Value SubviewOp::getViewSource() { return getSource(); }

LogicalResult SubviewOp::verify()
{
    int64_t offset = getOffsetAttr().getInt();
    int64_t size = getSizeAttr().getInt();
    int64_t stride = getStrideAttr().getInt();
    if (size <= 0) return emitOpError("size must be positive");
    if (stride == 0) return emitOpError("stride must be nonzero");
    if (size != getReferenceSize(getResult().getType()))
        return emitOpError("result extent must match size");
    int64_t extent = getReferenceSize(getSource().getType());
    // Division avoids overflowing the endpoint computation, even for INT64_MIN.
    if (offset < 0 || offset >= extent
        || (stride > 0 && size - 1 > (extent - 1 - offset) / stride)
        || (stride < 0
            && uint64_t(size - 1)
                   > uint64_t(offset) / (uint64_t(0) - uint64_t(stride))))
        return emitOpError("selection is out of bounds");
    return success();
}

LogicalResult ConcatOp::verify()
{
    if (getInputs().empty()) return emitOpError("requires at least one input");
    int64_t extent = 0;
    for (Value input : getInputs()) {
        int64_t size = getReferenceSize(input.getType());
        if (size > std::numeric_limits<int64_t>::max() - extent)
            return emitOpError("concatenated extent overflows int64");
        extent += size;
    }
    if (extent != getReferenceSize(getResult().getType()))
        return emitOpError("result extent must equal the sum of input extents");
    auto segments = resolveReference(getResult());
    for (size_t i = 0; i < segments.size(); ++i)
        for (size_t j = 0; j < i; ++j)
            if (segmentsProvablyOverlap(segments[i], segments[j]))
                return emitOpError(
                    "concatenation contains duplicate storage locations");
    return success();
}

LogicalResult verifyRegisterAccesses(Operation* op)
{
    auto accesses = resolveRegisterAccesses(op);
    if (failed(accesses)) return failure();
    if (llvm::isa<BarrierOp>(op)) return success();
    for (const auto &access : *accesses)
        for (size_t i = 0; i < access.segments.size(); ++i)
            for (size_t j = 0; j < i; ++j)
                if (segmentsProvablyOverlap(
                        access.segments[i],
                        access.segments[j]))
                    return op->emitOpError(
                        "a logical register selection must not contain "
                        "duplicate storage locations");
    std::optional<uint64_t> extent;
    bool measure = llvm::isa<MeasureOp>(op);
    for (const auto &access : *accesses) {
        if (access.scalar && !measure) continue;
        if (extent && *extent != access.count)
            return op->emitOpError(
                "register selections must have equal lengths; only scalar "
                "accesses broadcast");
        extent = access.count;
    }
    return success();
}

LogicalResult expandRegisterAccesses(Operation* root)
{
    llvm::SmallVector<Operation*> operations;
    root->walk([&](Operation* op) {
        if (!getRegisterOperandGroups(op).empty()) operations.push_back(op);
    });
    // Validate before rewriting so that a malformed selection never becomes a
    // partially expanded operation.
    for (Operation* op : operations)
        if (failed(verifyRegisterAccesses(op))) return failure();

    IRRewriter rewriter(root->getContext());
    for (Operation* op : operations) {
        auto groups = getRegisterOperandGroups(op);
        auto accesses = *resolveRegisterAccesses(op);
        rewriter.setInsertionPoint(op);
        if (llvm::isa<BarrierOp>(op)) {
            llvm::SmallVector<Value> registers;
            llvm::SmallVector<Attribute> indices;
            for (uint64_t i = 0; i < accesses.front().count; ++i) {
                auto [reg, index] = accesses.front().getElement(i);
                registers.push_back(reg);
                indices.push_back(rewriter.getI64IntegerAttr(index));
            }
            Operation* barrier = rewriter.clone(*op);
            barrier->setOperands(registers);
            barrier->removeAttr("inputAccesses");
            barrier->setAttr("indices", rewriter.getArrayAttr(indices));
            rewriter.eraseOp(op);
            continue;
        }
        uint64_t count = 1;
        for (const auto &access : accesses)
            if (!access.scalar) count = access.count;
        // Each physical register group occupies a contiguous operand range.
        // Non-register operands (angles) retain their original positions.
        for (uint64_t lane = 0; lane < count; ++lane) {
            llvm::SmallVector<Value> operands;
            llvm::SmallVector<int64_t> indices;
            unsigned operand = 0;
            unsigned groupIndex = 0;
            while (operand < op->getNumOperands()) {
                if (groupIndex < groups.size()
                    && op->getOperand(operand)
                           == groups[groupIndex].registers.front()) {
                    auto [reg, index] = accesses[groupIndex].getElement(lane);
                    operands.push_back(reg);
                    indices.push_back(index);
                    operand += groups[groupIndex].registers.size();
                    ++groupIndex;
                } else {
                    operands.push_back(op->getOperand(operand++));
                }
            }
            Operation* scalar = rewriter.clone(*op);
            scalar->setOperands(operands);
            if (auto sizes = op->getAttrOfType<DenseI32ArrayAttr>(
                    "operandSegmentSizes")) {
                llvm::SmallVector<int32_t> scalarSizes(sizes.size(), 1);
                scalar->setAttr(
                    "operandSegmentSizes",
                    rewriter.getDenseI32ArrayAttr(scalarSizes));
            }
            for (const auto &group : groups)
                scalar->removeAttr(group.accessName);
            // Legacy indices are native properties, not inherent attributes.
            // Update their serialized properties instead of creating unrelated
            // discardable attributes with the same names.
            NamedAttrList properties(
                llvm::cast<DictionaryAttr>(scalar->getPropertiesAsAttribute()));
            for (auto [i, group] : llvm::enumerate(groups))
                properties.set(
                    group.indexName,
                    rewriter.getArrayAttr(
                        {rewriter.getI64IntegerAttr(indices[i])}));
            if (failed(scalar->setPropertiesFromAttribute(
                    properties.getDictionary(root->getContext()),
                    [&] {
                        return scalar->emitOpError(
                            "invalid scalar access properties");
                    })))
                return failure();
        }
        rewriter.eraseOp(op);
    }
    return success();
}

LogicalResult HOp::verify() { return verifyRegisterAccesses(*this); }
LogicalResult XOp::verify() { return verifyRegisterAccesses(*this); }
LogicalResult ZOp::verify() { return verifyRegisterAccesses(*this); }
LogicalResult YOp::verify() { return verifyRegisterAccesses(*this); }
LogicalResult SOp::verify() { return verifyRegisterAccesses(*this); }
LogicalResult SXOp::verify() { return verifyRegisterAccesses(*this); }
LogicalResult SdgOp::verify() { return verifyRegisterAccesses(*this); }
LogicalResult TOp::verify() { return verifyRegisterAccesses(*this); }
LogicalResult TdgOp::verify() { return verifyRegisterAccesses(*this); }
LogicalResult IdOp::verify() { return verifyRegisterAccesses(*this); }
LogicalResult CNOTOp::verify() { return verifyRegisterAccesses(*this); }
LogicalResult CZOp::verify() { return verifyRegisterAccesses(*this); }
LogicalResult SwapOp::verify() { return verifyRegisterAccesses(*this); }
LogicalResult RxOp::verify() { return verifyRegisterAccesses(*this); }
LogicalResult RzOp::verify() { return verifyRegisterAccesses(*this); }
LogicalResult RyOp::verify() { return verifyRegisterAccesses(*this); }
LogicalResult PhaseOp::verify() { return verifyRegisterAccesses(*this); }
LogicalResult U3Op::verify() { return verifyRegisterAccesses(*this); }
LogicalResult U2Op::verify() { return verifyRegisterAccesses(*this); }
LogicalResult U1Op::verify() { return verifyRegisterAccesses(*this); }
LogicalResult CRzOp::verify() { return verifyRegisterAccesses(*this); }
LogicalResult CRyOp::verify() { return verifyRegisterAccesses(*this); }
LogicalResult CU1Op::verify() { return verifyRegisterAccesses(*this); }
LogicalResult CCXOp::verify() { return verifyRegisterAccesses(*this); }
LogicalResult CSwapOp::verify() { return verifyRegisterAccesses(*this); }
LogicalResult BarrierOp::verify() { return verifyRegisterAccesses(*this); }
LogicalResult MeasureOp::verify() { return verifyRegisterAccesses(*this); }
LogicalResult ResetOp::verify() { return verifyRegisterAccesses(*this); }
LogicalResult DeallocateOp::verify() { return verifyRegisterAccesses(*this); }

} // namespace mlir::qillr
