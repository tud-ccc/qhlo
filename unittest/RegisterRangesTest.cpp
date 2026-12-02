//===---- RegisterRangesTest.cpp - Register range analysis tests ----------===//
//
// @author  Lars Schütze (lars.schuetze@tu-dresden.de)
//===----------------------------------------------------------------------===//

#include "quantum-mlir/Dialect/Quantum/Analysis/RegisterRangesAnalysis.h"
#include "quantum-mlir/Dialect/Quantum/IR/QuantumOps.h"
#include "quantum-mlir/Dialect/Quantum/Interfaces/InferRegisterRangesInterface.h"

#include <cstdint>
#include <doctest/doctest.h>
#include <initializer_list>
#include <mlir/Analysis/DataFlow/ConstantPropagationAnalysis.h>
#include <mlir/Analysis/DataFlow/DeadCodeAnalysis.h>
#include <mlir/Dialect/Func/IR/FuncOps.h>
#include <mlir/Dialect/SCF/IR/SCF.h>
#include <mlir/IR/Block.h>
#include <mlir/IR/Builders.h>
#include <mlir/IR/BuiltinOps.h>
#include <mlir/Parser/Parser.h>
#include <utility>

namespace {

struct RegisterRangesFixture {
    mlir::MLIRContext context;
    mlir::OwningOpRef<mlir::ModuleOp> module;
    mlir::DataFlowSolver solver;

    explicit RegisterRangesFixture(llvm::StringRef source)
    {
        context.loadDialect<
            mlir::quantum::QuantumDialect,
            mlir::func::FuncDialect,
            mlir::scf::SCFDialect>();
        module = mlir::parseSourceString<mlir::ModuleOp>(source, &context);
        REQUIRE(module);
        solver.load<mlir::dataflow::DeadCodeAnalysis>();
        solver.load<mlir::dataflow::SparseConstantPropagation>();
        solver.load<mlir::quantum::dataflow::RegisterRangesAnalysis>();
        REQUIRE(mlir::succeeded(solver.initializeAndRun(*module)));
    }

    mlir::Operation* operation(llvm::StringRef name)
    {
        mlir::Operation* found = nullptr;
        module->walk([&](mlir::Operation* op) {
            if (auto id = op->getAttrOfType<mlir::StringAttr>("test.id"))
                if (id.getValue() == name) {
                    REQUIRE(found == nullptr);
                    found = op;
                }
        });
        REQUIRE(found);
        return found;
    }

    mlir::Value value(llvm::StringRef name, unsigned result = 0)
    { return operation(name)->getResult(result); }

    const mlir::quantum::RegisterRanges &ranges(mlir::Value value)
    {
        auto* lattice =
            solver.lookupState<mlir::quantum::dataflow::RegisterRangesLattice>(
                value);
        REQUIRE(lattice);
        return lattice->getValue();
    }

    // Compare logical lanes rather than interval boundaries, so coalescing
    // adjacent intervals does not change the contract under test.
    void expectLanes(
        mlir::Value value,
        std::initializer_list<std::pair<mlir::Value, uint64_t>> expected)
    {
        const auto &mapping = ranges(value);
        CHECK_FALSE(mapping.isUninitialized());
        if (mapping.isUninitialized()) return;
        llvm::SmallVector<std::pair<mlir::Value, uint64_t>> actual;
        for (const auto &range : mapping.getValue()) {
            auto bounds = range.getRanges();
            for (uint64_t i = bounds.umin().getZExtValue();
                 i < bounds.umax().getZExtValue();
                 ++i)
                actual.emplace_back(range.getRegisterValue(), i);
        }
        REQUIRE(actual.size() == expected.size());
        for (auto [observed, wanted] : llvm::zip(actual, expected)) {
            CHECK(observed.first == wanted.first);
            CHECK(observed.second == wanted.second);
        }
    }
};

} // namespace

TEST_CASE("Register range analysis preserves ordered multi-allocation lanes")
{
    RegisterRangesFixture fixture(R"mlir(
      module {
        func.func @test() {
          %a = "quantum.alloc"() {test.id = "a"} : () -> !quantum.qubit<4>
          %b = "quantum.alloc"() {test.id = "b"} : () -> !quantum.qubit<2>
          %a0, %a1, %a2, %a3 = "quantum.split"(%a) : (!quantum.qubit<4>) -> (!quantum.qubit<1>, !quantum.qubit<1>, !quantum.qubit<1>, !quantum.qubit<1>)
          %b0, %b1 = "quantum.split"(%b) : (!quantum.qubit<2>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
          %reordered = "quantum.merge"(%a3, %a1) {test.id = "reordered"} : (!quantum.qubit<1>, !quantum.qubit<1>) -> !quantum.qubit<2>
          %merged = "quantum.merge"(%reordered, %b0) {test.id = "merged"} : (!quantum.qubit<2>, !quantum.qubit<1>) -> !quantum.qubit<3>
          %head, %tail = "quantum.split"(%merged) {test.id = "split"} : (!quantum.qubit<3>) -> (!quantum.qubit<1>, !quantum.qubit<2>)
          %h = "quantum.H"(%tail) {test.id = "h"} : (!quantum.qubit<2>) -> !quantum.qubit<2>
          %other = "quantum.merge"(%a2, %b1) : (!quantum.qubit<1>, !quantum.qubit<1>) -> !quantum.qubit<2>
          %control, %target = "quantum.CNOT"(%h, %other) {test.id = "cnot"} : (!quantum.qubit<2>, !quantum.qubit<2>) -> (!quantum.qubit<2>, !quantum.qubit<2>)
          return
        }
      }
    )mlir");
    auto a = fixture.value("a"), b = fixture.value("b");
    fixture.expectLanes(
        a,
        {
            {a, 0},
            {a, 1},
            {a, 2},
            {a, 3}
    });
    fixture.expectLanes(
        b,
        {
            {b, 0},
            {b, 1}
    });
    fixture.expectLanes(
        fixture.value("reordered"),
        {
            {a, 3},
            {a, 1}
    });
    fixture.expectLanes(
        fixture.value("merged"),
        {
            {a, 3},
            {a, 1},
            {b, 0}
    });
    fixture.expectLanes(
        fixture.value("split"),
        {
            {a, 3}
    });
    fixture.expectLanes(
        fixture.value("split", 1),
        {
            {a, 1},
            {b, 0}
    });
    fixture.expectLanes(
        fixture.value("h"),
        {
            {a, 1},
            {b, 0}
    });
    fixture.expectLanes(
        fixture.value("cnot"),
        {
            {a, 1},
            {b, 0}
    });
    fixture.expectLanes(
        fixture.value("cnot", 1),
        {
            {a, 2},
            {b, 1}
    });
}

TEST_CASE("Register range analysis preserves equal mappings at branch joins")
{
    RegisterRangesFixture fixture(R"mlir(
      module {
        func.func @test(%condition: i1) {
          %a = "quantum.alloc"() {test.id = "a"} : () -> !quantum.qubit<2>
          %a0, %a1 = "quantum.split"(%a) : (!quantum.qubit<2>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
          %joined = scf.if %condition -> (!quantum.qubit<2>) {
            %m = "quantum.merge"(%a1, %a0) : (!quantum.qubit<1>, !quantum.qubit<1>) -> !quantum.qubit<2>
            %h = "quantum.H"(%m) : (!quantum.qubit<2>) -> !quantum.qubit<2>
            scf.yield %h : !quantum.qubit<2>
          } else {
            %m = "quantum.merge"(%a1, %a0) : (!quantum.qubit<1>, !quantum.qubit<1>) -> !quantum.qubit<2>
            scf.yield %m : !quantum.qubit<2>
          }
          %out = "quantum.H"(%joined) {test.id = "out"} : (!quantum.qubit<2>) -> !quantum.qubit<2>
          return
        }
      }
    )mlir");
    auto a = fixture.value("a");
    fixture.expectLanes(
        fixture.value("out"),
        {
            {a, 1},
            {a, 0}
    });
}

TEST_CASE("Register range analysis does not concatenate alternative paths")
{
    RegisterRangesFixture fixture(R"mlir(
      module {
        func.func @test(%condition: i1) {
          %a = "quantum.alloc"() {test.id = "a"} : () -> !quantum.qubit<2>
          %a0, %a1 = "quantum.split"(%a) : (!quantum.qubit<2>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
          %b = "quantum.alloc"() : () -> !quantum.qubit<1>
          %differentIndex = scf.if %condition -> (!quantum.qubit<1>) {
            scf.yield %a0 : !quantum.qubit<1>
          } else {
            scf.yield %a1 : !quantum.qubit<1>
          }
          %differentOrigin = scf.if %condition -> (!quantum.qubit<1>) {
            scf.yield %a0 : !quantum.qubit<1>
          } else {
            scf.yield %b : !quantum.qubit<1>
          }
          %differentOrder = scf.if %condition -> (!quantum.qubit<2>) {
            %m = "quantum.merge"(%a0, %a1) : (!quantum.qubit<1>, !quantum.qubit<1>) -> !quantum.qubit<2>
            scf.yield %m : !quantum.qubit<2>
          } else {
            %m = "quantum.merge"(%a1, %a0) : (!quantum.qubit<1>, !quantum.qubit<1>) -> !quantum.qubit<2>
            scf.yield %m : !quantum.qubit<2>
          }
          "quantum.H"(%differentIndex) {test.id = "index"} : (!quantum.qubit<1>) -> !quantum.qubit<1>
          "quantum.H"(%differentOrigin) {test.id = "origin"} : (!quantum.qubit<1>) -> !quantum.qubit<1>
          "quantum.H"(%differentOrder) {test.id = "order"} : (!quantum.qubit<2>) -> !quantum.qubit<2>
          return
        }
      }
    )mlir");
    // The current API has no explicit unknown state. Until one is introduced,
    // an unavailable exact mapping must not expose a populated range sequence.
    CHECK(fixture.ranges(fixture.value("index")).isUninitialized());
    CHECK(fixture.ranges(fixture.value("origin")).isUninitialized());
    CHECK(fixture.ranges(fixture.value("order")).isUninitialized());
}

TEST_CASE("Register range analysis treats gate formals as local origins")
{
    RegisterRangesFixture fixture(R"mlir(
      module {
        "quantum.gate"() <{sym_name = "helper", function_type = (!quantum.qubit<2>) -> !quantum.qubit<2>}> ({
        ^bb0(%q: !quantum.qubit<2>):
          %h = "quantum.H"(%q) {test.id = "h"} : (!quantum.qubit<2>) -> !quantum.qubit<2>
          "quantum.return"(%h) {test.id = "return"} : (!quantum.qubit<2>) -> ()
        }) : () -> ()
      }
    )mlir");
    auto q = fixture.operation("h")->getOperand(0);
    SUBCASE("Formal argument")
    {
        fixture.expectLanes(
            q,
            {
                {q, 0},
                {q, 1}
        });
    }
    SUBCASE("Primitive result")
    {
        fixture.expectLanes(
            fixture.value("h"),
            {
                {q, 0},
                {q, 1}
        });
    }
    SUBCASE("Returned value")
    {
        fixture.expectLanes(
            fixture.operation("return")->getOperand(0),
            {
                {q, 0},
                {q, 1}
        });
    }
}

TEST_CASE(
    "Register range analysis instantiates reordered gate results per call")
{
    RegisterRangesFixture fixture(R"mlir(
      module {
        "quantum.gate"() <{sym_name = "reverse", function_type = (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)}> ({
        ^bb0(%a: !quantum.qubit<1>, %b: !quantum.qubit<1>):
          %h = "quantum.H"(%a) : (!quantum.qubit<1>) -> !quantum.qubit<1>
          "quantum.return"(%b, %h) : (!quantum.qubit<1>, !quantum.qubit<1>) -> ()
        }) : () -> ()
        func.func @test() {
          %a = "quantum.alloc"() {test.id = "a"} : () -> !quantum.qubit<2>
          %b = "quantum.alloc"() {test.id = "b"} : () -> !quantum.qubit<2>
          %a0, %a1 = "quantum.split"(%a) : (!quantum.qubit<2>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
          %b0, %b1 = "quantum.split"(%b) : (!quantum.qubit<2>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
          %r0, %r1 = "quantum.call"(%a1, %b0) <{callee = @reverse}> {test.id = "first"} : (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
          %s0, %s1 = "quantum.call"(%b1, %a0) <{callee = @reverse}> {test.id = "second"} : (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
          return
        }
      }
    )mlir");
    auto a = fixture.value("a"), b = fixture.value("b");
    SUBCASE("First call, first result")
    {
        fixture.expectLanes(
            fixture.value("first"),
            {
                {b, 0}
        });
    }
    SUBCASE("First call, second result")
    {
        fixture.expectLanes(
            fixture.value("first", 1),
            {
                {a, 1}
        });
    }
    SUBCASE("Second call, first result")
    {
        fixture.expectLanes(
            fixture.value("second"),
            {
                {a, 0}
        });
    }
    SUBCASE("Second call, second result")
    {
        fixture.expectLanes(
            fixture.value("second", 1),
            {
                {b, 1}
        });
    }
}

TEST_CASE("Register range slicing removes consumed intervals")
{
    mlir::MLIRContext context;
    context.loadDialect<mlir::quantum::QuantumDialect>();
    mlir::OpBuilder builder(&context);
    mlir::Block block;
    auto reg = block.addArgument(
        mlir::quantum::QubitType::get(&context, 6),
        builder.getUnknownLoc());
    auto range = [&](unsigned start, unsigned end) {
        llvm::APInt lower(64, start);
        llvm::APInt upper(64, end);
        return mlir::quantum::ConstantRegisterRanges(
            reg,
            {lower, upper, lower, upper});
    };
    const mlir::quantum::RegisterRanges ranges(
        llvm::ArrayRef<mlir::quantum::ConstantRegisterRanges>{
            range(0, 2),
            range(2, 6)});

    CHECK(ranges.drop_front(0) == ranges);
    CHECK(
        ranges.drop_front(1)
        == mlir::quantum::RegisterRanges(
            llvm::ArrayRef<mlir::quantum::ConstantRegisterRanges>{
                range(1, 2),
                range(2, 6)}));
    CHECK(ranges.drop_front(2) == mlir::quantum::RegisterRanges(range(2, 6)));
    CHECK(ranges.drop_front(3) == mlir::quantum::RegisterRanges(range(3, 6)));
    CHECK(ranges.drop_front(6).isUninitialized());
    CHECK(
        ranges.drop_front(2).take_front(2)
        == mlir::quantum::RegisterRanges(range(2, 4)));
}
