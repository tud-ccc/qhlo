//===- RegisterMapping.h - Register mapping values ---------------*- C++
//-*-===//

#ifndef QUANTUM_MLIR_DIALECT_QUANTUM_ANALYSIS_REGISTERMAPPING_H
#define QUANTUM_MLIR_DIALECT_QUANTUM_ANALYSIS_REGISTERMAPPING_H

#include <cstdint>
#include <llvm/ADT/ArrayRef.h>
#include <llvm/ADT/SmallVector.h>
#include <llvm/Support/LogicalResult.h>
#include <mlir/IR/Value.h>

namespace llvm {
class raw_ostream;
} // namespace llvm

namespace mlir::quantum {

/// A nonempty ordered selection from one backing register or formal argument.
/// Bounds are inclusive. The stored stop is the last selected index, and a
/// singleton has stride one. The caller verifies the origin's register extent.
class RegisterSegment {
public:
    /// Reject null origins, negative bounds, zero strides, and bounds that
    /// disagree with the stride direction.
    static llvm::FailureOr<RegisterSegment>
    get(Value origin, int64_t start, int64_t stop, int64_t stride = 1);

    Value getOrigin() const { return origin; }
    int64_t getStart() const { return start; }
    int64_t getStop() const { return stop; }
    int64_t getStride() const { return stride; }
    uint64_t getSize() const;
    int64_t getIndex(uint64_t position) const;

private:
    RegisterSegment(Value origin, int64_t start, int64_t stop, int64_t stride)
            : origin(origin),
              start(start),
              stop(stop),
              stride(stride)
    {}

    Value origin;
    int64_t start;
    int64_t stop;
    int64_t stride;
};

/// Exact logical element order, independent of quantum state or ownership.
/// Repeated elements are preserved; alias legality is checked separately.
/// Operations run on segments without enumerating register elements.
class RegisterMapping {
public:
    /// An empty mapping is a known empty sequence, not an unknown value.
    RegisterMapping() = default;
    static llvm::FailureOr<RegisterMapping>
    get(llvm::ArrayRef<RegisterSegment> segments);

    llvm::ArrayRef<RegisterSegment> getSegments() const { return segments; }
    uint64_t getSize() const { return size; }

    /// Preserve all elements and fail if the combined length exceeds
    /// UINT64_MAX.
    llvm::FailureOr<RegisterMapping> concat(const RegisterMapping &other) const;

    /// Slice logical positions using an offset and element count. A zero count
    /// permits offset == getSize(); all other positions must be in range.
    llvm::FailureOr<RegisterMapping>
    slice(uint64_t offset, uint64_t count) const;

    /// Select logical positions using inclusive bounds and a nonzero stride.
    /// Both bounds must be in range and consistent with the stride direction.
    llvm::FailureOr<RegisterMapping>
    select(int64_t start, int64_t stop, int64_t stride = 1) const;

    /// Compare origin/index sequences, independently of segment partitioning.
    bool operator==(const RegisterMapping &other) const;
    void print(llvm::raw_ostream &os) const;

private:
    llvm::SmallVector<RegisterSegment> segments;
    uint64_t size = 0;
};

/// Flat lattice: uninitialized < known mapping < unknown.
/// Different exact mappings join to unknown, never to concatenation.
class RegisterMappingValue {
public:
    RegisterMappingValue() = default;
    static RegisterMappingValue known(RegisterMapping mapping);
    static RegisterMappingValue unknown();
    static RegisterMappingValue
    join(const RegisterMappingValue &lhs, const RegisterMappingValue &rhs);

    bool isUninitialized() const { return state == State::Uninitialized; }
    bool isKnown() const { return state == State::Known; }
    bool isUnknown() const { return state == State::Unknown; }
    const RegisterMapping &getMapping() const;
    bool operator==(const RegisterMappingValue &other) const;
    void print(llvm::raw_ostream &os) const;

private:
    enum class State { Uninitialized, Known, Unknown };
    State state = State::Uninitialized;
    RegisterMapping mapping;
};

} // namespace mlir::quantum

#endif // QUANTUM_MLIR_DIALECT_QUANTUM_ANALYSIS_REGISTERMAPPING_H
