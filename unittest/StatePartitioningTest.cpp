#include "quantum-mlir/Transforms/StatePartitioning.h"

#include "mlir/IR/Block.h"
#include "mlir/IR/Builders.h"
#include "mlir/IR/BuiltinTypes.h"

#include <doctest/doctest.h>
#include <limits>

namespace {
struct PartitionFixture {
    mlir::MLIRContext context;
    mlir::OpBuilder builder{&context};
    mlir::Block identities;
    std::string reason;

    mlir::Value root()
    {
        return identities.addArgument(
            builder.getIndexType(),
            builder.getUnknownLoc());
    }

    mlir::state_promotion::StateReference reference(
        std::initializer_list<mlir::state_promotion::StateSegment> segments)
    {
        mlir::state_promotion::StateReference result;
        result.segments.append(segments.begin(), segments.end());
        for (auto segment : segments) result.count += segment.count;
        result.hasDistinctLocations = true;
        return result;
    }
};
} // namespace

TEST_CASE(
    "State partitioning preserves contiguous operands and untouched pieces")
{
    PartitionFixture fixture;
    auto root = fixture.root();
    auto first = fixture.reference({
        {root, 1, 1, 2}
    });
    auto second = fixture.reference({
        {root, 3, 1, 2}
    });
    auto partitioning = mlir::state_promotion::computeStatePartitioning(
        {
            {root, 6}
    },
        {first, second},
        mlir::state_promotion::StateOverlapPolicy::Disjoint,
        fixture.reason);
    REQUIRE(mlir::succeeded(partitioning));
    CHECK(fixture.reason.empty());
    REQUIRE(partitioning->roots.size() == 1);
    CHECK(partitioning->roots[0].root == root);
    CHECK(
        partitioning->roots[0].boundaries
        == llvm::SmallVector<int64_t>{0, 1, 3, 5, 6});
    CHECK(
        partitioning->getRootPieceExtents(0)
        == llvm::SmallVector<int64_t>{1, 2, 2, 1});
    REQUIRE(partitioning->arguments.size() == 2);
    for (unsigned i = 0; i < 2; ++i) {
        const auto &argument = partitioning->arguments[i];
        CHECK(argument.reference == i);
        CHECK(argument.extent == 2);
        REQUIRE(argument.pieces.size() == 1);
        CHECK(argument.pieces[0].root == 0);
        CHECK(argument.pieces[0].piece == i + 1);
        CHECK(
            partitioning->getArgumentPieceExtents(i)
            == llvm::SmallVector<int64_t>{2});
    }
    CHECK(fixture.identities.empty());
}

TEST_CASE("State partitioning preserves reversed multi-root argument order")
{
    PartitionFixture fixture;
    auto a = fixture.root(), b = fixture.root();
    auto first = fixture.reference({
        {b, 1,  1, 1},
        {a, 4, -2, 3}
    });
    auto second = fixture.reference({
        {a, 1, 1, 1},
        {b, 0, 1, 1}
    });
    auto partitioning = mlir::state_promotion::computeStatePartitioning(
        {
            {a, 6},
            {b, 2}
    },
        {first, second},
        mlir::state_promotion::StateOverlapPolicy::Disjoint,
        fixture.reason);
    REQUIRE(mlir::succeeded(partitioning));
    REQUIRE(partitioning->roots.size() == 2);
    CHECK(partitioning->roots[0].root == b);
    CHECK(partitioning->roots[1].root == a);
    CHECK(
        partitioning->roots[1].boundaries
        == llvm::SmallVector<int64_t>{0, 1, 2, 3, 4, 5, 6});
    REQUIRE(partitioning->arguments.size() == 2);
    auto &argument = partitioning->arguments[0];
    CHECK(argument.extent == 4);
    REQUIRE(argument.pieces.size() == 4);
    const unsigned expectedRoots[] = {0, 1, 1, 1};
    const unsigned expectedPieces[] = {1, 4, 2, 0};
    for (unsigned i = 0; i < 4; ++i) {
        CHECK(argument.pieces[i].root == expectedRoots[i]);
        CHECK(argument.pieces[i].piece == expectedPieces[i]);
    }
    auto &other = partitioning->arguments[1];
    REQUIRE(other.pieces.size() == 2);
    CHECK(other.pieces[0].root == 1);
    CHECK(other.pieces[0].piece == 1);
    CHECK(other.pieces[1].root == 0);
    CHECK(other.pieces[1].piece == 0);
}

TEST_CASE(
    "State partitioning distinguishes disjoint operands from barrier unions")
{
    PartitionFixture fixture;
    auto root = fixture.root();
    auto first = fixture.reference({
        {root, 1, 1, 3}
    });
    auto second = fixture.reference({
        {root, 2, 1, 3}
    });
    auto disjoint = mlir::state_promotion::computeStatePartitioning(
        {
            {root, 6}
    },
        {first, second},
        mlir::state_promotion::StateOverlapPolicy::Disjoint,
        fixture.reason);
    CHECK(mlir::failed(disjoint));
    CHECK(fixture.reason == "requires disjoint simultaneous state operands");
    auto united = mlir::state_promotion::computeStatePartitioning(
        {
            {root, 6}
    },
        {first, second, first},
        mlir::state_promotion::StateOverlapPolicy::Union,
        fixture.reason);
    REQUIRE(mlir::succeeded(united));
    CHECK(fixture.reason.empty());
    REQUIRE(united->roots.size() == 1);
    CHECK(
        united->roots[0].boundaries
        == llvm::SmallVector<int64_t>{0, 1, 2, 4, 5, 6});
    REQUIRE(united->arguments.size() == 3);
    const unsigned references[] = {0, 0, 1};
    const int64_t extents[] = {1, 2, 1};
    for (unsigned i = 0; i < 3; ++i) {
        CHECK(united->arguments[i].reference == references[i]);
        CHECK(united->arguments[i].extent == extents[i]);
        REQUIRE(united->arguments[i].pieces.size() == 1);
        CHECK(united->arguments[i].pieces[0].piece == i + 1);
    }
}

TEST_CASE("State partitioning validates geometry without target IR")
{
    PartitionFixture fixture;
    auto root = fixture.root();
    const int64_t maximum = std::numeric_limits<int64_t>::max();
    auto whole = fixture.reference({
        {root, 0, 1, uint64_t(maximum)}
    });
    auto partitioning = mlir::state_promotion::computeStatePartitioning(
        {
            {root, maximum}
    },
        {whole},
        mlir::state_promotion::StateOverlapPolicy::Disjoint,
        fixture.reason);
    REQUIRE(mlir::succeeded(partitioning));
    CHECK(
        partitioning->getRootPieceExtents(0)
        == llvm::SmallVector<int64_t>{maximum});
    CHECK(partitioning->arguments[0].extent == maximum);

    auto invalid = fixture.reference({
        {root, maximum - 1, 2, 2}
    });
    CHECK(
        mlir::failed(
            mlir::state_promotion::computeStatePartitioning(
                {
                    {root, maximum}
    },
                {invalid},
                mlir::state_promotion::StateOverlapPolicy::Disjoint,
                fixture.reason)));
    CHECK(fixture.reason == "selection is out of bounds or overflows");
    invalid = fixture.reference({
        {root, 0, 1, 2}
    });
    invalid.count = 1;
    CHECK(
        mlir::failed(
            mlir::state_promotion::computeStatePartitioning(
                {
                    {root, 3}
    },
                {invalid},
                mlir::state_promotion::StateOverlapPolicy::Disjoint,
                fixture.reason)));
    CHECK(fixture.reason == "reference extent does not match its segments");
    CHECK(
        mlir::failed(
            mlir::state_promotion::computeStatePartitioning(
                {},
                {whole},
                mlir::state_promotion::StateOverlapPolicy::Disjoint,
                fixture.reason)));
    CHECK(fixture.reason == "requires a known root extent");
    CHECK(fixture.identities.empty());
    CHECK(fixture.identities.getNumArguments() == 1);
}
