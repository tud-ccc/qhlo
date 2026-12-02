// Tests register-mapping inference and dataflow propagation.
//
// @author  Lars Schütze (lars.schuetze@tu-dresden.de)
//===----------------------------------------------------------------------===//

#include "quantum-mlir/Dialect/Quantum/Analysis/RegisterMappingAnalysis.h"

#include "quantum-mlir/Dialect/Quantum/IR/QuantumOps.h"
#include "quantum-mlir/Dialect/Quantum/Interfaces/InferRegisterMappingInterface.h"

#include <cstdint>
#include <doctest/doctest.h>
#include <initializer_list>
#include <mlir/Analysis/DataFlow/ConstantPropagationAnalysis.h>
#include <mlir/Analysis/DataFlow/DeadCodeAnalysis.h>
#include <mlir/Dialect/ControlFlow/IR/ControlFlowOps.h>
#include <mlir/Dialect/Func/IR/FuncOps.h>
#include <mlir/Dialect/SCF/IR/SCF.h>
#include <mlir/IR/Block.h>
#include <mlir/IR/Builders.h>
#include <mlir/IR/BuiltinOps.h>
#include <mlir/IR/SymbolTable.h>
#include <mlir/Parser/Parser.h>
#include <string>
#include <utility>

namespace {

struct RegisterMappingAnalysisFixture {
    mlir::MLIRContext context;
    mlir::OwningOpRef<mlir::ModuleOp> module;
    mlir::DataFlowSolver solver;

    explicit RegisterMappingAnalysisFixture(
        llvm::StringRef source,
        llvm::StringRef rootSymbol = {})
    {
        context.loadDialect<
            mlir::quantum::QuantumDialect,
            mlir::cf::ControlFlowDialect,
            mlir::func::FuncDialect,
            mlir::scf::SCFDialect>();
        module = mlir::parseSourceString<mlir::ModuleOp>(source, &context);
        REQUIRE(module);
        solver.load<mlir::dataflow::DeadCodeAnalysis>();
        solver.load<mlir::dataflow::SparseConstantPropagation>();
        solver.load<mlir::quantum::dataflow::RegisterMappingAnalysis>();
        mlir::Operation* root = module->getOperation();
        if (!rootSymbol.empty()) {
            root = mlir::SymbolTable::lookupSymbolIn(*module, rootSymbol);
            REQUIRE(root);
        }
        REQUIRE(mlir::succeeded(solver.initializeAndRun(root)));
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

    const mlir::quantum::RegisterMappingValue &ranges(mlir::Value value)
    {
        auto* lattice =
            solver.lookupState<mlir::quantum::dataflow::RegisterMappingLattice>(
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
        CHECK(mapping.isKnown());
        if (!mapping.isKnown()) return;
        llvm::SmallVector<std::pair<mlir::Value, uint64_t>> actual;
        for (const auto &segment : mapping.getMapping().getSegments())
            for (uint64_t i = 0; i < segment.getSize(); ++i)
                actual.emplace_back(segment.getOrigin(), segment.getIndex(i));
        REQUIRE(actual.size() == expected.size());
        for (auto [observed, wanted] : llvm::zip(actual, expected)) {
            CHECK(observed.first == wanted.first);
            CHECK(observed.second == wanted.second);
        }
    }
};

} // namespace

TEST_CASE("Register mapping analysis preserves ordered multi-allocation lanes")
{
    RegisterMappingAnalysisFixture fixture(R"mlir(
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

TEST_CASE("Register mapping analysis preserves equal mappings at branch joins")
{
    RegisterMappingAnalysisFixture fixture(R"mlir(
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

TEST_CASE("Register mapping analysis does not concatenate alternative paths")
{
    RegisterMappingAnalysisFixture fixture(R"mlir(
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
    CHECK(fixture.ranges(fixture.value("index")).isUnknown());
    CHECK(fixture.ranges(fixture.value("origin")).isUnknown());
    CHECK(fixture.ranges(fixture.value("order")).isUnknown());
}

TEST_CASE("Register mapping analysis treats gate formals as local origins")
{
    RegisterMappingAnalysisFixture fixture(R"mlir(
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
    "Register mapping analysis instantiates reordered gate results per call")
{
    RegisterMappingAnalysisFixture fixture(R"mlir(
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

TEST_CASE(
    "Register mapping interface preserves lattice states and ignores angles")
{
    RegisterMappingAnalysisFixture fixture(R"mlir(
      module {
        func.func @test(%angle: f64) {
          %q = "quantum.alloc"() {test.id = "q"} : () -> !quantum.qubit<4>
          %r = "quantum.Rz"(%q, %angle) {test.id = "rotate"} : (!quantum.qubit<4>, f64) -> !quantum.qubit<4>
          %a, %b = "quantum.split"(%r) {test.id = "split"} : (!quantum.qubit<4>) -> (!quantum.qubit<1>, !quantum.qubit<3>)
          %m = "quantum.merge"(%a, %b) {test.id = "merge"} : (!quantum.qubit<1>, !quantum.qubit<3>) -> !quantum.qubit<4>
          %bits, %out = "quantum.measure"(%m) {test.id = "measure"} : (!quantum.qubit<4>) -> (!quantum.measurement<4>, !quantum.qubit<4>)
          return
        }
      }
    )mlir");
    using mlir::quantum::InferRegisterMappingInterface;
    using mlir::quantum::RegisterMappingValue;
    auto known = fixture.ranges(fixture.value("q"));
    REQUIRE(known.isKnown());
    CHECK(fixture.ranges(fixture.value("rotate")) == known);
    CHECK(fixture.ranges(fixture.value("merge")) == known);
    CHECK(fixture.ranges(fixture.value("measure", 1)) == known);
    CHECK_FALSE(fixture.ranges(fixture.value("measure")).isKnown());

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

TEST_CASE("Register mapping analysis treats unsupported producers as unknown")
{
    RegisterMappingAnalysisFixture fixture(R"mlir(
      module {
        func.func @test() {
          %q = "quantum.alloc"() : () -> !quantum.qubit<2>
          %cast = builtin.unrealized_conversion_cast %q : !quantum.qubit<2> to !quantum.qubit<2>
          %a, %b = "quantum.split"(%cast) {test.id = "split"} : (!quantum.qubit<2>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
          %m = "quantum.merge"(%a, %b) {test.id = "merge"} : (!quantum.qubit<1>, !quantum.qubit<1>) -> !quantum.qubit<2>
          return
        }
      }
    )mlir");
    CHECK(
        fixture.ranges(fixture.operation("split")->getOperand(0)).isUnknown());
    CHECK(fixture.ranges(fixture.value("split")).isUnknown());
    CHECK(fixture.ranges(fixture.value("split", 1)).isUnknown());
    CHECK(fixture.ranges(fixture.value("merge")).isUnknown());
}

TEST_CASE(
    "Register mapping transfers preserve identity through reset barrier and "
    "swap")
{
    RegisterMappingAnalysisFixture fixture(R"mlir(
      module {
        func.func @test() {
          %a = "quantum.alloc"() {test.id = "a"} : () -> !quantum.qubit<6>
          %b = "quantum.alloc"() {test.id = "b"} : () -> !quantum.qubit<2>
          %a01, %a23, %a45 = "quantum.split"(%a) : (!quantum.qubit<6>) -> (!quantum.qubit<2>, !quantum.qubit<2>, !quantum.qubit<2>)
          %m = "quantum.merge"(%a45, %b) : (!quantum.qubit<2>, !quantum.qubit<2>) -> !quantum.qubit<4>
          %r = "quantum.reset"(%m) {test.id = "reset"} : (!quantum.qubit<4>) -> !quantum.qubit<4>
          %p, %x, %y = "quantum.barrier"(%r, %a01, %a23) {test.id = "barrier"} : (!quantum.qubit<4>, !quantum.qubit<2>, !quantum.qubit<2>) -> (!quantum.qubit<4>, !quantum.qubit<2>, !quantum.qubit<2>)
          %s0, %s1 = "quantum.SWAP"(%x, %y) {test.id = "swap"} : (!quantum.qubit<2>, !quantum.qubit<2>) -> (!quantum.qubit<2>, !quantum.qubit<2>)
          %bits, %q = "quantum.measure"(%p) {test.id = "measure"} : (!quantum.qubit<4>) -> (!quantum.measurement<4>, !quantum.qubit<4>)
          "quantum.deallocate"(%q) {test.id = "deallocate"} : (!quantum.qubit<4>) -> ()
          "quantum.deallocate"(%s0) : (!quantum.qubit<2>) -> ()
          "quantum.deallocate"(%s1) : (!quantum.qubit<2>) -> ()
          return
        }
      }
    )mlir");
    auto a = fixture.value("a"), b = fixture.value("b");
    fixture.expectLanes(
        fixture.value("reset"),
        {
            {a, 4},
            {a, 5},
            {b, 0},
            {b, 1}
    });
    CHECK(
        fixture.ranges(fixture.value("barrier"))
        == fixture.ranges(fixture.value("reset")));
    fixture.expectLanes(
        fixture.value("barrier", 1),
        {
            {a, 0},
            {a, 1}
    });
    fixture.expectLanes(
        fixture.value("barrier", 2),
        {
            {a, 2},
            {a, 3}
    });
    // SWAP exchanges states, while each SSA result retains the corresponding
    // input's physical register identity.
    fixture.expectLanes(
        fixture.value("swap"),
        {
            {a, 0},
            {a, 1}
    });
    fixture.expectLanes(
        fixture.value("swap", 1),
        {
            {a, 2},
            {a, 3}
    });
    CHECK(
        fixture.ranges(fixture.value("measure", 1))
        == fixture.ranges(fixture.value("reset")));
    CHECK_FALSE(fixture.ranges(fixture.value("measure")).isKnown());

    auto deallocate = llvm::cast<mlir::quantum::InferRegisterMappingInterface>(
        fixture.operation("deallocate"));
    unsigned callbacks = 0;
    deallocate.inferResultMappings(
        {fixture.ranges(fixture.value("measure", 1))},
        [&](mlir::Value, const auto &) { ++callbacks; });
    CHECK(callbacks == 0);
}

TEST_CASE(
    "Register mapping transfers split and concatenate descending multi-origin "
    "selections")
{
    RegisterMappingAnalysisFixture fixture(R"mlir(
      module {
        func.func @test() {
          %a = "quantum.alloc"() {test.id = "a"} : () -> !quantum.qubit<6>
          %b = "quantum.alloc"() {test.id = "b"} : () -> !quantum.qubit<3>
          %head, %tail = "quantum.split"(%a) {test.id = "split"} : (!quantum.qubit<6>) -> (!quantum.qubit<2>, !quantum.qubit<4>)
          %m = "quantum.merge"(%tail, %head) {test.id = "merge"} : (!quantum.qubit<4>, !quantum.qubit<2>) -> !quantum.qubit<6>
          return
        }
      }
    )mlir");
    using mlir::quantum::RegisterMapping;
    using mlir::quantum::RegisterMappingValue;
    using mlir::quantum::RegisterSegment;
    auto a = fixture.value("a"), b = fixture.value("b");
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

TEST_CASE("Register mapping solver converges across for loop backedges")
{
    bool reordered = false;
    SUBCASE(
        "Equivalent mappings retain provenance despite different partitions")
    {}
    SUBCASE("Reordered mappings converge to unknown") { reordered = true; }
    std::string source = R"mlir(
      module {
        func.func @test(%lower: index, %upper: index, %step: index) {
          %a = "quantum.alloc"() {test.id = "a"} : () -> !quantum.qubit<4>
          %loop = scf.for %i = %lower to %upper step %step iter_args(%q = %a) -> (!quantum.qubit<4>) {
            %left, %right = "quantum.split"(%q) {test.id = "split"} : (!quantum.qubit<4>) -> (!quantum.qubit<2>, !quantum.qubit<2>)
            %m = "quantum.merge"()mlir";
    source += reordered ? "%right, %left" : "%left, %right";
    source +=
        R"mlir() {test.id = "merge"} : (!quantum.qubit<2>, !quantum.qubit<2>) -> !quantum.qubit<4>
            %h = "quantum.H"(%m) {test.id = "body"} : (!quantum.qubit<4>) -> !quantum.qubit<4>
            scf.yield %h : !quantum.qubit<4>
          }
          %out = "quantum.H"(%loop) {test.id = "out"} : (!quantum.qubit<4>) -> !quantum.qubit<4>
          return
        }
      }
    )mlir";
    RegisterMappingAnalysisFixture fixture(source);
    auto initial = fixture.ranges(fixture.value("a"));
    REQUIRE(initial.isKnown());
    auto argument = fixture.operation("split")->getOperand(0);
    auto loopResult = fixture.operation("out")->getOperand(0);
    if (reordered) {
        CHECK(fixture.ranges(argument).isUnknown());
        CHECK(fixture.ranges(fixture.value("merge")).isUnknown());
        CHECK(fixture.ranges(fixture.value("body")).isUnknown());
        CHECK(fixture.ranges(loopResult).isUnknown());
        CHECK(fixture.ranges(fixture.value("out")).isUnknown());
    } else {
        CHECK(fixture.ranges(argument) == initial);
        CHECK(fixture.ranges(fixture.value("merge")) == initial);
        CHECK(fixture.ranges(fixture.value("body")) == initial);
        CHECK(fixture.ranges(loopResult) == initial);
        CHECK(fixture.ranges(fixture.value("out")) == initial);
    }
}

TEST_CASE("Register mapping solver converges across while loop regions")
{
    bool reordered = false;
    SUBCASE("Both regions preserve the original register mapping") {}
    SUBCASE("A reordered backedge makes both region arguments unknown")
    { reordered = true; }
    std::string source = R"mlir(
      module {
        func.func @test(%condition: i1) {
          %a = "quantum.alloc"() {test.id = "a"} : () -> !quantum.qubit<4>
          %loop = scf.while (%before = %a) : (!quantum.qubit<4>) -> !quantum.qubit<4> {
            %h = "quantum.H"(%before) {test.id = "before"} : (!quantum.qubit<4>) -> !quantum.qubit<4>
            scf.condition(%condition) %h : !quantum.qubit<4>
          } do {
          ^bb0(%after: !quantum.qubit<4>):
            %left, %right = "quantum.split"(%after) {test.id = "split"} : (!quantum.qubit<4>) -> (!quantum.qubit<2>, !quantum.qubit<2>)
            %m = "quantum.merge"()mlir";
    source += reordered ? "%right, %left" : "%left, %right";
    source +=
        R"mlir() {test.id = "merge"} : (!quantum.qubit<2>, !quantum.qubit<2>) -> !quantum.qubit<4>
            scf.yield %m : !quantum.qubit<4>
          }
          %out = "quantum.H"(%loop) {test.id = "out"} : (!quantum.qubit<4>) -> !quantum.qubit<4>
          return
        }
      }
    )mlir";
    RegisterMappingAnalysisFixture fixture(source);
    auto initial = fixture.ranges(fixture.value("a"));
    REQUIRE(initial.isKnown());
    auto beforeArgument = fixture.operation("before")->getOperand(0);
    auto afterArgument = fixture.operation("split")->getOperand(0);
    auto loopResult = fixture.operation("out")->getOperand(0);
    if (reordered) {
        CHECK(fixture.ranges(beforeArgument).isUnknown());
        CHECK(fixture.ranges(fixture.value("before")).isUnknown());
        CHECK(fixture.ranges(afterArgument).isUnknown());
        CHECK(fixture.ranges(fixture.value("merge")).isUnknown());
        CHECK(fixture.ranges(loopResult).isUnknown());
        CHECK(fixture.ranges(fixture.value("out")).isUnknown());
    } else {
        CHECK(fixture.ranges(beforeArgument) == initial);
        CHECK(fixture.ranges(fixture.value("before")) == initial);
        CHECK(fixture.ranges(afterArgument) == initial);
        CHECK(fixture.ranges(fixture.value("merge")) == initial);
        CHECK(fixture.ranges(loopResult) == initial);
        CHECK(fixture.ranges(fixture.value("out")) == initial);
    }
}

TEST_CASE("Register mapping solver joins known and unknown branch mappings")
{
    RegisterMappingAnalysisFixture fixture(R"mlir(
      module {
        func.func @test(%condition: i1) {
          %a = "quantum.alloc"() {test.id = "a"} : () -> !quantum.qubit<2>
          %joined = scf.if %condition -> (!quantum.qubit<2>) {
            %left, %right = "quantum.split"(%a) : (!quantum.qubit<2>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
            %m = "quantum.merge"(%left, %right) : (!quantum.qubit<1>, !quantum.qubit<1>) -> !quantum.qubit<2>
            scf.yield %m : !quantum.qubit<2>
          } else {
            scf.yield %a : !quantum.qubit<2>
          }
          %known = "quantum.H"(%joined) {test.id = "known"} : (!quantum.qubit<2>) -> !quantum.qubit<2>
          %conflict = scf.if %condition -> (!quantum.qubit<2>) {
            %cast = builtin.unrealized_conversion_cast %known : !quantum.qubit<2> to !quantum.qubit<2>
            scf.yield %cast : !quantum.qubit<2>
          } else {
            scf.yield %known : !quantum.qubit<2>
          }
          %out = "quantum.H"(%conflict) {test.id = "out"} : (!quantum.qubit<2>) -> !quantum.qubit<2>
          return
        }
      }
    )mlir");
    REQUIRE(fixture.ranges(fixture.value("a")).isKnown());
    CHECK(
        fixture.ranges(fixture.value("known"))
        == fixture.ranges(fixture.value("a")));
    CHECK(fixture.ranges(fixture.operation("out")->getOperand(0)).isUnknown());
    CHECK(fixture.ranges(fixture.value("out")).isUnknown());
}

TEST_CASE(
    "Register mapping calls compose nested summaries with multi-origin actuals")
{
    RegisterMappingAnalysisFixture fixture(R"mlir(
      module {
        "quantum.gate"() <{sym_name = "outer", function_type = (f64, !quantum.qubit<3>) -> !quantum.qubit<3>}> ({
        ^bb0(%angle: f64, %q: !quantum.qubit<3>):
          %r = "quantum.call"(%q) <{callee = @inner}> : (!quantum.qubit<3>) -> !quantum.qubit<3>
          %out = "quantum.Rz"(%r, %angle) {test.id = "outer.body"} : (!quantum.qubit<3>, f64) -> !quantum.qubit<3>
          "quantum.return"(%out) : (!quantum.qubit<3>) -> ()
        }) : () -> ()
        func.func @test(%angle: f64) {
          %a = "quantum.alloc"() {test.id = "a"} : () -> !quantum.qubit<4>
          %b = "quantum.alloc"() {test.id = "b"} : () -> !quantum.qubit<2>
          %a0, %a1, %a2, %a3 = "quantum.split"(%a) : (!quantum.qubit<4>) -> (!quantum.qubit<1>, !quantum.qubit<1>, !quantum.qubit<1>, !quantum.qubit<1>)
          %b0, %b1 = "quantum.split"(%b) : (!quantum.qubit<2>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
          %m = "quantum.merge"(%a3, %b1, %a0) : (!quantum.qubit<1>, !quantum.qubit<1>, !quantum.qubit<1>) -> !quantum.qubit<3>
          %n = "quantum.merge"(%a1, %a2, %b0) : (!quantum.qubit<1>, !quantum.qubit<1>, !quantum.qubit<1>) -> !quantum.qubit<3>
          %r = "quantum.call"(%angle, %m) <{callee = @outer}> {test.id = "first"} : (f64, !quantum.qubit<3>) -> !quantum.qubit<3>
          %s = "quantum.call"(%angle, %n) <{callee = @outer}> {test.id = "second"} : (f64, !quantum.qubit<3>) -> !quantum.qubit<3>
          return
        }
        "quantum.gate"() <{sym_name = "inner", function_type = (!quantum.qubit<3>) -> !quantum.qubit<3>}> ({
        ^bb0(%q: !quantum.qubit<3>):
          %head, %tail = "quantum.split"(%q) : (!quantum.qubit<3>) -> (!quantum.qubit<1>, !quantum.qubit<2>)
          %out = "quantum.merge"(%tail, %head) : (!quantum.qubit<2>, !quantum.qubit<1>) -> !quantum.qubit<3>
          "quantum.return"(%out) : (!quantum.qubit<3>) -> ()
        }) : () -> ()
      }
    )mlir");
    auto a = fixture.value("a"), b = fixture.value("b");
    fixture.expectLanes(
        fixture.value("first"),
        {
            {b, 1},
            {a, 0},
            {a, 3}
    });
    fixture.expectLanes(
        fixture.value("second"),
        {
            {a, 2},
            {b, 0},
            {a, 1}
    });
    auto formal = fixture.operation("outer.body")
                      ->getParentRegion()
                      ->front()
                      .getArgument(1);
    fixture.expectLanes(
        fixture.value("outer.body"),
        {
            {formal, 1},
            {formal, 2},
            {formal, 0}
    });
}

TEST_CASE("Register mapping calls join live return sites by result")
{
    RegisterMappingAnalysisFixture fixture(R"mlir(
      module {
        func.func @onlyLive(%q: !quantum.qubit<2>) -> !quantum.qubit<2> {
          cf.br ^live
        ^live:
          return %q : !quantum.qubit<2>
        ^dead:
          %local = "quantum.alloc"() : () -> !quantum.qubit<2>
          return %local : !quantum.qubit<2>
        }
        func.func @same(%condition: i1, %q: !quantum.qubit<2>) -> !quantum.qubit<2> {
          cf.cond_br %condition, ^left, ^right
        ^left:
          %h = "quantum.H"(%q) : (!quantum.qubit<2>) -> !quantum.qubit<2>
          return %h : !quantum.qubit<2>
        ^right:
          %z = "quantum.Z"(%q) : (!quantum.qubit<2>) -> !quantum.qubit<2>
          return %z : !quantum.qubit<2>
        }
        func.func @different(%condition: i1, %a: !quantum.qubit<1>, %b: !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>) {
          cf.cond_br %condition, ^left, ^right
        ^left:
          return %a, %b : !quantum.qubit<1>, !quantum.qubit<1>
        ^right:
          return %b, %a : !quantum.qubit<1>, !quantum.qubit<1>
        }
        func.func @test(%condition: i1) {
          %a = "quantum.alloc"() {test.id = "a"} : () -> !quantum.qubit<2>
          %same = func.call @same(%condition, %a) {test.id = "same"} : (i1, !quantum.qubit<2>) -> !quantum.qubit<2>
          %live = func.call @onlyLive(%same) {test.id = "live"} : (!quantum.qubit<2>) -> !quantum.qubit<2>
          %a0, %a1 = "quantum.split"(%live) : (!quantum.qubit<2>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
          %x, %y = func.call @different(%condition, %a0, %a1) {test.id = "different"} : (i1, !quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
          return
        }
      }
    )mlir");
    auto a = fixture.value("a");
    fixture.expectLanes(
        fixture.value("same"),
        {
            {a, 0},
            {a, 1}
    });
    CHECK(
        fixture.ranges(fixture.value("live"))
        == fixture.ranges(fixture.value("same")));
    CHECK(fixture.ranges(fixture.value("different")).isUnknown());
    CHECK(fixture.ranges(fixture.value("different", 1)).isUnknown());
}

TEST_CASE(
    "Register mapping calls isolate opaque arguments and reject escaping "
    "allocations")
{
    RegisterMappingAnalysisFixture fixture(R"mlir(
      module {
        func.func private @opaque(!quantum.qubit<1>) -> !quantum.qubit<1>
        func.func @fresh() -> !quantum.qubit<1> {
          %q = "quantum.alloc"() : () -> !quantum.qubit<1>
          return %q : !quantum.qubit<1>
        }
        "quantum.gate"() <{sym_name = "pair", function_type = (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)}> ({
        ^bb0(%a: !quantum.qubit<1>, %b: !quantum.qubit<1>):
          "quantum.return"(%a, %b) {test.id = "pair.return"} : (!quantum.qubit<1>, !quantum.qubit<1>) -> ()
        }) : () -> ()
        func.func @test() {
          %a = "quantum.alloc"() {test.id = "a"} : () -> !quantum.qubit<1>
          %b = "quantum.alloc"() : () -> !quantum.qubit<1>
          %opaque = func.call @opaque(%b) {test.id = "opaque"} : (!quantum.qubit<1>) -> !quantum.qubit<1>
          %x, %y = "quantum.call"(%a, %opaque) <{callee = @pair}> {test.id = "pair"} : (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
          %fresh = func.call @fresh() {test.id = "fresh"} : () -> !quantum.qubit<1>
          return
        }
      }
    )mlir");
    fixture.expectLanes(
        fixture.value("pair"),
        {
            {fixture.value("a"), 0}
    });
    CHECK(fixture.ranges(fixture.value("opaque")).isUnknown());
    CHECK(fixture.ranges(fixture.value("pair", 1)).isUnknown());
    CHECK(fixture.ranges(fixture.value("fresh")).isUnknown());
    auto formal = fixture.operation("pair.return")->getOperand(1);
    fixture.expectLanes(
        formal,
        {
            {formal, 0}
    });
}

TEST_CASE(
    "Register mapping calls conservatively handle direct and mutual recursion")
{
    RegisterMappingAnalysisFixture fixture(R"mlir(
      module {
        "quantum.gate"() <{sym_name = "self", function_type = (!quantum.qubit<1>) -> !quantum.qubit<1>}> ({
        ^bb0(%q: !quantum.qubit<1>):
          %r = "quantum.call"(%q) <{callee = @self}> : (!quantum.qubit<1>) -> !quantum.qubit<1>
          "quantum.return"(%r) : (!quantum.qubit<1>) -> ()
        }) : () -> ()
        "quantum.gate"() <{sym_name = "first", function_type = (!quantum.qubit<1>) -> !quantum.qubit<1>}> ({
        ^bb0(%q: !quantum.qubit<1>):
          %r = "quantum.call"(%q) <{callee = @second}> : (!quantum.qubit<1>) -> !quantum.qubit<1>
          "quantum.return"(%r) : (!quantum.qubit<1>) -> ()
        }) : () -> ()
        "quantum.gate"() <{sym_name = "second", function_type = (!quantum.qubit<1>) -> !quantum.qubit<1>}> ({
        ^bb0(%q: !quantum.qubit<1>):
          %r = "quantum.call"(%q) <{callee = @first}> : (!quantum.qubit<1>) -> !quantum.qubit<1>
          "quantum.return"(%r) : (!quantum.qubit<1>) -> ()
        }) : () -> ()
        func.func @test() {
          %a = "quantum.alloc"() : () -> !quantum.qubit<1>
          %b = "quantum.alloc"() : () -> !quantum.qubit<1>
          %self = "quantum.call"(%a) <{callee = @self}> {test.id = "self"} : (!quantum.qubit<1>) -> !quantum.qubit<1>
          %mutual = "quantum.call"(%b) <{callee = @first}> {test.id = "mutual"} : (!quantum.qubit<1>) -> !quantum.qubit<1>
          return
        }
      }
    )mlir");
    CHECK(fixture.ranges(fixture.value("self")).isUnknown());
    CHECK(fixture.ranges(fixture.value("mutual")).isUnknown());
}

TEST_CASE("Register mapping analysis seeds formals when rooted at a callable")
{
    RegisterMappingAnalysisFixture fixture(
        R"mlir(
      module {
        func.func @root(%q: !quantum.qubit<2>, %angle: f64) -> !quantum.qubit<2> {
          %r = "quantum.Rz"(%q, %angle) {test.id = "r"} : (!quantum.qubit<2>, f64) -> !quantum.qubit<2>
          return %r : !quantum.qubit<2>
        }
      }
    )mlir",
        "root");
    auto formal = fixture.operation("r")->getOperand(0);
    fixture.expectLanes(
        formal,
        {
            {formal, 0},
            {formal, 1}
    });
    fixture.expectLanes(
        fixture.value("r"),
        {
            {formal, 0},
            {formal, 1}
    });
}

TEST_CASE("Register mapping calls outside the analysis root remain unknown")
{
    RegisterMappingAnalysisFixture fixture(
        R"mlir(
      module {
        func.func @identity(%q: !quantum.qubit<2>) -> !quantum.qubit<2> {
          return %q : !quantum.qubit<2>
        }
        func.func @root(%q: !quantum.qubit<2>) -> !quantum.qubit<2> {
          %r = func.call @identity(%q) {test.id = "call"} : (!quantum.qubit<2>) -> !quantum.qubit<2>
          return %r : !quantum.qubit<2>
        }
      }
    )mlir",
        "root");
    auto formal = fixture.operation("call")->getOperand(0);
    fixture.expectLanes(
        formal,
        {
            {formal, 0},
            {formal, 1}
    });
    CHECK(fixture.ranges(fixture.value("call")).isUnknown());
}
