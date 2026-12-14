#include "mlir/IR/AffineMap.h"
#include "mlir/IR/BuiltinOps.h"
#include "mlir/IR/Verifier.h"
#include "mlir/Interfaces/SideEffectInterfaces.h"
#include "quantum-mlir/Dialect/QILLR/IR/QILLROps.h"

#include <doctest/doctest.h>

TEST_CASE("QILLR broadcast builds borrowed singleton lane references")
{
    mlir::MLIRContext context;
    context.loadDialect<mlir::qillr::QILLRDialect>();
    mlir::OpBuilder builder(&context);
    auto loc = builder.getUnknownLoc();
    mlir::OwningOpRef<mlir::ModuleOp> module(mlir::ModuleOp::create(loc));
    builder.setInsertionPointToEnd(module->getBody());
    auto control = mlir::qillr::AllocOp::create(
        builder,
        loc,
        mlir::qillr::QRegType::get(&context, 1));
    auto targets = mlir::qillr::AllocOp::create(
        builder,
        loc,
        mlir::qillr::QRegType::get(&context, 4));
    auto map = mlir::AffineMap::get(
        1,
        0,
        {builder.getAffineConstantExpr(0), builder.getAffineDimExpr(0)},
        &context);
    auto broadcast = mlir::qillr::BroadcastOp::create(
        builder,
        loc,
        mlir::ValueRange{control, targets},
        map);
    auto &body = broadcast.getBodyBlock();
    REQUIRE(body.getNumArguments() == 2);
    auto singleton = mlir::qillr::QRegType::get(&context, 1);
    CHECK(body.getArgument(0).getType() == singleton);
    CHECK(body.getArgument(1).getType() == singleton);
    CHECK(broadcast.getNumLanes() == 4);
    CHECK(broadcast.getAccessMap() == map);
    CHECK(broadcast->getNumResults() == 0);
    REQUIRE(body.getOperations().size() == 1);
    CHECK(mlir::isa<mlir::qillr::YieldOp>(body.getTerminator()));

    {
        mlir::OpBuilder::InsertionGuard guard(builder);
        builder.setInsertionPoint(body.getTerminator());
        mlir::qillr::CNOTOp::create(
            builder,
            loc,
            body.getArgument(0),
            body.getArgument(1));
    }
    REQUIRE(mlir::succeeded(mlir::verify(*module)));

    // Building the region never allocates lane storage or unrolls the lanes.
    unsigned allocations = 0;
    module->walk([&](mlir::qillr::AllocOp) { ++allocations; });
    CHECK(allocations == 2);
    CHECK(body.getOperations().size() == 2);

    // The enclosing operation is effectful even though it produces no SSA
    // results. Dead-code elimination must retain applications through aliases.
    CHECK_FALSE(mlir::isMemoryEffectFree(broadcast));
    auto interface =
        mlir::cast<mlir::MemoryEffectOpInterface>(broadcast.getOperation());
    llvm::SmallVector<mlir::MemoryEffects::EffectInstance> effects;
    interface.getEffects(effects);
    CHECK(llvm::any_of(effects, [](const auto &effect) {
        return mlir::isa<mlir::MemoryEffects::Read>(effect.getEffect());
    }));
    CHECK(llvm::any_of(effects, [](const auto &effect) {
        return mlir::isa<mlir::MemoryEffects::Write>(effect.getEffect());
    }));

    // Constant selections denote scalar arguments even when their backing
    // references hold several qubits. With no lane-selected input, apply once.
    auto constants = mlir::AffineMap::get(
        1,
        0,
        {builder.getAffineConstantExpr(0), builder.getAffineConstantExpr(2)},
        &context);
    auto once = mlir::qillr::BroadcastOp::create(
        builder,
        loc,
        mlir::ValueRange{control, targets},
        constants);
    CHECK(once.getNumLanes() == 1);
    CHECK(mlir::succeeded(mlir::verify(*module)));
}

TEST_CASE("QILLR controlled region builder inserts an implicit yield")
{
    mlir::MLIRContext context;
    context.loadDialect<mlir::qillr::QILLRDialect>();
    mlir::OpBuilder builder(&context);
    auto loc = builder.getUnknownLoc();
    mlir::OwningOpRef<mlir::ModuleOp> module(mlir::ModuleOp::create(loc));
    builder.setInsertionPointToEnd(module->getBody());
    auto control = mlir::qillr::AllocOp::create(
        builder,
        loc,
        mlir::qillr::QRegType::get(&context, 1));
    auto target = mlir::qillr::AllocOp::create(
        builder,
        loc,
        mlir::qillr::QRegType::get(&context, 3));
    auto ctrl = mlir::qillr::CtrlOp::create(
        builder,
        loc,
        mlir::ValueRange{control},
        mlir::ValueRange{target});
    REQUIRE(ctrl.getBody().hasOneBlock());
    auto &body = ctrl.getBody().front();
    REQUIRE(body.getNumArguments() == 1);
    CHECK(body.getArgument(0).getType() == target.getResult().getType());
    REQUIRE(body.getOperations().size() == 1);
    CHECK(mlir::isa<mlir::qillr::YieldOp>(body.getTerminator()));
    mlir::qillr::CtrlOp::ensureTerminator(ctrl.getBody(), builder, loc);
    CHECK(body.getOperations().size() == 1);
    builder.setInsertionPoint(body.getTerminator());
    mlir::qillr::HOp::create(builder, loc, body.getArgument(0));
    CHECK(mlir::succeeded(mlir::verify(*module)));
}
