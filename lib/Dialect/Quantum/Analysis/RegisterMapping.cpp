//===- RegisterMapping.cpp - Register mapping values ----------------------===//

#include "quantum-mlir/Dialect/Quantum/Analysis/RegisterMapping.h"

#include <algorithm>
#include <cassert>
#include <cstddef>
#include <llvm/ADT/STLExtras.h>
#include <llvm/Support/CheckedArithmetic.h>
#include <llvm/Support/MathExtras.h>
#include <llvm/Support/raw_ostream.h>
#include <mlir/IR/OperationSupport.h>
#include <utility>

namespace {

uint64_t magnitude(int64_t stride)
{
    // Unsigned subtraction also handles INT64_MIN without signed overflow.
    return stride < 0 ? uint64_t(0) - uint64_t(stride) : uint64_t(stride);
}

llvm::FailureOr<uint64_t>
progressionSize(int64_t start, int64_t stop, int64_t stride)
{
    if (start < 0 || stop < 0 || stride == 0) return llvm::failure();
    if ((stride > 0 && start > stop) || (stride < 0 && start < stop))
        return llvm::failure();
    uint64_t distance = start > stop ? start - stop : stop - start;
    return distance / magnitude(stride) + 1;
}

int64_t indexAt(int64_t start, int64_t stride, uint64_t position)
{
    // Validated positions keep the displacement and result within INT64_MAX.
    uint64_t displacement = position * magnitude(stride);
    return stride > 0 ? uint64_t(start) + displacement
                      : uint64_t(start) - displacement;
}

} // namespace

namespace mlir::quantum {

llvm::FailureOr<RegisterSegment>
RegisterSegment::get(Value origin, int64_t start, int64_t stop, int64_t stride)
{
    auto size = progressionSize(start, stop, stride);
    if (!origin || llvm::failed(size)) return llvm::failure();
    int64_t last = indexAt(start, stride, *size - 1);
    return RegisterSegment(origin, start, last, *size == 1 ? 1 : stride);
}

uint64_t RegisterSegment::getSize() const
{ return *progressionSize(start, stop, stride); }

int64_t RegisterSegment::getIndex(uint64_t position) const
{
    assert(position < getSize());
    return indexAt(start, stride, position);
}

llvm::FailureOr<RegisterMapping>
RegisterMapping::get(llvm::ArrayRef<RegisterSegment> segments)
{
    RegisterMapping result;
    for (const auto &segment : segments) {
        auto combinedSize =
            llvm::checkedAddUnsigned(result.size, segment.getSize());
        if (!combinedSize) return llvm::failure();
        result.size = *combinedSize;
        result.segments.push_back(segment);
    }
    return result;
}

llvm::FailureOr<RegisterMapping>
RegisterMapping::concat(const RegisterMapping &other) const
{
    auto combinedSize = llvm::checkedAddUnsigned(size, other.size);
    if (!combinedSize) return llvm::failure();
    RegisterMapping result = *this;
    result.segments.append(other.segments);
    result.size = *combinedSize;
    return result;
}

llvm::FailureOr<RegisterMapping>
RegisterMapping::slice(uint64_t offset, uint64_t count) const
{
    if (offset > size || count > size - offset) return llvm::failure();
    llvm::SmallVector<RegisterSegment> result;
    for (const auto &segment : segments) {
        if (count == 0) break;
        if (offset >= segment.getSize()) {
            offset -= segment.getSize();
            continue;
        }
        uint64_t length = std::min(count, segment.getSize() - offset);
        result.push_back(*RegisterSegment::get(
            segment.getOrigin(),
            segment.getIndex(offset),
            segment.getIndex(offset + length - 1),
            segment.getStride()));
        count -= length;
        offset = 0;
    }
    return get(result);
}

llvm::FailureOr<RegisterMapping>
RegisterMapping::select(int64_t start, int64_t stop, int64_t stride) const
{
    auto length = progressionSize(start, stop, stride);
    if (llvm::failed(length) || uint64_t(start) >= size
        || uint64_t(stop) >= size)
        return llvm::failure();
    uint64_t last = indexAt(start, stride, *length - 1);
    uint64_t lower = std::min(uint64_t(start), last);
    uint64_t upper = std::max(uint64_t(start), last);
    uint64_t step = magnitude(stride);
    llvm::SmallVector<RegisterSegment> result;
    uint64_t base = 0;
    for (const auto &segment : segments) {
        uint64_t low = std::max(base, lower);
        uint64_t high = std::min(base + segment.getSize() - 1, upper);
        if (low <= high) {
            uint64_t firstLane = stride > 0
                                     ? llvm::divideCeil(low - start, step)
                                     : llvm::divideCeil(start - high, step);
            uint64_t lastLane =
                stride > 0 ? (high - start) / step : (start - low) / step;
            if (firstLane <= lastLane) {
                auto first =
                    segment.getIndex(indexAt(start, stride, firstLane) - base);
                auto end =
                    segment.getIndex(indexAt(start, stride, lastLane) - base);
                // Derive the composed stride from valid endpoints so a
                // singleton never requires an overflowing stride product.
                int64_t composedStride =
                    firstLane == lastLane
                        ? 1
                        : (end - first) / int64_t(lastLane - firstLane);
                result.push_back(*RegisterSegment::get(
                    segment.getOrigin(),
                    first,
                    end,
                    composedStride));
            }
        }
        base += segment.getSize();
    }
    if (stride < 0) std::reverse(result.begin(), result.end());
    return get(result);
}

bool RegisterMapping::operator==(const RegisterMapping &other) const
{
    if (size != other.size) return false;
    size_t left = 0, right = 0;
    uint64_t leftOffset = 0, rightOffset = 0;
    while (left < segments.size()) {
        const auto &a = segments[left];
        const auto &b = other.segments[right];
        uint64_t length =
            std::min(a.getSize() - leftOffset, b.getSize() - rightOffset);
        if (a.getOrigin() != b.getOrigin()
            || a.getIndex(leftOffset) != b.getIndex(rightOffset)
            || (length > 1 && a.getStride() != b.getStride()))
            return false;
        leftOffset += length;
        rightOffset += length;
        if (leftOffset == a.getSize()) {
            ++left;
            leftOffset = 0;
        }
        if (rightOffset == b.getSize()) {
            ++right;
            rightOffset = 0;
        }
    }
    return true;
}

void RegisterMapping::print(llvm::raw_ostream &os) const
{
    os << '[';
    llvm::interleaveComma(segments, os, [&](const RegisterSegment &segment) {
        segment.getOrigin().printAsOperand(os, OpPrintingFlags());
        os << '[' << segment.getStart() << ':' << segment.getStride() << ':'
           << segment.getStop() << ']';
    });
    os << ']';
}

RegisterMappingValue RegisterMappingValue::known(RegisterMapping mapping)
{
    RegisterMappingValue result;
    result.state = State::Known;
    result.mapping = std::move(mapping);
    return result;
}

RegisterMappingValue RegisterMappingValue::unknown()
{
    RegisterMappingValue result;
    result.state = State::Unknown;
    return result;
}

RegisterMappingValue RegisterMappingValue::join(
    const RegisterMappingValue &lhs,
    const RegisterMappingValue &rhs)
{
    if (lhs.isUninitialized()) return rhs;
    if (rhs.isUninitialized()) return lhs;
    if (lhs.isUnknown() || rhs.isUnknown()) return unknown();
    return lhs.mapping == rhs.mapping ? lhs : unknown();
}

const RegisterMapping &RegisterMappingValue::getMapping() const
{
    assert(isKnown());
    return mapping;
}

bool RegisterMappingValue::operator==(const RegisterMappingValue &other) const
{ return state == other.state && (!isKnown() || mapping == other.mapping); }

void RegisterMappingValue::print(llvm::raw_ostream &os) const
{
    if (isUninitialized())
        os << "uninitialized";
    else if (isUnknown())
        os << "unknown";
    else
        mapping.print(os);
}

} // namespace mlir::quantum
