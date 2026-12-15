#include "mlir/IR/BuiltinOps.h"
#include "mlir/IR/Diagnostics.h"
#include "quantum-mlir/Dialect/QILLR/IR/QILLRAccess.h"
#include "quantum-mlir/Dialect/QILLR/IR/QILLROps.h"
#include "quantum-mlir/Dialect/QPU/IR/QPUOps.h"

#include <array>
#include <doctest/doctest.h>
#include <limits>

namespace {
struct ReferenceFixture {
    mlir::MLIRContext context;
    mlir::OpBuilder builder{&context};
    mlir::Location loc = builder.getUnknownLoc();
    // The module is destroyed before standalone formals used by its operations.
    mlir::Block formals;
    mlir::OwningOpRef<mlir::ModuleOp> module;

    ReferenceFixture()
    {
        context.loadDialect<mlir::qillr::QILLRDialect>();
        module = mlir::ModuleOp::create(loc);
        builder.setInsertionPointToEnd(module->getBody());
    }

    mlir::Type type(int64_t size)
    { return mlir::qillr::QRegType::get(&context, size); }

    mlir::Value allocate(int64_t size)
    {
        return mlir::qillr::AllocOp::create(
            builder,
            loc,
            mlir::qillr::QRegType::get(&context, size));
    }

    mlir::Value
    view(mlir::Value source, int64_t offset, int64_t size, int64_t stride = 1)
    {
        return mlir::qillr::SubviewOp::create(
            builder,
            loc,
            type(size),
            source,
            builder.getI64IntegerAttr(offset),
            builder.getI64IntegerAttr(offset + (size - 1) * stride),
            builder.getI64IntegerAttr(stride));
    }
};
} // namespace

TEST_CASE(
    "QILLR references compose reverse selections across concat boundaries")
{
    {
        ReferenceFixture fixture;
        auto root = fixture.allocate(6);
        auto even = fixture.view(root, 0, 3, 2);
        auto odd = fixture.view(root, 5, 3, -2);
        auto concat = mlir::qillr::ConcatOp::create(
            fixture.builder,
            fixture.loc,
            fixture.type(6),
            mlir::ValueRange{even, odd});
        auto selected = fixture.view(concat, 5, 3, -2);
        auto resolved = mlir::qillr::resolveRegisterReference(selected);
        REQUIRE(mlir::succeeded(resolved));
        CHECK(resolved->count == 3);
        CHECK_FALSE(resolved->hasUnknownProvenance);
        for (auto [i, expected] : llvm::enumerate(std::array{1, 5, 2})) {
            auto [actualRoot, index] = resolved->getElement(i);
            CHECK(actualRoot == root);
            CHECK(index == expected);
        }
        auto overlap =
            mlir::qillr::resolveRegisterReference(fixture.view(root, 5, 1));
        REQUIRE(mlir::succeeded(overlap));
        CHECK(
            mlir::qillr::getRegisterOverlap(*resolved, *overlap)
            == mlir::qillr::ReferenceOverlap::Overlapping);
        auto disjoint =
            mlir::qillr::resolveRegisterReference(fixture.view(root, 3, 1));
        REQUIRE(mlir::succeeded(disjoint));
        CHECK(
            mlir::qillr::getRegisterOverlap(*resolved, *disjoint)
            == mlir::qillr::ReferenceOverlap::Disjoint);
    }
}

TEST_CASE(
    "QILLR references distinguish allocations from possibly aliased formals")
{
    ReferenceFixture fixture;
    auto &formals = fixture.formals;
    auto type = fixture.type(4);
    auto a = formals.addArgument(type, fixture.loc);
    auto b = formals.addArgument(type, fixture.loc);
    auto ra = mlir::qillr::resolveRegisterReference(a);
    auto rb = mlir::qillr::resolveRegisterReference(b);
    REQUIRE(mlir::succeeded(ra));
    REQUIRE(mlir::succeeded(rb));
    CHECK_FALSE(ra->hasUnknownProvenance);
    auto joined = mlir::qillr::ConcatOp::create(
        fixture.builder,
        fixture.loc,
        fixture.type(8),
        mlir::ValueRange{a, b});
    auto joinedReference = mlir::qillr::resolveRegisterReference(joined);
    REQUIRE(mlir::succeeded(joinedReference));
    CHECK(
        mlir::qillr::getRegisterSelfOverlap(*joinedReference)
        == mlir::qillr::ReferenceOverlap::Unknown);
    auto repeated = mlir::qillr::ConcatOp::create(
        fixture.builder,
        fixture.loc,
        fixture.type(12),
        mlir::ValueRange{a, b, a});
    auto repeatedReference = mlir::qillr::resolveRegisterReference(repeated);
    REQUIRE(mlir::succeeded(repeatedReference));
    CHECK(
        mlir::qillr::getRegisterSelfOverlap(*repeatedReference)
        == mlir::qillr::ReferenceOverlap::Overlapping);

    CHECK(
        mlir::qillr::getRegisterOverlap(*ra, *rb)
        == mlir::qillr::ReferenceOverlap::Unknown);
    auto first = mlir::qillr::selectRegisterReference(*ra, 0, 2, 2);
    auto second = mlir::qillr::selectRegisterReference(*ra, 1, 2, 2);
    REQUIRE(mlir::succeeded(first));
    REQUIRE(mlir::succeeded(second));
    CHECK(
        mlir::qillr::getRegisterOverlap(*first, *second)
        == mlir::qillr::ReferenceOverlap::Disjoint);
    auto x = mlir::qillr::resolveRegisterReference(fixture.allocate(4));
    auto y = mlir::qillr::resolveRegisterReference(fixture.allocate(4));
    REQUIRE(mlir::succeeded(x));
    REQUIRE(mlir::succeeded(y));
    CHECK(
        mlir::qillr::getRegisterOverlap(*x, *y)
        == mlir::qillr::ReferenceOverlap::Disjoint);
    CHECK(
        mlir::qillr::getRegisterOverlap(*x, *ra)
        == mlir::qillr::ReferenceOverlap::Unknown);
    auto opaque = mlir::UnrealizedConversionCastOp::create(
        fixture.builder,
        fixture.loc,
        mlir::TypeRange{type},
        mlir::ValueRange{a});
    auto unknown = mlir::qillr::resolveRegisterReference(opaque.getResult(0));
    REQUIRE(mlir::succeeded(unknown));
    CHECK(unknown->hasUnknownProvenance);
    CHECK(
        mlir::qillr::getRegisterOverlap(*unknown, *ra)
        == mlir::qillr::ReferenceOverlap::Unknown);
}

TEST_CASE(
    "QILLR reference failures are silent and large extents are not enumerated")
{
    ReferenceFixture fixture;
    unsigned diagnostics = 0;
    mlir::ScopedDiagnosticHandler handler(
        &fixture.context,
        [&](mlir::Diagnostic &) {
            ++diagnostics;
            return mlir::success();
        });
    CHECK(mlir::failed(mlir::qillr::resolveRegisterReference(mlir::Value())));
    int64_t maximum = std::numeric_limits<int64_t>::max();
    auto root = fixture.allocate(maximum);
    auto resolved = mlir::qillr::resolveRegisterReference(root);
    REQUIRE(mlir::succeeded(resolved));
    auto reversed = mlir::qillr::selectRegisterReference(
        *resolved,
        maximum - 1,
        maximum,
        -1);
    REQUIRE(mlir::succeeded(reversed));
    CHECK(reversed->segments.size() == 1);
    CHECK(reversed->getElement(maximum - 1).second == 0);
    CHECK(
        mlir::failed(
            mlir::qillr::selectRegisterReference(
                *resolved,
                maximum - 1,
                2,
                1)));
    CHECK(
        mlir::failed(mlir::qillr::selectRegisterReference(*resolved, 0, 0, 1)));
    CHECK(
        mlir::failed(
            mlir::qillr::selectRegisterReference(
                *resolved,
                0,
                2,
                std::numeric_limits<int64_t>::min())));
    auto singleton = mlir::qillr::selectRegisterReference(
        *resolved,
        0,
        1,
        std::numeric_limits<int64_t>::min());
    CHECK(mlir::succeeded(singleton));
    CHECK(
        mlir::failed(
            mlir::qillr::resolveRegisterReference(fixture.view(root, -1, 1))));
    auto extra = fixture.allocate(1);
    auto overflow = mlir::qillr::ConcatOp::create(
        fixture.builder,
        fixture.loc,
        fixture.type(1),
        mlir::ValueRange{root, extra});
    CHECK(mlir::failed(mlir::qillr::resolveRegisterReference(overflow)));
    CHECK(diagnostics == 0);
}

TEST_CASE("QPU immutable outcomes have no mutable-storage read effects")
{
    ReferenceFixture fixture;
    fixture.context.loadDialect<mlir::qpu::QPUDialect>();
    auto root = fixture.allocate(1);
    auto measure = mlir::qillr::MeasureOp::create(
        fixture.builder,
        fixture.loc,
        mlir::qpu::MeasurementType::get(&fixture.context, 1),
        root);
    auto read = mlir::qpu::ToBitsOp::create(
        fixture.builder,
        fixture.loc,
        mlir::RankedTensorType::get({1}, fixture.builder.getI1Type()),
        measure.getMeasurement());
    llvm::SmallVector<mlir::MemoryEffects::EffectInstance> effects;
    read.getEffects(effects);
    CHECK(effects.empty());
    auto buffer = mlir::qpu::ToBitsOp::create(
        fixture.builder,
        fixture.loc,
        mlir::MemRefType::get({1}, fixture.builder.getI1Type()),
        measure.getMeasurement());
    buffer.getEffects(effects);
    REQUIRE(effects.size() == 2);
    CHECK(mlir::isa<mlir::MemoryEffects::Allocate>(effects[0].getEffect()));
    CHECK(mlir::isa<mlir::MemoryEffects::Write>(effects[1].getEffect()));
}
