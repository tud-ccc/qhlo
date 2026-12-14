#include "mlir/IR/BuiltinOps.h"
#include "quantum-mlir/Conversion/QILLRToQuantum/QILLRToQuantum.h"
#include "quantum-mlir/Conversion/QILLRToQuantum/StatePromotionModels.h"
#include "quantum-mlir/Dialect/QILLR/IR/QILLROps.h"
#include "quantum-mlir/Transforms/StatePromotionInterfaces.h"

#include <doctest/doctest.h>

TEST_CASE("QILLR promotion models can be attached after loading core QILLR")
{
    mlir::MLIRContext context;
    context.loadDialect<mlir::qillr::QILLRDialect>();
    mlir::OpBuilder builder(&context);
    auto module = mlir::ModuleOp::create(builder.getUnknownLoc());
    mlir::OwningOpRef<mlir::ModuleOp> owner(module);
    builder.setInsertionPointToEnd(module.getBody());
    auto root = mlir::qillr::AllocOp::create(
        builder,
        builder.getUnknownLoc(),
        mlir::qillr::QRegType::get(&context, 3));
    auto gate = mlir::qillr::HOp::create(
        builder,
        builder.getUnknownLoc(),
        root.getResult());
    auto reverse = mlir::qillr::SubviewOp::create(
        builder,
        builder.getUnknownLoc(),
        mlir::qillr::QRegType::get(&context, 3),
        root.getResult(),
        builder.getI64IntegerAttr(2),
        builder.getI64IntegerAttr(0),
        builder.getI64IntegerAttr(-1));
    auto other = mlir::qillr::AllocOp::create(
        builder,
        builder.getUnknownLoc(),
        mlir::qillr::QRegType::get(&context, 1));
    auto combined = mlir::qillr::ConcatOp::create(
        builder,
        builder.getUnknownLoc(),
        mlir::qillr::QRegType::get(&context, 4),
        mlir::ValueRange{other.getResult(), reverse.getResult()});
    CHECK_FALSE(
        mlir::isa<mlir::state_promotion::StateRootOpInterface>(
            root.getOperation()));
    CHECK_FALSE(
        mlir::isa<mlir::state_promotion::StateReferenceOpInterface>(
            reverse.getOperation()));
    CHECK_FALSE(
        mlir::isa<mlir::state_promotion::StateReferenceOpInterface>(
            combined.getOperation()));
    CHECK_FALSE(
        mlir::isa<mlir::state_promotion::StateAccessOpInterface>(
            gate.getOperation()));

    mlir::DialectRegistry registry;
    mlir::qillr::registerStatePromotionModels(registry);
    context.appendDialectRegistry(registry);
    auto model = mlir::dyn_cast<mlir::state_promotion::StateRootOpInterface>(
        root.getOperation());
    REQUIRE(model);
    CHECK(model.getStateRoot().reference == root.getResult());
    CHECK(model.getStateRoot().extent == 3);
    CHECK(
        mlir::isa<mlir::state_promotion::StateAccessOpInterface>(
            gate.getOperation()));
    auto referenceModel =
        mlir::dyn_cast<mlir::state_promotion::StateReferenceOpInterface>(
            combined.getOperation());
    REQUIRE(referenceModel);
    auto reference = referenceModel.resolveStateReference(combined.getResult());
    REQUIRE(mlir::succeeded(reference));
    CHECK(reference->count == 4);
    CHECK_FALSE(reference->hasUnknownProvenance);
    CHECK(reference->hasDistinctLocations);
    REQUIRE(reference->segments.size() == 2);
    CHECK(reference->segments[0].root == other.getResult());
    CHECK(reference->segments[0].start == 0);
    CHECK(reference->segments[0].stride == 1);
    CHECK(reference->segments[0].count == 1);
    CHECK(reference->segments[1].root == root.getResult());
    CHECK(reference->segments[1].start == 2);
    CHECK(reference->segments[1].stride == -1);
    CHECK(reference->segments[1].count == 3);
    // Conversion support is still checked separately from model registration.
    CHECK(
        model.getPromotionUnsupportedReason()
        == "requires a straight-line function or circuit body");
}
