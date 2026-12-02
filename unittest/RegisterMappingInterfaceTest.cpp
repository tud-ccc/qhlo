/// Unit tests for individual register-mapping transfer interfaces.

#include "quantum-mlir/Dialect/Quantum/Analysis/RegisterMapping.h"
#include "quantum-mlir/Dialect/Quantum/IR/QuantumOps.h"
#include "quantum-mlir/Dialect/Quantum/Interfaces/InferRegisterMappingInterface.h"

#include <doctest/doctest.h>
#include <llvm/ADT/StringMap.h>
#include <mlir/IR/Builders.h>
#include <mlir/IR/BuiltinOps.h>

namespace {
struct TransferFixture {
    mlir::MLIRContext context;
    mlir::OpBuilder builder{&context};
    mlir::Location loc = builder.getUnknownLoc();
    mlir::Block inputs;
    mlir::OwningOpRef<mlir::ModuleOp> module;
    llvm::StringMap<mlir::Operation*> operations;

    TransferFixture()
    {
        context.loadDialect<mlir::quantum::QuantumDialect>();
        module = mlir::ModuleOp::create(loc);
        builder.setInsertionPointToEnd(module->getBody());
    }
    mlir::Type qubit(unsigned width)
    { return mlir::quantum::QubitType::get(&context, width); }
    mlir::Value input(unsigned width)
    { return inputs.addArgument(qubit(width), loc); }
    mlir::Operation*
    add(llvm::StringRef id,
        llvm::StringRef name,
        mlir::ValueRange operands,
        mlir::TypeRange results)
    {
        mlir::OperationState state(loc, name);
        state.addOperands(operands);
        state.addTypes(results);
        auto* op = builder.create(state);
        operations[id] = op;
        return op;
    }
    mlir::Operation* operation(llvm::StringRef id) { return operations.at(id); }
    mlir::Value value(llvm::StringRef id, unsigned index = 0)
    { return operation(id)->getResult(index); }
};
} // namespace

TEST_CASE(
    "Register mapping interface preserves lattice states and ignores angles")
{
    TransferFixture fixture;
    auto q = fixture.input(4);
    auto angle =
        fixture.inputs.addArgument(fixture.builder.getF64Type(), fixture.loc);
    fixture.add("rotate", "quantum.Rz", {q, angle}, {fixture.qubit(4)});
    fixture.add(
        "split",
        "quantum.split",
        {q},
        {fixture.qubit(1), fixture.qubit(3)});
    fixture.add(
        "merge",
        "quantum.merge",
        {fixture.input(1), fixture.input(3)},
        {fixture.qubit(4)});
    using mlir::quantum::InferRegisterMappingInterface;
    using mlir::quantum::RegisterMappingValue;
    auto segment = mlir::quantum::RegisterSegment::get(q, 0, 3);
    REQUIRE(llvm::succeeded(segment));
    auto mapping = mlir::quantum::RegisterMapping::get({*segment});
    REQUIRE(llvm::succeeded(mapping));
    auto known = RegisterMappingValue::known(*mapping);

    SUBCASE(
        "Classical uninitialized and unknown states do not constrain "
        "provenance")
    {
        auto interface = llvm::cast<InferRegisterMappingInterface>(
            fixture.operation("rotate"));
        for (auto angle :
             {RegisterMappingValue(), RegisterMappingValue::unknown()}) {
            unsigned callbacks = 0;
            interface.inferResultMappings(
                {known, angle},
                [&](mlir::Value result, const auto &mapping) {
                    ++callbacks;
                    CHECK(result == fixture.value("rotate"));
                    CHECK(mapping == known);
                });
            CHECK(callbacks == 1);
        }
    }
    SUBCASE("Primitive gates forward unavailable quantum mappings")
    {
        auto interface = llvm::cast<InferRegisterMappingInterface>(
            fixture.operation("rotate"));
        for (auto input :
             {RegisterMappingValue(), RegisterMappingValue::unknown()}) {
            unsigned callbacks = 0;
            interface.inferResultMappings(
                {input, RegisterMappingValue::unknown()},
                [&](mlir::Value result, const auto &mapping) {
                    ++callbacks;
                    CHECK(result == fixture.value("rotate"));
                    CHECK(mapping == input);
                });
            CHECK(callbacks == 1);
        }
    }
    SUBCASE("Split propagates unavailable mappings to every result")
    {
        auto interface = llvm::cast<InferRegisterMappingInterface>(
            fixture.operation("split"));
        for (auto input :
             {RegisterMappingValue(), RegisterMappingValue::unknown()}) {
            unsigned callbacks = 0;
            interface.inferResultMappings(
                {input},
                [&](mlir::Value result, const auto &mapping) {
                    CHECK(result == fixture.value("split", callbacks));
                    ++callbacks;
                    CHECK(mapping == input);
                });
            CHECK(callbacks == 2);
        }
    }
    SUBCASE("Merge waits for missing inputs and propagates unknown")
    {
        auto interface = llvm::cast<InferRegisterMappingInterface>(
            fixture.operation("merge"));
        unsigned callbacks = 0;
        interface.inferResultMappings(
            {known, RegisterMappingValue()},
            [&](mlir::Value result, const auto &mapping) {
                ++callbacks;
                CHECK(result == fixture.value("merge"));
                CHECK(mapping.isUninitialized());
            });
        CHECK(callbacks == 1);
        callbacks = 0;
        interface.inferResultMappings(
            {RegisterMappingValue(), RegisterMappingValue::unknown()},
            [&](mlir::Value result, const auto &mapping) {
                ++callbacks;
                CHECK(result == fixture.value("merge"));
                CHECK(mapping.isUnknown());
            });
        CHECK(callbacks == 1);
    }
}

TEST_CASE(
    "Register mapping transfers split and concatenate descending multi-origin "
    "selections")
{
    TransferFixture fixture;
    auto a = fixture.input(6), b = fixture.input(3);
    fixture.add(
        "split",
        "quantum.split",
        {a},
        {fixture.qubit(2), fixture.qubit(4)});
    fixture.add(
        "merge",
        "quantum.merge",
        {fixture.input(4), fixture.input(2)},
        {fixture.qubit(6)});
    using mlir::quantum::RegisterMapping;
    using mlir::quantum::RegisterMappingValue;
    using mlir::quantum::RegisterSegment;
    auto descendingA = RegisterSegment::get(a, 5, 1, -2);
    auto descendingB = RegisterSegment::get(b, 2, 0, -1);
    REQUIRE(llvm::succeeded(descendingA));
    REQUIRE(llvm::succeeded(descendingB));
    auto input = RegisterMapping::get({*descendingA, *descendingB});
    REQUIRE(llvm::succeeded(input));

    // Quantum has no selection op yet. Seed the transfer directly to verify
    // that it preserves strided provenance once such mappings are available.
    llvm::SmallVector<RegisterMappingValue> outputs;
    auto split = llvm::cast<mlir::quantum::InferRegisterMappingInterface>(
        fixture.operation("split"));
    split.inferResultMappings(
        {RegisterMappingValue::known(*input)},
        [&](mlir::Value result, const auto &mapping) {
            CHECK(result == fixture.value("split", outputs.size()));
            outputs.push_back(mapping);
        });
    REQUIRE(outputs.size() == 2);
    REQUIRE(outputs[0].isKnown());
    REQUIRE(outputs[1].isKnown());
    CHECK(outputs[0].getMapping().getSize() == 2);
    CHECK(outputs[1].getMapping().getSize() == 4);
    REQUIRE(outputs[0].getMapping().getSegments().size() == 1);
    REQUIRE(outputs[1].getMapping().getSegments().size() == 2);
    const auto &head = outputs[0].getMapping().getSegments().front();
    CHECK(head.getOrigin() == a);
    CHECK(head.getStart() == 5);
    CHECK(head.getStop() == 3);
    CHECK(head.getStride() == -2);
    const auto &tail = outputs[1].getMapping().getSegments();
    CHECK(tail[0].getOrigin() == a);
    CHECK(tail[0].getStart() == 1);
    CHECK(tail[0].getSize() == 1);
    CHECK(tail[1].getOrigin() == b);
    CHECK(tail[1].getStart() == 2);
    CHECK(tail[1].getStop() == 0);
    CHECK(tail[1].getStride() == -1);

    auto merge = llvm::cast<mlir::quantum::InferRegisterMappingInterface>(
        fixture.operation("merge"));
    unsigned callbacks = 0;
    merge.inferResultMappings(
        {outputs[1], outputs[0]},
        [&](mlir::Value result, const auto &mapping) {
            ++callbacks;
            CHECK(result == fixture.value("merge"));
            REQUIRE(mapping.isKnown());
            auto segments = mapping.getMapping().getSegments();
            REQUIRE(segments.size() == 3);
            CHECK(mapping.getMapping().getSize() == 6);
            CHECK(segments[0].getOrigin() == a);
            CHECK(segments[0].getStart() == 1);
            CHECK(segments[1].getOrigin() == b);
            CHECK(segments[1].getStart() == 2);
            CHECK(segments[1].getStop() == 0);
            CHECK(segments[1].getStride() == -1);
            CHECK(segments[2].getOrigin() == a);
            CHECK(segments[2].getStart() == 5);
            CHECK(segments[2].getStop() == 3);
            CHECK(segments[2].getStride() == -2);
        });
    CHECK(callbacks == 1);
}

TEST_CASE("Deallocation does not report any result mappings")
{
    TransferFixture fixture;
    auto q = fixture.input(4);
    auto* op = fixture.add("free", "quantum.deallocate", {q}, {});
    auto interface =
        mlir::cast<mlir::quantum::InferRegisterMappingInterface>(op);
    unsigned callbacks = 0;
    interface.inferResultMappings(
        {mlir::quantum::RegisterMappingValue::unknown()},
        [&](mlir::Value, const auto &) { ++callbacks; });
    CHECK(callbacks == 0);
}
