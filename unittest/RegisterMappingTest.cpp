//===- RegisterMappingTest.cpp - Register mapping tests
//--------------------===//

#include "quantum-mlir/Dialect/Quantum/Analysis/RegisterMapping.h"

#include "quantum-mlir/Dialect/Quantum/IR/QuantumOps.h"

#include <doctest/doctest.h>
#include <limits>
#include <mlir/IR/Block.h>
#include <mlir/IR/Builders.h>
#include <utility>
#include <vector>

namespace {

using mlir::quantum::RegisterMapping;
using mlir::quantum::RegisterMappingValue;
using mlir::quantum::RegisterSegment;
using Lane = std::pair<mlir::Value, int64_t>;

template<typename T>
T checked(llvm::FailureOr<T> result)
{
    REQUIRE(llvm::succeeded(result));
    return std::move(*result);
}

struct MappingFixture {
    mlir::MLIRContext context;
    mlir::Block block;
    mlir::Value a;
    mlir::Value b;

    MappingFixture()
    {
        context.loadDialect<mlir::quantum::QuantumDialect>();
        mlir::OpBuilder builder(&context);
        auto type = mlir::quantum::QubitType::get(&context, 1000);
        a = block.addArgument(type, builder.getUnknownLoc());
        b = block.addArgument(type, builder.getUnknownLoc());
    }

    RegisterSegment
    segment(mlir::Value origin, int64_t start, int64_t stop, int64_t stride = 1)
    { return checked(RegisterSegment::get(origin, start, stop, stride)); }

    RegisterMapping mixed()
    {
        return checked(
            RegisterMapping::get(
                {segment(a, 1, 5, 2),
                 segment(b, 7, 3, -2),
                 segment(a, 10, 10)}));
    }
};

std::vector<Lane> expand(const RegisterMapping &mapping)
{
    std::vector<Lane> result;
    for (const auto &segment : mapping.getSegments())
        for (uint64_t i = 0; i < segment.getSize(); ++i)
            result.emplace_back(segment.getOrigin(), segment.getIndex(i));
    return result;
}

} // namespace

TEST_CASE("Register mapping segments validate and normalize inclusive bounds")
{
    MappingFixture fixture;
    auto segment = fixture.segment(fixture.a, 1, 8, 2);
    CHECK(segment.getOrigin() == fixture.a);
    CHECK(segment.getStart() == 1);
    CHECK(segment.getStop() == 7);
    CHECK(segment.getStride() == 2);
    CHECK(segment.getSize() == 4);
    CHECK(segment.getIndex(3) == 7);
    auto descending = fixture.segment(fixture.a, 8, 1, -3);
    CHECK(descending.getStop() == 2);
    CHECK(descending.getSize() == 3);
    CHECK(descending.getIndex(1) == 5);
    auto singleton =
        fixture.segment(fixture.a, 8, 0, std::numeric_limits<int64_t>::min());
    CHECK(singleton.getSize() == 1);
    CHECK(singleton.getStop() == 8);
    CHECK(singleton.getStride() == 1);

    CHECK(llvm::failed(RegisterSegment::get({}, 0, 1)));
    CHECK(llvm::failed(RegisterSegment::get(fixture.a, -1, 1)));
    CHECK(llvm::failed(RegisterSegment::get(fixture.a, 0, -1)));
    CHECK(llvm::failed(RegisterSegment::get(fixture.a, 0, 1, 0)));
    CHECK(llvm::failed(RegisterSegment::get(fixture.a, 3, 0, 1)));
    CHECK(llvm::failed(RegisterSegment::get(fixture.a, 0, 3, -1)));
}

TEST_CASE("Register mapping concatenation preserves order origins and repeats")
{
    MappingFixture fixture;
    auto left =
        checked(RegisterMapping::get({fixture.segment(fixture.a, 3, 1, -2)}));
    auto right =
        checked(RegisterMapping::get({fixture.segment(fixture.b, 0, 0)}));
    auto combined = checked(left.concat(right));
    std::vector<Lane> expected{
        {fixture.a, 3},
        {fixture.a, 1},
        {fixture.b, 0}
    };
    CHECK(expand(combined) == expected);
    CHECK(combined.getSize() == 3);
    CHECK(left.getSize() == 2);
    CHECK(right.getSize() == 1);
    CHECK(checked(left.concat({})) == left);
    CHECK(checked(RegisterMapping().concat(left)) == left);
    auto repeated = checked(left.concat(left));
    auto twice = expand(left);
    auto lanes = expand(left);
    twice.insert(twice.end(), lanes.begin(), lanes.end());
    CHECK(expand(repeated) == twice);
}

TEST_CASE("Register mapping slices match logical sequence partitions")
{
    MappingFixture fixture;
    auto mapping = fixture.mixed();
    auto lanes = expand(mapping);
    for (uint64_t offset = 0; offset <= lanes.size(); ++offset)
        for (uint64_t count = 0; count <= lanes.size() - offset; ++count) {
            CAPTURE(offset);
            CAPTURE(count);
            std::vector<Lane> expected(
                lanes.begin() + offset,
                lanes.begin() + offset + count);
            auto result = checked(mapping.slice(offset, count));
            CHECK(expand(result) == expected);
            CHECK(result.getSize() == count);
            auto head = checked(mapping.slice(0, offset));
            auto tail =
                checked(mapping.slice(offset, mapping.getSize() - offset));
            CHECK(checked(head.concat(tail)) == mapping);
        }
    CHECK(llvm::failed(mapping.slice(mapping.getSize() + 1, 0)));
    CHECK(llvm::failed(mapping.slice(mapping.getSize(), 1)));
    CHECK(llvm::failed(mapping.slice(1, std::numeric_limits<uint64_t>::max())));
    CHECK(checked(RegisterMapping().slice(0, 0)).getSize() == 0);
}

TEST_CASE("Register mapping strided selections compose across origins")
{
    MappingFixture fixture;
    auto mapping = fixture.mixed();
    auto lanes = expand(mapping);
    for (int64_t start = 0; start < int64_t(lanes.size()); ++start)
        for (int64_t stop = 0; stop < int64_t(lanes.size()); ++stop)
            for (int64_t stride = -9; stride <= 9; ++stride) {
                CAPTURE(start);
                CAPTURE(stop);
                CAPTURE(stride);
                auto result = mapping.select(start, stop, stride);
                if (stride == 0 || (stride > 0 && start > stop)
                    || (stride < 0 && start < stop)) {
                    CHECK(llvm::failed(result));
                    continue;
                }
                REQUIRE(llvm::succeeded(result));
                std::vector<Lane> expected;
                for (int64_t i = start; stride > 0 ? i <= stop : i >= stop;
                     i += stride)
                    expected.push_back(lanes[i]);
                CHECK(expand(*result) == expected);
            }
    CHECK(llvm::failed(mapping.select(-1, 1)));
    CHECK(llvm::failed(mapping.select(0, mapping.getSize())));
    CHECK(llvm::failed(RegisterMapping().select(0, 0)));
}

TEST_CASE("Register mapping equality ignores partitions but preserves identity")
{
    MappingFixture fixture;
    auto whole =
        checked(RegisterMapping::get({fixture.segment(fixture.a, 1, 7, 2)}));
    auto partitioned = checked(
        RegisterMapping::get(
            {fixture.segment(fixture.a, 1, 1),
             fixture.segment(fixture.a, 3, 7, 2)}));
    auto singletons = checked(
        RegisterMapping::get(
            {fixture.segment(fixture.a, 1, 1),
             fixture.segment(fixture.a, 3, 3),
             fixture.segment(fixture.a, 5, 5),
             fixture.segment(fixture.a, 7, 7)}));
    CHECK(whole == partitioned);
    CHECK(partitioned == whole);
    CHECK(singletons == whole);
    CHECK(
        checked(whole.select(3, 0, -1))
        == checked(
            RegisterMapping::get({fixture.segment(fixture.a, 7, 1, -2)})));
    CHECK_FALSE(whole == checked(whole.select(3, 0, -1)));
    CHECK_FALSE(
        whole
        == checked(
            RegisterMapping::get({fixture.segment(fixture.b, 1, 7, 2)})));
    CHECK_FALSE(whole == checked(whole.slice(0, 3)));
    CHECK_FALSE(
        whole
        == checked(RegisterMapping::get({fixture.segment(fixture.a, 1, 4)})));
    CHECK(RegisterMapping() == RegisterMapping());
}

TEST_CASE("Register mapping arithmetic stays compact at integer limits")
{
    MappingFixture fixture;
    auto large =
        checked(RegisterMapping::get({fixture.segment(fixture.a, 0, 999)}));
    auto odd = checked(large.select(1, 999, 2));
    REQUIRE(odd.getSegments().size() == 1);
    CHECK(odd.getSize() == 500);
    CHECK(odd.getSegments().front().getStride() == 2);
    auto composed = checked(odd.select(499, 0, -3));
    REQUIRE(composed.getSegments().size() == 1);
    CHECK(composed.getSegments().front().getStart() == 999);
    CHECK(composed.getSegments().front().getStop() == 3);
    CHECK(composed.getSegments().front().getStride() == -6);

    // These synthetic origins exercise arithmetic independently of extent
    // verification, without allocating or expanding an enormous register.
    constexpr int64_t max = std::numeric_limits<int64_t>::max();
    auto huge =
        checked(RegisterMapping::get({fixture.segment(fixture.a, 0, max)}));
    CHECK(huge.getSize() == uint64_t(max) + 1);
    CHECK(checked(huge.slice(max, 1)).getSegments().front().getStart() == max);
    CHECK(
        checked(huge.select(max, 0, -max)).getSegments().front().getStride()
        == -max);
    CHECK(
        checked(huge.select(max, 0, std::numeric_limits<int64_t>::min()))
            .getSize()
        == 1);
    auto sparse = checked(
        RegisterMapping::get({fixture.segment(fixture.a, 0, max, max)}));
    CHECK(
        checked(sparse.select(1, 0, std::numeric_limits<int64_t>::min()))
            .getSize()
        == 1);
    CHECK(llvm::failed(huge.concat(huge)));
    CHECK(
        llvm::failed(
            RegisterMapping::get(
                {fixture.segment(fixture.a, 0, max),
                 fixture.segment(fixture.b, 0, max)})));
    auto almostHuge = checked(huge.slice(0, max));
    auto largest = checked(huge.concat(almostHuge));
    CHECK(largest.getSize() == std::numeric_limits<uint64_t>::max());
    CHECK(
        checked(largest.slice(largest.getSize() - 1, 1))
            .getSegments()
            .front()
            .getStart()
        == max - 1);
    CHECK(llvm::failed(largest.concat(checked(huge.slice(0, 1)))));
}

TEST_CASE(
    "Register mapping lattice distinguishes empty uninitialized and unknown")
{
    MappingFixture fixture;
    auto a = checked(RegisterMapping::get({fixture.segment(fixture.a, 0, 3)}));
    auto b = checked(RegisterMapping::get({fixture.segment(fixture.b, 0, 3)}));
    auto partitioned = checked(
        RegisterMapping::get(
            {fixture.segment(fixture.a, 0, 1),
             fixture.segment(fixture.a, 2, 3)}));
    RegisterMappingValue bottom;
    auto empty = RegisterMappingValue::known({});
    auto known = RegisterMappingValue::known(a);
    auto top = RegisterMappingValue::unknown();
    CHECK(bottom.isUninitialized());
    CHECK(empty.isKnown());
    CHECK(empty.getMapping().getSize() == 0);
    CHECK(top.isUnknown());
    CHECK_FALSE(bottom == empty);
    CHECK_FALSE(top == empty);
    CHECK_FALSE(top == bottom);
    CHECK(
        RegisterMappingValue::join(
            known,
            RegisterMappingValue::known(partitioned))
        == known);
    CHECK(
        RegisterMappingValue::join(known, RegisterMappingValue::known(b))
            .isUnknown());
    CHECK(RegisterMappingValue::join(known, empty).isUnknown());
    CHECK(
        RegisterMappingValue::join(
            known,
            RegisterMappingValue::known(checked(a.select(3, 0, -1))))
            .isUnknown());

    std::vector<RegisterMappingValue> states{
        bottom,
        empty,
        known,
        RegisterMappingValue::known(b),
        top};
    for (const auto &x : states) {
        CHECK(RegisterMappingValue::join(x, x) == x);
        CHECK(RegisterMappingValue::join(bottom, x) == x);
        CHECK(RegisterMappingValue::join(top, x) == top);
        for (const auto &y : states) {
            CHECK(
                RegisterMappingValue::join(x, y)
                == RegisterMappingValue::join(y, x));
            for (const auto &z : states)
                CHECK(
                    RegisterMappingValue::join(
                        RegisterMappingValue::join(x, y),
                        z)
                    == RegisterMappingValue::join(
                        x,
                        RegisterMappingValue::join(y, z)));
        }
    }
}
