//===- AffinePhaseAnalysisTest.cpp - Circuit coverage tests
//----------------===//

#include "quantum-mlir/Dialect/Quantum/Analysis/AffinePhaseAnalysis.h"

#include "GF2TestOracle.h"
#include "quantum-mlir/Dialect/Quantum/IR/QuantumOps.h"

#include <doctest/doctest.h>
#include <llvm/Support/MemoryBuffer.h>
#include <llvm/Support/raw_ostream.h>
#include <mlir/Dialect/Arith/IR/Arith.h>
#include <mlir/Dialect/SCF/IR/SCF.h>
#include <mlir/IR/Verifier.h>
#include <mlir/Parser/Parser.h>
#include <set>
#include <string>

namespace {

using mlir::quantum::AffinePhaseAnalysis;
using mlir::quantum::AffinePhaseCoverage;
using mlir::quantum::AffinePhaseCoverageResult;
using mlir::quantum::AffineLaneTuple;
using mlir::quantum::AffineLaneTransferResult;
using mlir::quantum::AffineQuantumValueState;
using mlir::quantum::gf2::GF2AffineRelation;
using mlir::quantum::gf2::PredicateProof;
using mlir::quantum::provePhasePredicatesEqual;
using mlir::quantum::provePhasePredicatesZero;

template<typename T>
T domainValue(llvm::FailureOr<T> result)
{
    REQUIRE(llvm::succeeded(result));
    return std::move(*result);
}

bool evaluateLane(const mlir::quantum::AffineExprRef &lane, unsigned assignment)
{
    gf2_test::checkBudget({lane->getEnvironment().getNumSymbols()});
    unsigned mask = 0;
    for (size_t bit = 0; bit < lane->getCoefficients().getSize(); ++bit) {
        auto value = lane->getCoefficients().getBit(bit);
        REQUIRE(llvm::succeeded(value));
        if (*value) mask |= 1u << bit;
    }
    return gf2_test::evaluate(mask, lane->getConstant(), assignment);
}

llvm::SmallVector<AffineQuantumValueState>
transferred(AffineLaneTransferResult result)
{
    REQUIRE(result.status.coverage == AffinePhaseCoverage::Supported);
    return std::move(result.values);
}

std::string print(mlir::Operation* operation)
{
    std::string text;
    llvm::raw_string_ostream stream(text);
    operation->print(stream);
    return text;
}

struct Fixture {
    mlir::MLIRContext context;

    Fixture()
    {
        context.loadDialect<
            mlir::qpu::QPUDialect,
            mlir::quantum::QuantumDialect,
            mlir::arith::ArithDialect,
            mlir::scf::SCFDialect>();
        context.allowUnregisteredDialects();
    }

    mlir::OwningOpRef<mlir::ModuleOp>
    parse(llvm::StringRef source, bool verify = true)
    {
        auto module = mlir::parseSourceString<mlir::ModuleOp>(
            source,
            mlir::ParserConfig(&context, verify));
        REQUIRE(module);
        return module;
    }

    mlir::OwningOpRef<mlir::ModuleOp> circuit(
        llvm::StringRef body,
        llvm::StringRef signature = "() -> ()",
        llvm::StringRef block = "^bb0:",
        bool verify = true)
    {
        return parse(
            ("module { qpu.module @test {\n"
             "\"qpu.circuit\"() <{sym_name = \"test\", function_type = "
             + signature + "}> ({\n" + block + "\n" + body
             + "\n}) : () -> ()\n}}\n")
                .str(),
            verify);
    }
};

mlir::qpu::CircuitOp firstCircuit(mlir::ModuleOp module)
{
    mlir::qpu::CircuitOp result;
    module.walk([&](mlir::qpu::CircuitOp circuit) {
        if (!result) result = circuit;
    });
    REQUIRE(result);
    return result;
}

AffinePhaseCoverageResult check(
    mlir::ModuleOp module,
    mlir::qpu::CircuitOp circuit,
    AffinePhaseCoverage expected)
{
    auto before = print(module);
    AffinePhaseAnalysis analysis(circuit);
    auto result = analysis.analyze();
    CHECK(result.coverage == expected);
    CHECK_FALSE(result.reason.empty());
    CHECK(
        (result.operation == nullptr)
        == (expected == AffinePhaseCoverage::Supported));
    auto repeated = analysis.analyze();
    CHECK(repeated.coverage == result.coverage);
    CHECK(repeated.operation == result.operation);
    CHECK(repeated.reason == result.reason);
    CHECK(print(module) == before);
    return result;
}

template<typename Callback>
void existingFixture(
    Fixture &fixture,
    llvm::StringRef filename,
    Callback callback)
{
    auto path = std::string(QUANTUM_MLIR_TEST_SOURCE_DIR)
                + "/Dialect/Quantum/Transforms/" + filename.str();
    auto buffer = llvm::MemoryBuffer::getFile(path);
    REQUIRE(bool(buffer));
    auto remaining = (*buffer)->getBuffer();
    while (!remaining.empty()) {
        auto [source, tail] = remaining.split("// -----");
        if (!source.trim().empty()) {
            auto module = fixture.parse(source);
            module->walk([&](mlir::qpu::CircuitOp circuit) {
                callback(*module, circuit);
            });
        }
        remaining = tail;
    }
}

} // namespace

TEST_CASE("Affine phase analysis reuses straight-line and allocation fixtures")
{
    Fixture fixture;
    size_t supported = 0;
    size_t swaps = 0;
    existingFixture(
        fixture,
        "phase-polynomial.mlir",
        [&](auto module, auto circuit) {
            if (circuit.getSymName() == "swap_rz") {
                auto result =
                    check(module, circuit, AffinePhaseCoverage::Ineligible);
                CHECK(mlir::isa<mlir::quantum::SWAPOp>(result.operation));
                ++swaps;
            } else {
                check(module, circuit, AffinePhaseCoverage::Supported);
                ++supported;
            }
        });
    existingFixture(
        fixture,
        "phase-polynomial-allocation.mlir",
        [&](auto module, auto circuit) {
            check(module, circuit, AffinePhaseCoverage::Supported);
            ++supported;
        });
    CHECK(supported == 6);
    CHECK(swaps == 1);
}

TEST_CASE(
    "Affine phase analysis accepts register gates scalar angles and quantum "
    "boundaries")
{
    Fixture fixture;
    auto module = fixture.circuit(
        R"(
      %sum = arith.addf %angle, %angle : f64
      %a = "quantum.X"(%q) : (!quantum.qubit<2>) -> !quantum.qubit<2>
      %b = "quantum.H"(%r) : (!quantum.qubit<2>) -> !quantum.qubit<2>
      %c, %d = "quantum.CNOT"(%a, %b) : (!quantum.qubit<2>, !quantum.qubit<2>) -> (!quantum.qubit<2>, !quantum.qubit<2>)
      %e = "quantum.T"(%c) : (!quantum.qubit<2>) -> !quantum.qubit<2>
      %f = "quantum.Tdg"(%e) : (!quantum.qubit<2>) -> !quantum.qubit<2>
      %g = "quantum.S"(%f) : (!quantum.qubit<2>) -> !quantum.qubit<2>
      %h = "quantum.Rz"(%g, %sum) : (!quantum.qubit<2>, f64) -> !quantum.qubit<2>
      "quantum.deallocate"(%d) : (!quantum.qubit<2>) -> ()
      "qpu.return"(%h, %sum) : (!quantum.qubit<2>, f64) -> ()
    )",
        "(!quantum.qubit<2>, !quantum.qubit<2>, f64) -> (!quantum.qubit<2>, "
        "f64)",
        "^bb0(%q: !quantum.qubit<2>, %r: !quantum.qubit<2>, %angle: f64):");
    check(*module, firstCircuit(*module), AffinePhaseCoverage::Supported);
}

TEST_CASE("Affine phase analysis checks split merge and operand result widths")
{
    Fixture fixture;
    auto module = fixture.circuit(R"(
      %q = "quantum.alloc"() : () -> !quantum.qubit<3>
      %a, %b = "quantum.split"(%q) : (!quantum.qubit<3>) -> (!quantum.qubit<1>, !quantum.qubit<2>)
      %r = "quantum.merge"(%b, %a) : (!quantum.qubit<2>, !quantum.qubit<1>) -> !quantum.qubit<3>
      "quantum.deallocate"(%r) : (!quantum.qubit<3>) -> ()
      "qpu.return"() : () -> ()
    )");
    auto circuit = firstCircuit(*module);
    check(*module, circuit, AffinePhaseCoverage::Supported);
    auto split =
        *circuit.getBody().front().getOps<mlir::quantum::SplitOp>().begin();
    auto original = split->getResult(0).getType();
    split->getResult(0).setType(
        mlir::quantum::QubitType::get(&fixture.context, 2));
    CHECK(mlir::failed(mlir::verify(split)));
    split->getResult(0).setType(original);
    auto merge =
        *circuit.getBody().front().getOps<mlir::quantum::MergeOp>().begin();
    merge->getResult(0).setType(original);
    CHECK(mlir::failed(mlir::verify(merge)));
}

TEST_CASE(
    "Affine phase analysis rejects unsupported primitives effects and quantum "
    "casts")
{
    Fixture fixture;
    for (llvm::StringRef name : {"Y", "Z", "reset", "Sdg", "id"}) {
        auto body = ("%q = \"quantum.alloc\"() : () -> !quantum.qubit<1>\n"
                     "%r = \"quantum." + name + "\"(%q) : (!quantum.qubit<1>) -> !quantum.qubit<1>\n"
                     "\"quantum.deallocate\"(%r) : (!quantum.qubit<1>) -> ()\n"
                     "\"qpu.return\"() : () -> ()").str();
        auto module = fixture.circuit(body);
        auto result = check(
            *module,
            firstCircuit(*module),
            AffinePhaseCoverage::Ineligible);
        CHECK(
            result.operation->getName().getStringRef()
            == ("quantum." + name).str());
    }
    for (llvm::StringRef body :
         {"\"test.unknown_effect\"() : () -> ()\n\"qpu.return\"() : () -> ()",
          "%q = \"quantum.alloc\"() : () -> !quantum.qubit<1>\n%v = "
          "builtin.unrealized_conversion_cast %q : !quantum.qubit<1> to "
          "i64\n\"qpu.return\"() : () -> ()"}) {
        auto module = fixture.circuit(body);
        check(*module, firstCircuit(*module), AffinePhaseCoverage::Ineligible);
    }
}

TEST_CASE("Affine phase analysis defers control flow without flattening bodies")
{
    Fixture fixture;
    size_t deferred = 0;
    existingFixture(
        fixture,
        "phase-polynomial-cflow.mlir",
        [&](auto module, auto circuit) {
            auto result = check(module, circuit, AffinePhaseCoverage::Deferred);
            CHECK(
                mlir::isa<mlir::scf::IfOp, mlir::scf::WhileOp>(
                    result.operation));
            ++deferred;
        });
    CHECK(deferred == 5);
}

TEST_CASE("Affine phase analysis defers unresolved calls and gate definitions")
{
    Fixture fixture;
    auto unresolved = fixture.circuit(
        R"(
      "quantum.call"() <{callee = @missing}> : () -> ()
      "qpu.return"() : () -> ()
    )",
        "() -> ()",
        "^bb0:",
        false);
    auto result = check(
        *unresolved,
        firstCircuit(*unresolved),
        AffinePhaseCoverage::Deferred);
    CHECK(mlir::isa<mlir::quantum::GateCallOp>(result.operation));
    // Defensive malformed-IR case: a circuit is not a symbol table.
    auto definition = fixture.circuit(
        R"(
      "quantum.gate"() <{sym_name = "helper", function_type = () -> ()}> ({
        "quantum.return"() : () -> ()
      }) : () -> ()
      "qpu.return"() : () -> ()
    )",
        "() -> ()",
        "^bb0:",
        false);
    CHECK(
        mlir::isa<mlir::quantum::GateOp>(check(
                                             *definition,
                                             firstCircuit(*definition),
                                             AffinePhaseCoverage::Deferred)
                                             .operation));
}

TEST_CASE(
    "Affine phase analysis does not claim reachable gate body eligibility")
{
    Fixture fixture;
    auto module = fixture.parse(R"(
      module { qpu.module @test {
        "quantum.gate"() <{sym_name = "helper", function_type = () -> ()}> ({
          %q = "quantum.alloc"() : () -> !quantum.qubit<1>
          %r = "quantum.Y"(%q) : (!quantum.qubit<1>) -> !quantum.qubit<1>
          "quantum.deallocate"(%r) : (!quantum.qubit<1>) -> ()
          "quantum.return"() : () -> ()
        }) : () -> ()
        "qpu.circuit"() <{sym_name = "caller", function_type = () -> ()}> ({
          "quantum.call"() <{callee = @helper}> : () -> ()
          "qpu.return"() : () -> ()
        }) : () -> ()
      }}
    )");
    CHECK(
        mlir::isa<mlir::quantum::GateCallOp>(
            check(*module, firstCircuit(*module), AffinePhaseCoverage::Deferred)
                .operation));
}

TEST_CASE("Affine phase analysis rejects unsupported boundary types")
{
    Fixture fixture;
    auto boundary = fixture.circuit(
        "\"qpu.return\"() : () -> ()",
        "(memref<1xf64>) -> ()",
        "^bb0(%arg: memref<1xf64>):");
    check(*boundary, firstCircuit(*boundary), AffinePhaseCoverage::Ineligible);
}

TEST_CASE(
    "Affine phase analysis stops at the first unsupported execution boundary")
{
    Fixture fixture;
    auto module = fixture.circuit(
        R"(
      %q = "quantum.alloc"() : () -> !quantum.qubit<1>
      %r = "quantum.X"(%q) : (!quantum.qubit<1>) -> !quantum.qubit<1>
      scf.if %condition { scf.yield }
      %s = "quantum.Z"(%r) : (!quantum.qubit<1>) -> !quantum.qubit<1>
      "quantum.deallocate"(%s) : (!quantum.qubit<1>) -> ()
      "qpu.return"() : () -> ()
    )",
        "(i1) -> ()",
        "^bb0(%condition: i1):");
    CHECK(
        mlir::isa<mlir::scf::IfOp>(
            check(*module, firstCircuit(*module), AffinePhaseCoverage::Deferred)
                .operation));
}

TEST_CASE(
    "Affine phase execution checks consumption absent from IR verification")
{
    Fixture fixture;
    for (bool duplicate : {false, true}) {
        auto module = fixture.circuit(
            duplicate
                ? "%a, %b = \"quantum.CNOT\"(%q, %q) : (!quantum.qubit<1>, "
                  "!quantum.qubit<1>) -> (!quantum.qubit<1>, "
                  "!quantum.qubit<1>)\n\"qpu.return\"() : () -> ()"
                : "%a = \"quantum.X\"(%q) : (!quantum.qubit<1>) -> "
                  "!quantum.qubit<1>\n\"quantum.deallocate\"(%q) : "
                  "(!quantum.qubit<1>) -> ()\n\"qpu.return\"() : () -> ()",
            "(!quantum.qubit<1>) -> ()",
            "^bb0(%q: !quantum.qubit<1>):");
        auto circuit = firstCircuit(*module);
        REQUIRE(mlir::succeeded(mlir::verify(*module)));
        AffinePhaseAnalysis analysis(circuit);
        auto entry = transferred(
            analysis.query(circuit.getBody().front().getArgument(0)));
        REQUIRE(entry.size() == 1);
        auto* gate = &circuit.getBody().front().front();
        auto result = analysis.query(gate->getResult(0));
        CHECK(result.status.coverage == AffinePhaseCoverage::Ineligible);
        CHECK(result.status.operation == gate);
        CHECK(result.values.empty());
        CHECK_FALSE(analysis.collectPhaseEvents().collection);
    }
}

TEST_CASE("Affine phase analysis keeps nested circuit ownership separate")
{
    // Nested symbol owners are malformed here; analysis must still avoid
    // treating an inner circuit body as part of the outer circuit.
    Fixture fixture;
    auto module = fixture.circuit(
        R"(
      qpu.module @nested {
        "qpu.circuit"() <{sym_name = "inner", function_type = () -> ()}> ({
          %q = "quantum.alloc"() : () -> !quantum.qubit<1>
          %r = "quantum.Y"(%q) : (!quantum.qubit<1>) -> !quantum.qubit<1>
          "quantum.deallocate"(%r) : (!quantum.qubit<1>) -> ()
          "qpu.return"() : () -> ()
        }) : () -> ()
      }
      "qpu.return"() : () -> ()
    )",
        "() -> ()",
        "^bb0:",
        false);
    llvm::SmallVector<mlir::qpu::CircuitOp> circuits;
    module->walk<mlir::WalkOrder::PreOrder>(
        [&](mlir::qpu::CircuitOp circuit) { circuits.push_back(circuit); });
    REQUIRE(circuits.size() == 2);
    CHECK(
        mlir::isa<mlir::qpu::QPUModuleOp>(
            check(*module, circuits[0], AffinePhaseCoverage::Deferred)
                .operation));
    CHECK(
        mlir::isa<mlir::quantum::YOp>(
            check(*module, circuits[1], AffinePhaseCoverage::Ineligible)
                .operation));
}

TEST_CASE("Affine phase execution defers multiblock bodies")
{
    Fixture fixture;
    auto module = fixture.circuit("\"qpu.return\"() : () -> ()");
    auto circuit = firstCircuit(*module);
    circuit.getBody().push_back(new mlir::Block());
    check(*module, circuit, AffinePhaseCoverage::Deferred);
    CHECK(
        AffinePhaseAnalysis(mlir::qpu::CircuitOp()).analyze().coverage
        == AffinePhaseCoverage::Ineligible);
}

TEST_CASE(
    "Affine phase lanes seed scalar and register entries and terminal "
    "bookkeeping")
{
    Fixture fixture;
    auto module = fixture.circuit(
        R"(
      "quantum.deallocate"(%single) : (!quantum.qubit<1>) -> ()
      "qpu.return"(%reg, %theta) : (!quantum.qubit<2>, f64) -> ()
    )",
        "(f64, !quantum.qubit<2>, !quantum.qubit<1>) -> (!quantum.qubit<2>, "
        "f64)",
        "^bb0(%theta: f64, %reg: !quantum.qubit<2>, %single: "
        "!quantum.qubit<1>):");
    auto circuit = firstCircuit(*module);
    auto before = print(*module);
    AffinePhaseAnalysis analysis(circuit);
    auto entries = transferred(analysis.seedEntry());
    REQUIRE(entries.size() == 2);
    CHECK(entries[0].value == circuit.getBody().front().getArgument(1));
    CHECK(entries[1].value == circuit.getBody().front().getArgument(2));
    REQUIRE(entries[0].lanes.size() == 2);
    REQUIRE(entries[1].lanes.size() == 1);
    CHECK(analysis.getEnvironment().getNumSymbols() == 3);
    size_t symbol = 0;
    for (const auto &entry : entries)
        for (const auto &lane : entry.lanes) {
            auto variable = mlir::quantum::gf2::AffineExpr::variable(
                analysis.getEnvironment(),
                symbol++);
            REQUIRE(llvm::succeeded(variable));
            CHECK(*lane == *variable);
        }
    auto repeated = transferred(analysis.seedEntry());
    CHECK(repeated[0].lanes == entries[0].lanes);
    CHECK(repeated[1].lanes == entries[1].lanes);
    auto deallocate = *circuit.getBody()
                           .front()
                           .getOps<mlir::quantum::DeallocateOp>()
                           .begin();
    CHECK(transferred(
              analysis.transferBookkeeping(deallocate, {entries[1].lanes}))
              .empty());
    auto terminator = circuit.getBody().front().getTerminator();
    CHECK(transferred(
              analysis.transferBookkeeping(terminator, {entries[0].lanes}))
              .empty());
    CHECK(analysis.getEnvironment().getNumSymbols() == 3);
    CHECK(print(*module) == before);
    auto classical = fixture.circuit("\"qpu.return\"() : () -> ()");
    AffinePhaseAnalysis classicalAnalysis(firstCircuit(*classical));
    CHECK(transferred(classicalAnalysis.seedEntry()).empty());
    CHECK(classicalAnalysis.getEnvironment().getNumSymbols() == 0);
}

TEST_CASE(
    "Affine phase lanes reuse allocation fixture origins and independent "
    "circuit scopes")
{
    Fixture fixture;
    llvm::SmallVector<mlir::quantum::AffineExprRef> saved;
    size_t circuits = 0;
    existingFixture(
        fixture,
        "phase-polynomial-allocation.mlir",
        [&](auto module, auto circuit) {
            auto before = print(module);
            AffinePhaseAnalysis analysis(circuit);
            CHECK(transferred(analysis.seedEntry()).empty());
            llvm::DenseMap<mlir::Value, AffineLaneTuple> lanes;
            size_t nextSymbol = 0;
            for (mlir::Operation &operation : circuit.getBody().front()) {
                if (mlir::isa<mlir::quantum::AllocOp>(operation)) {
                    auto values = transferred(
                        analysis.transferBookkeeping(&operation, {}));
                    REQUIRE(values.size() == 1);
                    CHECK(values[0].value == operation.getResult(0));
                    for (const auto &lane : values[0].lanes) {
                        auto expected =
                            mlir::quantum::gf2::AffineExpr::variable(
                                analysis.getEnvironment(),
                                nextSymbol++);
                        REQUIRE(llvm::succeeded(expected));
                        CHECK(*lane == *expected);
                    }
                    auto repeated = transferred(
                        analysis.transferBookkeeping(&operation, {}));
                    CHECK(repeated[0].lanes == values[0].lanes);
                    lanes.try_emplace(values[0].value, values[0].lanes);
                    if (saved.size() == circuits)
                        saved.push_back(values[0].lanes.front());
                } else if (mlir::isa<mlir::quantum::SplitOp>(operation)) {
                    auto incoming = lanes.lookup(operation.getOperand(0));
                    auto symbols = analysis.getEnvironment().getNumSymbols();
                    auto values = transferred(
                        analysis.transferBookkeeping(&operation, {incoming}));
                    REQUIRE(values.size() == 2);
                    CHECK(values[0].lanes == AffineLaneTuple{incoming[0]});
                    CHECK(values[1].lanes == AffineLaneTuple{incoming[1]});
                    CHECK(values[0].value == operation.getResult(0));
                    CHECK(values[1].value == operation.getResult(1));
                    CHECK(analysis.getEnvironment().getNumSymbols() == symbols);
                }
                // Rz transfers/events are not implemented or presumed here.
            }
            CHECK(analysis.getEnvironment().getNumSymbols() == 3);
            auto first = saved.back();
            CHECK_FALSE(first->getConstant());
            auto high = first->getCoefficient(2);
            REQUIRE(llvm::succeeded(high));
            CHECK_FALSE(*high);
            CHECK(print(module) == before);
            ++circuits;
        });
    REQUIRE(saved.size() == 2);
    CHECK(circuits == 2);
    CHECK(saved[0] != saved[1]);
    CHECK_FALSE(*saved[0] == *saved[1]);
    CHECK(saved[0]->getCoefficients() == saved[1]->getCoefficients());
}

TEST_CASE(
    "Affine phase lanes preserve nested unequal splits and ordered merges")
{
    Fixture fixture;
    auto module = fixture.circuit(R"(
      %r = "quantum.alloc"() : () -> !quantum.qubit<6>
      %a, %bc = "quantum.split"(%r) : (!quantum.qubit<6>) -> (!quantum.qubit<1>, !quantum.qubit<5>)
      %b, %c = "quantum.split"(%bc) : (!quantum.qubit<5>) -> (!quantum.qubit<2>, !quantum.qubit<3>)
      %cb = "quantum.merge"(%c, %b) : (!quantum.qubit<3>, !quantum.qubit<2>) -> !quantum.qubit<5>
      %ca = "quantum.merge"(%cb, %a) : (!quantum.qubit<5>, !quantum.qubit<1>) -> !quantum.qubit<6>
      %d, %e, %f = "quantum.split"(%ca) : (!quantum.qubit<6>) -> (!quantum.qubit<3>, !quantum.qubit<2>, !quantum.qubit<1>)
      %back = "quantum.merge"(%f, %e, %d) : (!quantum.qubit<1>, !quantum.qubit<2>, !quantum.qubit<3>) -> !quantum.qubit<6>
      "quantum.deallocate"(%back) : (!quantum.qubit<6>) -> ()
      "qpu.return"() : () -> ()
    )");
    auto circuit = firstCircuit(*module);
    auto before = print(*module);
    AffinePhaseAnalysis analysis(circuit);
    llvm::DenseMap<mlir::Value, AffineLaneTuple> states;
    AffineLaneTuple original;
    for (mlir::Operation &operation : circuit.getBody().front()) {
        llvm::SmallVector<AffineLaneTuple> operands;
        for (mlir::Value value : operation.getOperands()) {
            REQUIRE(states.contains(value));
            operands.push_back(states.lookup(value));
        }
        auto values =
            transferred(analysis.transferBookkeeping(&operation, operands));
        for (auto &value : values) states.try_emplace(value.value, value.lanes);
        if (mlir::isa<mlir::quantum::AllocOp>(operation))
            original = values[0].lanes;
        if (operation.getNumResults() == 1
            && mlir::isa<mlir::quantum::MergeOp>(operation)) {
            auto actual = values[0].lanes;
            if (actual.size() == 5)
                CHECK(
                    actual
                    == AffineLaneTuple{
                        original[3],
                        original[4],
                        original[5],
                        original[1],
                        original[2]});
            else if (
                operation.getNextNode()
                && mlir::isa<mlir::quantum::SplitOp>(operation.getNextNode()))
                CHECK(
                    actual
                    == AffineLaneTuple{
                        original[3],
                        original[4],
                        original[5],
                        original[1],
                        original[2],
                        original[0]});
            else
                CHECK(actual == original);
        }
        CHECK(analysis.getEnvironment().getNumSymbols() == 6);
    }
    CHECK(print(*module) == before);
}

TEST_CASE(
    "Affine phase lanes reject invalid tuple dimensions scopes and foreign "
    "operations atomically")
{
    Fixture fixture;
    auto module = fixture.circuit(
        R"(
      %a, %b = "quantum.split"(%q) : (!quantum.qubit<3>) -> (!quantum.qubit<1>, !quantum.qubit<2>)
      %r = "quantum.merge"(%a, %b) : (!quantum.qubit<1>, !quantum.qubit<2>) -> !quantum.qubit<3>
      "quantum.deallocate"(%r) : (!quantum.qubit<3>) -> ()
      "qpu.return"() : () -> ()
    )",
        "(!quantum.qubit<3>) -> ()",
        "^bb0(%q: !quantum.qubit<3>):");
    auto circuit = firstCircuit(*module);
    AffinePhaseAnalysis analysis(circuit);
    AffinePhaseAnalysis other(circuit);
    auto lanes = transferred(analysis.seedEntry())[0].lanes;
    auto foreign = transferred(other.seedEntry())[0].lanes;
    auto split =
        *circuit.getBody().front().getOps<mlir::quantum::SplitOp>().begin();
    auto invalid = [&](mlir::Operation* operation,
                       llvm::ArrayRef<AffineLaneTuple> operands) {
        auto before = print(*module);
        auto result = analysis.transferBookkeeping(operation, operands);
        CHECK(result.status.coverage == AffinePhaseCoverage::Ineligible);
        CHECK(result.values.empty());
        CHECK(analysis.getEnvironment().getNumSymbols() == 3);
        CHECK(print(*module) == before);
    };
    invalid(split, {});
    invalid(split, {lanes, lanes});
    invalid(split, {AffineLaneTuple{lanes[0]}});
    auto nullLane = lanes;
    nullLane[1].reset();
    invalid(split, {nullLane});
    invalid(split, {foreign});
    auto parts = transferred(analysis.transferBookkeeping(split, {lanes}));
    REQUIRE(parts.size() == 2);
    auto merge =
        *circuit.getBody().front().getOps<mlir::quantum::MergeOp>().begin();
    invalid(merge, {parts[0].lanes});
    invalid(merge, {parts[0].lanes, parts[0].lanes});
    invalid(merge, {parts[0].lanes, foreign});
    auto anotherModule = fixture.circuit("\"qpu.return\"() : () -> ()");
    invalid(firstCircuit(*anotherModule).getBody().front().getTerminator(), {});
    invalid(nullptr, {});
    auto result = transferred(
        analysis.transferBookkeeping(merge, {parts[0].lanes, parts[1].lanes}));
    CHECK(result[0].lanes == lanes);
    CHECK(transferred(analysis.seedEntry())[0].lanes == lanes);
}

TEST_CASE(
    "Affine phase lanes seed and transfer independently of unrelated "
    "operations")
{
    Fixture fixture;
    for (bool controlFlow : {false, true}) {
        auto body =
            controlFlow
                ? "scf.if %condition { scf.yield }\n\"quantum.deallocate\"(%q) "
                  ": (!quantum.qubit<1>) -> ()\n\"qpu.return\"() : () -> ()"
                : "%r = \"quantum.Z\"(%q) : (!quantum.qubit<1>) -> "
                  "!quantum.qubit<1>\n\"quantum.deallocate\"(%r) : "
                  "(!quantum.qubit<1>) -> ()\n\"qpu.return\"() : () -> ()";
        auto module = fixture.circuit(
            body,
            "(!quantum.qubit<1>, i1) -> ()",
            "^bb0(%q: !quantum.qubit<1>, %condition: i1):");
        auto circuit = firstCircuit(*module);
        auto before = print(*module);
        AffinePhaseAnalysis analysis(circuit);
        auto entries = transferred(analysis.seedEntry());
        REQUIRE(entries.size() == 1);
        auto terminal = analysis.transferBookkeeping(
            circuit.getBody().front().getTerminator(),
            {});
        CHECK(terminal.status.coverage == AffinePhaseCoverage::Supported);
        CHECK(terminal.values.empty());
        CHECK(analysis.getEnvironment().getNumSymbols() == 1);
        CHECK(
            analysis.analyze().coverage
            == (controlFlow ? AffinePhaseCoverage::Deferred
                            : AffinePhaseCoverage::Ineligible));
        CHECK(print(*module) == before);
    }
    auto module = fixture.circuit(
        R"(
      %r = "quantum.X"(%q) : (!quantum.qubit<1>) -> !quantum.qubit<1>
      "quantum.deallocate"(%r) : (!quantum.qubit<1>) -> ()
      "qpu.return"() : () -> ()
    )",
        "(!quantum.qubit<1>) -> ()",
        "^bb0(%q: !quantum.qubit<1>):");
    auto circuit = firstCircuit(*module);
    AffinePhaseAnalysis analysis(circuit);
    auto entries = transferred(analysis.seedEntry());
    auto gate = *circuit.getBody().front().getOps<mlir::quantum::XOp>().begin();
    auto deferred = analysis.transferBookkeeping(gate, {entries[0].lanes});
    CHECK(deferred.status.coverage == AffinePhaseCoverage::Deferred);
    CHECK(deferred.values.empty());
    CHECK(analysis.getEnvironment().getNumSymbols() == 1);
}

TEST_CASE(
    "Affine phase lanes reject changing seeded widths without replacing old "
    "predicates")
{
    Fixture fixture;
    auto module = fixture.circuit(R"(
      %q = "quantum.alloc"() : () -> !quantum.qubit<1>
      "quantum.deallocate"(%q) : (!quantum.qubit<1>) -> ()
      "qpu.return"() : () -> ()
    )");
    auto circuit = firstCircuit(*module);
    auto alloc =
        *circuit.getBody().front().getOps<mlir::quantum::AllocOp>().begin();
    AffinePhaseAnalysis analysis(circuit);
    auto old = transferred(analysis.transferBookkeeping(alloc, {}))[0].lanes;
    alloc->getResult(0).setType(
        mlir::quantum::QubitType::get(&fixture.context, 2));
    auto invalid = analysis.transferBookkeeping(alloc, {});
    CHECK(invalid.status.coverage == AffinePhaseCoverage::Ineligible);
    CHECK(invalid.values.empty());
    CHECK(analysis.getEnvironment().getNumSymbols() == 1);
    CHECK(old[0]->getCoefficients().getSize() == 1);
    alloc->getResult(0).setType(
        mlir::quantum::QubitType::get(&fixture.context, 1));
    CHECK(transferred(analysis.transferBookkeeping(alloc, {}))[0].lanes == old);

    auto entryModule = fixture.circuit(
        R"(
      "quantum.deallocate"(%q) : (!quantum.qubit<1>) -> ()
      "qpu.return"() : () -> ()
    )",
        "(!quantum.qubit<1>) -> ()",
        "^bb0(%q: !quantum.qubit<1>):");
    auto entryCircuit = firstCircuit(*entryModule);
    AffinePhaseAnalysis entryAnalysis(entryCircuit);
    auto entry = transferred(entryAnalysis.seedEntry())[0];
    auto wider = mlir::quantum::QubitType::get(&fixture.context, 2);
    entry.value.setType(wider);
    entryCircuit.setFunctionType(
        mlir::FunctionType::get(&fixture.context, {wider}, {}));
    auto invalidEntry = entryAnalysis.seedEntry();
    CHECK(invalidEntry.status.coverage == AffinePhaseCoverage::Ineligible);
    CHECK(invalidEntry.values.empty());
    CHECK(entryAnalysis.getEnvironment().getNumSymbols() == 1);
    CHECK(entry.lanes[0]->getCoefficients().getSize() == 1);
}

TEST_CASE(
    "Affine phase gate transfers match scalar affine evaluation and "
    "involutions")
{
    Fixture fixture;
    auto module = fixture.circuit(
        R"(
      %x = "quantum.X"(%a) : (!quantum.qubit<1>) -> !quantum.qubit<1>
      %xx = "quantum.X"(%x) : (!quantum.qubit<1>) -> !quantum.qubit<1>
      %c, %t = "quantum.CNOT"(%xx, %b) : (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
      %cc, %tt = "quantum.CNOT"(%c, %t) : (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
      "qpu.return"(%cc, %tt) : (!quantum.qubit<1>, !quantum.qubit<1>) -> ()
    )",
        "(!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, "
        "!quantum.qubit<1>)",
        "^bb0(%a: !quantum.qubit<1>, %b: !quantum.qubit<1>):");
    auto circuit = firstCircuit(*module);
    auto before = print(*module);
    AffinePhaseAnalysis analysis(circuit);
    auto entries = transferred(analysis.seedEntry());
    auto &block = circuit.getBody().front();
    llvm::SmallVector<mlir::quantum::XOp> xs(
        block.getOps<mlir::quantum::XOp>());
    llvm::SmallVector<mlir::quantum::CNOTOp> cnots(
        block.getOps<mlir::quantum::CNOTOp>());
    mlir::quantum::AffinePhaseAnalysisStorage inputs;
    auto expression = [&](unsigned mask) {
        mlir::quantum::gf2::Vector coefficients(2);
        for (size_t bit = 0; bit < 2; ++bit)
            REQUIRE(
                llvm::succeeded(coefficients.setBit(bit, (mask >> bit) & 1)));
        auto value = mlir::quantum::gf2::AffineExpr::fromCoefficients(
            analysis.getEnvironment(),
            coefficients,
            (mask >> 2) & 1);
        REQUIRE(llvm::succeeded(value));
        return inputs.intern(*value);
    };
    for (unsigned p = 0; p < 8; ++p)
        for (unsigned q = 0; q < 8; ++q) {
            auto left = expression(p);
            auto right = expression(q);
            auto x = transferred(
                analysis.transferGate(xs[0], {AffineLaneTuple{left}}));
            auto xx = transferred(analysis.transferGate(xs[1], {x[0].lanes}));
            auto cnot = transferred(analysis.transferGate(
                cnots[0],
                {xx[0].lanes, AffineLaneTuple{right}}));
            REQUIRE(cnot.size() == 2);
            CHECK(cnot[0].value == cnots[0]->getResult(0));
            CHECK(cnot[1].value == cnots[0]->getResult(1));
            CHECK(cnot[0].lanes == xx[0].lanes);
            auto twice = transferred(analysis.transferGate(
                cnots[1],
                {cnot[0].lanes, cnot[1].lanes}));
            CHECK(*xx[0].lanes[0] == *left);
            CHECK(*twice[1].lanes[0] == *right);
            for (unsigned assignment = 0; assignment < 4; ++assignment) {
                bool a = gf2_test::evaluate(p & 3, (p >> 2) & 1, assignment);
                bool b = gf2_test::evaluate(q & 3, (q >> 2) & 1, assignment);
                CHECK(evaluateLane(x[0].lanes[0], assignment) == !a);
                CHECK(evaluateLane(xx[0].lanes[0], assignment) == a);
                CHECK(evaluateLane(cnot[0].lanes[0], assignment) == a);
                CHECK(evaluateLane(cnot[1].lanes[0], assignment) == (a != b));
                CHECK(evaluateLane(twice[1].lanes[0], assignment) == b);
            }
        }
    // A shared predicate across distinct operand SSA values cancels to zero.
    auto shared = entries[0].lanes;
    auto equalInputs =
        transferred(analysis.transferGate(cnots[0], {shared, shared}));
    auto zero = equalInputs[1].lanes;
    auto one = transferred(analysis.transferGate(xs[0], {zero}));
    auto zeroAgain = transferred(analysis.transferGate(xs[1], {one[0].lanes}));
    CHECK(zeroAgain[0].lanes == zero);
    CHECK(one[0].lanes[0]->getConstant());
    CHECK(one[0].lanes[0]->getCoefficients().getSize() == 0);
    CHECK(analysis.getEnvironment().getNumSymbols() == 2);
    CHECK(print(*module) == before);
}

TEST_CASE(
    "Affine phase gate transfers restore register order after two CNOT "
    "exchanges")
{
    Fixture fixture;
    auto module = fixture.circuit(
        R"(
      %a0, %b0 = "quantum.CNOT"(%a, %b) : (!quantum.qubit<2>, !quantum.qubit<2>) -> (!quantum.qubit<2>, !quantum.qubit<2>)
      %b1, %a1 = "quantum.CNOT"(%b0, %a0) : (!quantum.qubit<2>, !quantum.qubit<2>) -> (!quantum.qubit<2>, !quantum.qubit<2>)
      %a2, %b2 = "quantum.CNOT"(%a1, %b1) : (!quantum.qubit<2>, !quantum.qubit<2>) -> (!quantum.qubit<2>, !quantum.qubit<2>)
      %a3, %b3 = "quantum.CNOT"(%a2, %b2) : (!quantum.qubit<2>, !quantum.qubit<2>) -> (!quantum.qubit<2>, !quantum.qubit<2>)
      %b4, %a4 = "quantum.CNOT"(%b3, %a3) : (!quantum.qubit<2>, !quantum.qubit<2>) -> (!quantum.qubit<2>, !quantum.qubit<2>)
      %a5, %b5 = "quantum.CNOT"(%a4, %b4) : (!quantum.qubit<2>, !quantum.qubit<2>) -> (!quantum.qubit<2>, !quantum.qubit<2>)
      "qpu.return"(%a5, %b5) : (!quantum.qubit<2>, !quantum.qubit<2>) -> ()
    )",
        "(!quantum.qubit<2>, !quantum.qubit<2>) -> (!quantum.qubit<2>, "
        "!quantum.qubit<2>)",
        "^bb0(%a: !quantum.qubit<2>, %b: !quantum.qubit<2>):");
    auto circuit = firstCircuit(*module);
    AffinePhaseAnalysis analysis(circuit);
    auto initial = transferred(analysis.seedEntry());
    llvm::DenseMap<mlir::Value, AffineLaneTuple> states;
    for (const auto &entry : initial)
        states.try_emplace(entry.value, entry.lanes);
    size_t index = 0;
    for (auto op : circuit.getBody().front().getOps<mlir::quantum::CNOTOp>()) {
        auto control = states.lookup(op->getOperand(0));
        auto target = states.lookup(op->getOperand(1));
        auto values = transferred(analysis.transferGate(op, {control, target}));
        REQUIRE(values.size() == 2);
        CHECK(values[0].lanes == control);
        for (const auto &value : values)
            states.try_emplace(value.value, value.lanes);
        if (index == 2 || index == 5) {
            CHECK(values[0].lanes == initial[index == 2 ? 1 : 0].lanes);
            CHECK(values[1].lanes == initial[index == 2 ? 0 : 1].lanes);
        }
        ++index;
    }
    CHECK(index == 6);
    CHECK(analysis.getEnvironment().getNumSymbols() == 4);
}

TEST_CASE(
    "Affine phase gate transfers retain independent Hadamard occurrences and "
    "history")
{
    Fixture fixture;
    auto module = fixture.circuit(
        R"(
      %first = "quantum.H"(%q) : (!quantum.qubit<2>) -> !quantum.qubit<2>
      %second = "quantum.H"(%first) : (!quantum.qubit<2>) -> !quantum.qubit<2>
      "qpu.return"(%second) : (!quantum.qubit<2>) -> ()
    )",
        "(!quantum.qubit<2>) -> (!quantum.qubit<2>)",
        "^bb0(%q: !quantum.qubit<2>):");
    auto circuit = firstCircuit(*module);
    auto before = print(*module);
    AffinePhaseAnalysis analysis(circuit);
    auto entry = transferred(analysis.seedEntry())[0].lanes;
    auto history = entry[0];
    auto oldExpression = *history;
    llvm::SmallVector<mlir::quantum::HOp> hs(
        circuit.getBody().front().getOps<mlir::quantum::HOp>());
    auto first = transferred(analysis.transferGate(hs[0], {entry}))[0].lanes;
    auto second = transferred(analysis.transferGate(hs[1], {first}))[0].lanes;
    CHECK(analysis.getEnvironment().getNumSymbols() == 6);
    std::set<unsigned> jointSupport;
    for (unsigned assignment = 0; assignment < 64; ++assignment) {
        unsigned point = 0;
        for (size_t lane = 0; lane < 2; ++lane) {
            point |= unsigned(evaluateLane(entry[lane], assignment)) << lane;
            point |= unsigned(evaluateLane(first[lane], assignment))
                     << (2 + lane);
            point |= unsigned(evaluateLane(second[lane], assignment))
                     << (4 + lane);
        }
        jointSupport.insert(point);
    }
    CHECK(jointSupport == gf2_test::solutions({}, 6));
    CHECK(*history == oldExpression);
    CHECK(history != first[0]);
    CHECK(first[0] != first[1]);
    CHECK(first[0] != second[0]);
    // Discard local value containers and rebuild the input tuple. The owner's
    // freshness records, rather than a recomputable SSA cache, retain H IDs.
    auto saved = second;
    second.clear();
    CHECK(transferred(analysis.transferGate(hs[1], {entry}))[0].lanes == saved);
    CHECK(transferred(analysis.transferGate(hs[0], {entry}))[0].lanes == first);
    CHECK(analysis.getEnvironment().getNumSymbols() == 6);
    AffinePhaseAnalysis other(circuit);
    auto otherEntry = transferred(other.seedEntry())[0].lanes;
    auto otherFirst =
        transferred(other.transferGate(hs[0], {otherEntry}))[0].lanes;
    CHECK(otherFirst != first);
    CHECK_FALSE(otherFirst[0]->getEnvironment() == first[0]->getEnvironment());
    CHECK(otherFirst[0]->getCoefficients() == first[0]->getCoefficients());
    CHECK(print(*module) == before);
}

TEST_CASE(
    "Affine phase gate transfers reuse four existing parity and H fixtures")
{
    Fixture fixture;
    size_t circuits = 0;
    existingFixture(
        fixture,
        "phase-polynomial.mlir",
        [&](auto module, auto circuit) {
            if (circuit.getSymName() == "swap_rz") return;
            auto before = print(module);
            AffinePhaseAnalysis analysis(circuit);
            llvm::DenseMap<mlir::Value, AffineLaneTuple> states;
            llvm::SmallVector<AffineLaneTuple> phaseInputs;
            // Test-only topological adapter. Rz support is forwarded here
            // solely to reuse existing IR; no production diagonal transfer or
            // collector is introduced before its planned milestone steps.
            for (mlir::Operation &op : circuit.getBody().front()) {
                llvm::SmallVector<AffineLaneTuple> operands;
                for (mlir::Value value : op.getOperands())
                    if (mlir::isa<mlir::quantum::QubitType>(value.getType())) {
                        REQUIRE(states.contains(value));
                        operands.push_back(states.lookup(value));
                    }
                if (mlir::isa<mlir::quantum::RzOp>(op)) {
                    phaseInputs.push_back(operands[0]);
                    states.try_emplace(op.getResult(0), operands[0]);
                    continue;
                }
                auto values =
                    mlir::isa<
                        mlir::quantum::XOp,
                        mlir::quantum::CNOTOp,
                        mlir::quantum::HOp>(op)
                        ? transferred(analysis.transferGate(&op, operands))
                        : transferred(
                              analysis.transferBookkeeping(&op, operands));
                for (const auto &value : values)
                    states.try_emplace(value.value, value.lanes);
            }
            if (circuit.getSymName() == "rz_diff_wires_cancelling") {
                REQUIRE(phaseInputs.size() == 2);
                CHECK(phaseInputs[0] == phaseInputs[1]);
            } else if (circuit.getSymName() == "merge_rz_diff_h") {
                REQUIRE(phaseInputs.size() == 4);
                CHECK(phaseInputs[0] == phaseInputs[1]);
                CHECK(phaseInputs[2] == phaseInputs[3]);
                CHECK(phaseInputs[0] != phaseInputs[2]);
            } else {
                REQUIRE(phaseInputs.size() == 4);
                CHECK(phaseInputs[0] == phaseInputs[3]);
                CHECK(phaseInputs[0] != phaseInputs[1]);
            }
            CHECK(print(module) == before);
            ++circuits;
        });
    // One legacy fixture has nine independent historical symbols. These checks
    // compare structural references without enumerating a >8-coordinate space;
    // exhaustive scalar/support oracles are confined to the separate tests.
    CHECK(circuits == 4);
}

TEST_CASE(
    "Affine phase gate transfers validate all operands before producing "
    "results or H symbols")
{
    Fixture fixture;
    auto module = fixture.circuit(
        R"(
      %x = "quantum.X"(%a) : (!quantum.qubit<2>) -> !quantum.qubit<2>
      %c, %t = "quantum.CNOT"(%x, %b) : (!quantum.qubit<2>, !quantum.qubit<2>) -> (!quantum.qubit<2>, !quantum.qubit<2>)
      %h = "quantum.H"(%t) : (!quantum.qubit<2>) -> !quantum.qubit<2>
      %r = "quantum.Rz"(%h, %theta) : (!quantum.qubit<2>, f64) -> !quantum.qubit<2>
      "qpu.return"(%c, %r) : (!quantum.qubit<2>, !quantum.qubit<2>) -> ()
    )",
        "(!quantum.qubit<2>, !quantum.qubit<2>, f64) -> (!quantum.qubit<2>, "
        "!quantum.qubit<2>)",
        "^bb0(%a: !quantum.qubit<2>, %b: !quantum.qubit<2>, %theta: f64):");
    auto circuit = firstCircuit(*module);
    auto &block = circuit.getBody().front();
    auto x = *block.getOps<mlir::quantum::XOp>().begin();
    auto cnot = *block.getOps<mlir::quantum::CNOTOp>().begin();
    auto h = *block.getOps<mlir::quantum::HOp>().begin();
    AffinePhaseAnalysis analysis(circuit);
    auto entries = transferred(analysis.seedEntry());
    AffinePhaseAnalysis other(circuit);
    auto foreign = transferred(other.seedEntry())[0].lanes;
    auto invalid = [&](mlir::Operation* op,
                       llvm::ArrayRef<AffineLaneTuple> operands) {
        auto before = print(*module);
        auto result = analysis.transferGate(op, operands);
        CHECK(result.status.coverage == AffinePhaseCoverage::Ineligible);
        CHECK(result.values.empty());
        CHECK(analysis.getEnvironment().getNumSymbols() == 4);
        CHECK(print(*module) == before);
    };
    invalid(x, {});
    invalid(x, {entries[0].lanes, entries[1].lanes});
    invalid(cnot, {entries[0].lanes});
    invalid(cnot, {entries[0].lanes, AffineLaneTuple{entries[1].lanes[0]}});
    auto nullLane = entries[0].lanes;
    nullLane[1].reset();
    invalid(h, {nullLane});
    invalid(h, {foreign});
    auto foreignModule = fixture.circuit("\"qpu.return\"() : () -> ()");
    invalid(firstCircuit(*foreignModule).getBody().front().getTerminator(), {});
    invalid(nullptr, {});
    auto rz = *block.getOps<mlir::quantum::RzOp>().begin();
    auto unsupported = analysis.transferGate(rz, {entries[0].lanes});
    CHECK(unsupported.status.coverage == AffinePhaseCoverage::Deferred);
    CHECK(unsupported.values.empty());
    CHECK(analysis.getEnvironment().getNumSymbols() == 4);
    auto xv = transferred(analysis.transferGate(x, {entries[0].lanes}));
    auto cv = transferred(
        analysis.transferGate(cnot, {xv[0].lanes, entries[1].lanes}));
    auto hv = transferred(analysis.transferGate(h, {cv[1].lanes}));
    CHECK(analysis.getEnvironment().getNumSymbols() == 6);
    CHECK(
        transferred(analysis.transferGate(h, {cv[1].lanes}))[0].lanes
        == hv[0].lanes);
}

TEST_CASE("Affine phase gate transfers ignore unrelated unsupported operations")
{
    Fixture fixture;
    for (bool conditional : {false, true}) {
        auto body =
            conditional
                ? "%h = \"quantum.H\"(%q) : (!quantum.qubit<1>) -> "
                  "!quantum.qubit<1>\nscf.if %condition { scf.yield "
                  "}\n\"quantum.deallocate\"(%h) : (!quantum.qubit<1>) -> "
                  "()\n\"qpu.return\"() : () -> ()"
                : "%h = \"quantum.H\"(%q) : (!quantum.qubit<1>) -> "
                  "!quantum.qubit<1>\n%z = \"quantum.Z\"(%h) : "
                  "(!quantum.qubit<1>) -> "
                  "!quantum.qubit<1>\n\"quantum.deallocate\"(%z) : "
                  "(!quantum.qubit<1>) -> ()\n\"qpu.return\"() : () -> ()";
        auto module = fixture.circuit(
            body,
            "(!quantum.qubit<1>, i1) -> ()",
            "^bb0(%q: !quantum.qubit<1>, %condition: i1):");
        auto circuit = firstCircuit(*module);
        AffinePhaseAnalysis analysis(circuit);
        auto entries = transferred(analysis.seedEntry());
        auto h =
            *circuit.getBody().front().getOps<mlir::quantum::HOp>().begin();
        auto result = transferred(analysis.transferGate(h, {entries[0].lanes}));
        REQUIRE(result.size() == 1);
        CHECK(analysis.getEnvironment().getNumSymbols() == 2);
        CHECK(
            analysis.analyze().coverage
            == (conditional ? AffinePhaseCoverage::Deferred
                            : AffinePhaseCoverage::Ineligible));
    }
}

TEST_CASE(
    "Affine phase gate transfers preserve wide register lanes without "
    "enumeration")
{
    Fixture fixture;
    auto module = fixture.circuit(
        R"(
      %x = "quantum.X"(%q) : (!quantum.qubit<65>) -> !quantum.qubit<65>
      %h = "quantum.H"(%x) : (!quantum.qubit<65>) -> !quantum.qubit<65>
      "qpu.return"(%h) : (!quantum.qubit<65>) -> ()
    )",
        "(!quantum.qubit<65>) -> (!quantum.qubit<65>)",
        "^bb0(%q: !quantum.qubit<65>):");
    auto circuit = firstCircuit(*module);
    AffinePhaseAnalysis analysis(circuit);
    auto initial = transferred(analysis.seedEntry())[0].lanes;
    auto x = *circuit.getBody().front().getOps<mlir::quantum::XOp>().begin();
    auto h = *circuit.getBody().front().getOps<mlir::quantum::HOp>().begin();
    auto complemented =
        transferred(analysis.transferGate(x, {initial}))[0].lanes;
    auto fresh = transferred(analysis.transferGate(h, {complemented}))[0].lanes;
    REQUIRE(fresh.size() == 65);
    for (size_t lane = 0; lane < 65; ++lane) {
        CHECK(complemented[lane]->getConstant());
        CHECK(
            complemented[lane]->getCoefficients()
            == initial[lane]->getCoefficients());
        auto expected = mlir::quantum::gf2::AffineExpr::variable(
            analysis.getEnvironment(),
            65 + lane);
        REQUIRE(llvm::succeeded(expected));
        CHECK(*fresh[lane] == *expected);
        CHECK(fresh[lane] != initial[lane]);
    }
    CHECK(analysis.getEnvironment().getNumSymbols() == 130);
    CHECK(
        transferred(analysis.transferGate(h, {complemented}))[0].lanes
        == fresh);
    CHECK(
        transferred(analysis.transferGate(x, {initial}))[0].lanes
        == complemented);
    CHECK(analysis.getEnvironment().getNumSymbols() == 130);
}

TEST_CASE(
    "Affine phase scheduler publishes sibling tuples and deduplicates shared "
    "dependencies")
{
    Fixture fixture;
    auto module = fixture.circuit(
        R"(
      %q = "quantum.alloc"() : () -> !quantum.qubit<3>
      %a, %b = "quantum.split"(%q) : (!quantum.qubit<3>) -> (!quantum.qubit<1>, !quantum.qubit<2>)
      %r = "quantum.merge"(%a, %b) : (!quantum.qubit<1>, !quantum.qubit<2>) -> !quantum.qubit<3>
      "qpu.return"(%r) : (!quantum.qubit<3>) -> ()
    )",
        "() -> (!quantum.qubit<3>)");
    auto circuit = firstCircuit(*module);
    auto &block = circuit.getBody().front();
    auto split = *block.getOps<mlir::quantum::SplitOp>().begin();
    auto merge = *block.getOps<mlir::quantum::MergeOp>().begin();
    auto alloc = *block.getOps<mlir::quantum::AllocOp>().begin();
    AffinePhaseAnalysis analysis(circuit);
    using mlir::quantum::AffineCacheState;
    CHECK(
        analysis.getCacheState(split->getResult(0))
        == AffineCacheState::NotRequested);
    auto a = transferred(analysis.query(split->getResult(0)));
    REQUIRE(a.size() == 1);
    CHECK(a[0].value == split->getResult(0));
    CHECK(
        analysis.getCacheState(split->getResult(0)) == AffineCacheState::Ready);
    CHECK(
        analysis.getCacheState(split->getResult(1)) == AffineCacheState::Ready);
    auto statistics = analysis.getStatistics();
    CHECK(statistics.visits == 2);
    CHECK(statistics.workItems == 2);
    CHECK(statistics.cacheMisses == 1);
    auto b = transferred(analysis.query(split->getResult(1)));
    CHECK(analysis.getStatistics().visits == statistics.visits);
    CHECK(analysis.getStatistics().cacheHits == 1);
    auto combined = transferred(analysis.query(merge->getResult(0)));
    CHECK(analysis.getStatistics().visits == 3);
    CHECK(analysis.getStatistics().workItems == 3);
    CHECK(analysis.getStatistics().peakCacheSize == 3);
    auto original = transferred(analysis.query(alloc->getResult(0)));
    CHECK(combined[0].lanes == original[0].lanes);
    CHECK(a[0].lanes[0] == original[0].lanes[0]);
    CHECK(
        b[0].lanes
        == AffineLaneTuple{original[0].lanes[1], original[0].lanes[2]});
}

TEST_CASE(
    "Affine phase scheduler reuses all supported straight-line fixtures with "
    "aligned query orders")
{
    Fixture fixture;
    size_t circuits = 0;
    auto run = [&](auto module, auto circuit) {
        if (circuit.getSymName() == "swap_rz") {
            AffinePhaseAnalysis skipped(circuit);
            auto alloc = *circuit.getBody()
                              .front()
                              .template getOps<mlir::quantum::AllocOp>()
                              .begin();
            auto result = transferred(skipped.query(alloc->getResult(0)));
            REQUIRE(result.size() == 1);
            CHECK(skipped.getStatistics().visits == 1);
            CHECK(
                skipped.analyze().coverage == AffinePhaseCoverage::Ineligible);
            CHECK(
                skipped.getCacheState(alloc->getResult(0))
                == mlir::quantum::AffineCacheState::Unsupported);
            return;
        }
        auto before = print(module);
        llvm::SmallVector<mlir::Value> values;
        llvm::SmallVector<mlir::Value> origins;
        for (auto argument : circuit.getBody().front().getArguments())
            if (mlir::isa<mlir::quantum::QubitType>(argument.getType())) {
                values.push_back(argument);
                origins.push_back(argument);
            }
        for (mlir::Operation &op : circuit.getBody().front())
            for (auto value : op.getResults())
                if (mlir::isa<mlir::quantum::QubitType>(value.getType())) {
                    values.push_back(value);
                    if (mlir::isa<mlir::quantum::AllocOp, mlir::quantum::HOp>(
                            op))
                        origins.push_back(value);
                }
        REQUIRE(!values.empty());
        AffinePhaseAnalysis forward(circuit);
        AffinePhaseAnalysis reverse(circuit);
        llvm::DenseMap<mlir::Value, AffineLaneTuple> first;
        llvm::DenseMap<mlir::Value, AffineLaneTuple> second;
        for (auto value : values) {
            auto states = transferred(forward.query(value));
            REQUIRE(states.size() == 1);
            if (auto* producer = value.getDefiningOp())
                for (mlir::Value sibling : producer->getResults())
                    if (mlir::isa<mlir::quantum::QubitType>(sibling.getType()))
                        CHECK(
                            forward.getCacheState(sibling)
                            == mlir::quantum::AffineCacheState::Ready);
            first.try_emplace(value, states[0].lanes);
        }
        for (auto value : llvm::reverse(values)) {
            auto states = transferred(reverse.query(value));
            second.try_emplace(value, states[0].lanes);
        }
        CHECK(
            forward.getEnvironment().getNumSymbols()
            == reverse.getEnvironment().getNumSymbols());
        llvm::SmallVector<size_t> mapping(
            forward.getEnvironment().getNumSymbols());
        // Align independent coordinates by their static entry/alloc/H origins.
        // This is test-side coordinate translation, not scheduler bit access.
        for (auto origin : origins) {
            auto left = first.lookup(origin);
            auto right = second.lookup(origin);
            REQUIRE(left.size() == right.size());
            for (size_t lane = 0; lane < left.size(); ++lane) {
                REQUIRE(left[lane]->getCoefficients().getSize() > 0);
                REQUIRE(right[lane]->getCoefficients().getSize() > 0);
                size_t from = left[lane]->getCoefficients().getSize() - 1;
                size_t to = right[lane]->getCoefficients().getSize() - 1;
                mapping[from] = to;
            }
        }
        for (auto value : values) {
            auto left = first.lookup(value);
            auto right = second.lookup(value);
            REQUIRE(left.size() == right.size());
            for (size_t lane = 0; lane < left.size(); ++lane) {
                auto translated =
                    left[lane]->translate(reverse.getEnvironment(), mapping);
                REQUIRE(llvm::succeeded(translated));
                CHECK(*translated == *right[lane]);
            }
        }
        // Diagonals forward the original shared tuple, without angle reads.
        for (mlir::Operation &op : circuit.getBody().front())
            if (mlir::isa<mlir::quantum::RzOp>(op))
                CHECK(
                    first.lookup(op.getResult(0))
                    == first.lookup(op.getOperand(0)));
        CHECK(print(module) == before);
        ++circuits;
    };
    existingFixture(fixture, "phase-polynomial.mlir", run);
    existingFixture(fixture, "phase-polynomial-allocation.mlir", run);
    CHECK(circuits == 6);
}

TEST_CASE(
    "Affine phase scheduler clears recomputable state while retaining H "
    "identities and histories")
{
    Fixture fixture;
    auto module = fixture.circuit(
        R"(
      %q = "quantum.alloc"() : () -> !quantum.qubit<2>
      %h = "quantum.H"(%q) : (!quantum.qubit<2>) -> !quantum.qubit<2>
      %t = "quantum.T"(%h) : (!quantum.qubit<2>) -> !quantum.qubit<2>
      %td = "quantum.Tdg"(%t) : (!quantum.qubit<2>) -> !quantum.qubit<2>
      %s = "quantum.S"(%td) : (!quantum.qubit<2>) -> !quantum.qubit<2>
      %sum = arith.addf %theta, %theta : f64
      %r = "quantum.Rz"(%s, %sum) : (!quantum.qubit<2>, f64) -> !quantum.qubit<2>
      "qpu.return"(%r) : (!quantum.qubit<2>) -> ()
    )",
        "(f64) -> (!quantum.qubit<2>)",
        "^bb0(%theta: f64):");
    auto circuit = firstCircuit(*module);
    AffinePhaseAnalysis analysis(circuit);
    llvm::SmallVector<mlir::Value> values;
    for (mlir::Operation &op : circuit.getBody().front())
        for (mlir::Value result : op.getResults())
            if (mlir::isa<mlir::quantum::QubitType>(result.getType()))
                values.push_back(result);
    auto last = transferred(analysis.query(values.back()))[0].lanes;
    auto history = transferred(analysis.query(values.front()))[0].lanes;
    CHECK(last != history);
    CHECK(analysis.getEnvironment().getNumSymbols() == 4);
    auto statistics = analysis.getStatistics();
    CHECK(statistics.visits == 6);
    for (auto value : llvm::ArrayRef<mlir::Value>(values).drop_front())
        CHECK(transferred(analysis.query(value))[0].lanes == last);
    auto classical = circuit.getBody().front().getArgument(0);
    CHECK(
        analysis.query(classical).status.coverage
        == AffinePhaseCoverage::Ineligible);
    CHECK(
        analysis.getCacheState(classical)
        == mlir::quantum::AffineCacheState::NotRequested);
    CHECK(analysis.getStatistics().visits == statistics.visits);
    analysis.clearCache();
    for (auto value : values)
        CHECK(
            analysis.getCacheState(value)
            == mlir::quantum::AffineCacheState::NotRequested);
    CHECK(analysis.getEnvironment().getNumSymbols() == 4);
    CHECK(transferred(analysis.query(values.back()))[0].lanes == last);
    CHECK(transferred(analysis.query(values.front()))[0].lanes == history);
    CHECK(analysis.getEnvironment().getNumSymbols() == 4);
    CHECK(analysis.getStatistics().visits == statistics.visits * 2);
    CHECK(analysis.getStatistics().workItems == statistics.workItems * 2);
    CHECK(analysis.getStatistics().peakCacheSize == statistics.peakCacheSize);
    // Historical allocation coordinates remain independent of H outputs.
    std::set<unsigned> points;
    for (unsigned assignment = 0; assignment < 16; ++assignment) {
        unsigned point = 0;
        for (size_t lane = 0; lane < 2; ++lane) {
            point |= unsigned(evaluateLane(history[lane], assignment)) << lane;
            point |= unsigned(evaluateLane(last[lane], assignment))
                     << (2 + lane);
        }
        points.insert(point);
    }
    CHECK(points == gf2_test::solutions({}, 4));
}

TEST_CASE(
    "Affine phase scheduler resolves deep chains iteratively and rejects "
    "foreign queries")
{
    Fixture fixture;
    std::string body;
    constexpr size_t depth = 256;
    for (size_t i = 0; i < depth; ++i) {
        std::string input = i == 0 ? "%q" : "%q" + std::to_string(i - 1);
        body += "%q" + std::to_string(i) + " = \"quantum.X\"(" + input
                + ") : (!quantum.qubit<1>) -> !quantum.qubit<1>\n";
    }
    body += "\"qpu.return\"(%q255) : (!quantum.qubit<1>) -> ()";
    auto module = fixture.circuit(
        body,
        "(!quantum.qubit<1>) -> (!quantum.qubit<1>)",
        "^bb0(%q: !quantum.qubit<1>):");
    auto circuit = firstCircuit(*module);
    auto last = circuit.getBody().front().getTerminator()->getOperand(0);
    AffinePhaseAnalysis analysis(circuit);
    auto result = transferred(analysis.query(last))[0].lanes;
    auto argument = circuit.getBody().front().getArgument(0);
    CHECK(result == transferred(analysis.query(argument))[0].lanes);
    auto statistics = analysis.getStatistics();
    CHECK(statistics.visits == depth + 1);
    CHECK(statistics.workItems == depth + 1);
    CHECK(statistics.peakCacheSize == depth + 1);
    CHECK(analysis.getEnvironment().getNumSymbols() == 1);
    auto foreignModule = fixture.circuit(
        "\"qpu.return\"(%q) : (!quantum.qubit<1>) -> ()",
        "(!quantum.qubit<1>) -> (!quantum.qubit<1>)",
        "^bb0(%q: !quantum.qubit<1>):");
    auto foreign =
        firstCircuit(*foreignModule).getBody().front().getArgument(0);
    auto invalid = analysis.query(foreign);
    CHECK(invalid.status.coverage == AffinePhaseCoverage::Ineligible);
    CHECK(invalid.values.empty());
    CHECK(
        analysis.getCacheState(foreign)
        == mlir::quantum::AffineCacheState::NotRequested);
    CHECK(
        analysis.getCacheState(last) == mlir::quantum::AffineCacheState::Ready);
    CHECK(analysis.getStatistics().visits == statistics.visits);
    CHECK(
        analysis.query({}).status.coverage == AffinePhaseCoverage::Ineligible);
}

TEST_CASE(
    "Affine phase scheduler propagates unsupported circuits and rejects cycles "
    "without partial facts")
{
    Fixture fixture;
    size_t deferred = 0;
    existingFixture(
        fixture,
        "phase-polynomial-cflow.mlir",
        [&](auto module, auto circuit) {
            auto alloc = *circuit.getBody()
                              .front()
                              .template getOps<mlir::quantum::AllocOp>()
                              .begin();
            AffinePhaseAnalysis analysis(circuit);
            auto result = transferred(analysis.query(alloc->getResult(0)));
            REQUIRE(result.size() == 1);
            CHECK(analysis.getStatistics().visits == 1);
            CHECK(analysis.analyze().coverage == AffinePhaseCoverage::Deferred);
            CHECK(
                analysis.getCacheState(alloc->getResult(0))
                == mlir::quantum::AffineCacheState::Unsupported);
            ++deferred;
        });
    CHECK(deferred == 5);
    auto callModule = fixture.circuit(
        R"(
      %r = "quantum.call"(%q) <{callee = @unresolved}> : (!quantum.qubit<1>) -> !quantum.qubit<1>
      "qpu.return"(%r) : (!quantum.qubit<1>) -> ()
    )",
        "(!quantum.qubit<1>) -> (!quantum.qubit<1>)",
        "^bb0(%q: !quantum.qubit<1>):",
        false);
    auto callCircuit = firstCircuit(*callModule);
    auto callValue =
        callCircuit.getBody().front().getTerminator()->getOperand(0);
    AffinePhaseAnalysis calls(callCircuit);
    CHECK(
        calls.query(callValue).status.coverage
        == AffinePhaseCoverage::Deferred);
    CHECK(
        calls.getCacheState(callValue)
        == mlir::quantum::AffineCacheState::Unsupported);
    CHECK(calls.getEnvironment().getNumSymbols() == 0);

    auto module = fixture.circuit(
        R"(
      %q = "quantum.alloc"() : () -> !quantum.qubit<1>
      %x = "quantum.X"(%q) : (!quantum.qubit<1>) -> !quantum.qubit<1>
      "qpu.return"(%x) : (!quantum.qubit<1>) -> ()
    )",
        "() -> (!quantum.qubit<1>)");
    auto circuit = firstCircuit(*module);
    auto x = *circuit.getBody().front().getOps<mlir::quantum::XOp>().begin();
    auto alloc =
        *circuit.getBody().front().getOps<mlir::quantum::AllocOp>().begin();
    AffinePhaseAnalysis analysis(circuit);
    auto old = transferred(analysis.query(x->getResult(0)))[0].lanes;
    // Defensive malformed-IR check: a producer refers to its own result.
    x->setOperand(0, x->getResult(0));
    AffinePhaseAnalysis cyclic(circuit);
    auto invalid = cyclic.query(x->getResult(0));
    CHECK(invalid.status.coverage == AffinePhaseCoverage::Ineligible);
    CHECK(invalid.values.empty());
    CHECK(
        cyclic.getCacheState(alloc->getResult(0))
        == mlir::quantum::AffineCacheState::Unsupported);
    CHECK(analysis.getEnvironment().getNumSymbols() == 1);
    // Restore the original fixed IR, then clear only its recomputable cache.
    x->setOperand(0, alloc->getResult(0));
    analysis.clearCache();
    CHECK(transferred(analysis.query(x->getResult(0)))[0].lanes == old);
}

TEST_CASE(
    "Affine phase metadata keeps native adjoints separate from actual Rz "
    "operands")
{
    Fixture fixture;
    auto module = fixture.circuit(
        R"(
      %constant = arith.constant 0.25 : f64
      %t = "quantum.T"(%q) : (!quantum.qubit<2>) -> !quantum.qubit<2>
      %td = "quantum.Tdg"(%t) : (!quantum.qubit<2>) -> !quantum.qubit<2>
      %s = "quantum.S"(%td) : (!quantum.qubit<2>) -> !quantum.qubit<2>
      %rc = "quantum.Rz"(%s, %constant) : (!quantum.qubit<2>, f64) -> !quantum.qubit<2>
      %rd = "quantum.Rz"(%rc, %theta) : (!quantum.qubit<2>, f64) -> !quantum.qubit<2>
      %sum = arith.addf %theta, %theta : f64
      %computed = "quantum.Rz"(%rd, %sum) : (!quantum.qubit<2>, f64) -> !quantum.qubit<2>
      "qpu.return"(%computed) : (!quantum.qubit<2>) -> ()
    )",
        "(!quantum.qubit<2>, f64) -> (!quantum.qubit<2>)",
        "^bb0(%q: !quantum.qubit<2>, %theta: f64):");
    auto circuit = firstCircuit(*module);
    auto before = print(*module);
    AffinePhaseAnalysis analysis(circuit);
    auto &block = circuit.getBody().front();
    auto original = transferred(analysis.query(block.getArgument(0)))[0].lanes;
    size_t native = 0;
    size_t rz = 0;
    for (mlir::Operation &op : block) {
        auto metadata = mlir::quantum::getAffinePhaseGateMetadata(&op);
        auto kind = mlir::quantum::getAffinePhaseGateKind(&op);
        CHECK(metadata.has_value() == kind.has_value());
        if (!metadata) continue;
        CHECK(
            transferred(analysis.query(op.getResult(0)))[0].lanes == original);
        if (mlir::isa<mlir::quantum::TOp>(op)) {
            CHECK(*kind == mlir::quantum::AffinePhaseGateKind::T);
            REQUIRE(
                std::holds_alternative<mlir::quantum::TPhaseMetadata>(
                    *metadata));
            CHECK(
                std::get<mlir::quantum::TPhaseMetadata>(*metadata)
                    .adjointOperationName
                == mlir::quantum::TdgOp::getOperationName());
            CHECK_FALSE(
                std::holds_alternative<mlir::quantum::RzPhaseMetadata>(
                    *metadata));
            ++native;
        } else if (mlir::isa<mlir::quantum::TdgOp>(op)) {
            CHECK(*kind == mlir::quantum::AffinePhaseGateKind::Tdg);
            REQUIRE(
                std::holds_alternative<mlir::quantum::TdgPhaseMetadata>(
                    *metadata));
            CHECK(
                std::get<mlir::quantum::TdgPhaseMetadata>(*metadata)
                    .adjointOperationName
                == mlir::quantum::TOp::getOperationName());
            ++native;
        } else if (mlir::isa<mlir::quantum::SOp>(op)) {
            CHECK(*kind == mlir::quantum::AffinePhaseGateKind::S);
            CHECK(
                std::holds_alternative<mlir::quantum::SPhaseMetadata>(
                    *metadata));
        } else {
            CHECK(*kind == mlir::quantum::AffinePhaseGateKind::Rz);
            REQUIRE(
                std::holds_alternative<mlir::quantum::RzPhaseMetadata>(
                    *metadata));
            auto theta =
                std::get<mlir::quantum::RzPhaseMetadata>(*metadata).theta;
            CHECK(theta == mlir::cast<mlir::quantum::RzOp>(&op).getTheta());
            if (rz == 0)
                CHECK(
                    mlir::isa<mlir::arith::ConstantOp>(theta.getDefiningOp()));
            else if (rz == 1)
                CHECK(theta == block.getArgument(1));
            else
                CHECK(mlir::isa<mlir::arith::AddFOp>(theta.getDefiningOp()));
            ++rz;
        }
    }
    CHECK(native == 2);
    CHECK(rz == 3);
    // Equal predicates do not convert or erase any native/Rz operations.
    CHECK(print(*module) == before);
    CHECK(mlir::succeeded(mlir::verify(*module)));
    CHECK(analysis.getEnvironment().getNumSymbols() == 2);
}

TEST_CASE(
    "Affine phase metadata reuses existing Rz fixtures without synthesizing "
    "angles")
{
    Fixture fixture;
    size_t rotations = 0;
    auto inspect = [&](auto module, auto circuit) {
        auto before = print(module);
        for (auto rotation :
             circuit.getBody().front().template getOps<mlir::quantum::RzOp>()) {
            auto metadata = mlir::quantum::getAffinePhaseGateMetadata(rotation);
            REQUIRE(metadata.has_value());
            REQUIRE(
                std::holds_alternative<mlir::quantum::RzPhaseMetadata>(
                    *metadata));
            CHECK(
                std::get<mlir::quantum::RzPhaseMetadata>(*metadata).theta
                == rotation.getTheta());
            ++rotations;
        }
        CHECK(print(module) == before);
        CHECK(mlir::succeeded(mlir::verify(module)));
        if (circuit.getSymName() == "swap_rz")
            CHECK(
                AffinePhaseAnalysis(circuit).analyze().coverage
                == AffinePhaseCoverage::Ineligible);
    };
    existingFixture(fixture, "phase-polynomial.mlir", inspect);
    existingFixture(fixture, "phase-polynomial-allocation.mlir", inspect);
    CHECK(rotations == 28);
}

TEST_CASE("Affine phase metadata classifies verified operations")
{
    Fixture fixture;
    auto module = fixture.circuit(
        R"(
      %t = "quantum.T"(%q) : (!quantum.qubit<2>) -> !quantum.qubit<2>
      %r = "quantum.Rz"(%t, %theta) : (!quantum.qubit<2>, f64) -> !quantum.qubit<2>
      "qpu.return"(%r) : (!quantum.qubit<2>) -> ()
    )",
        "(!quantum.qubit<2>, f64) -> (!quantum.qubit<2>)",
        "^bb0(%q: !quantum.qubit<2>, %theta: f64):");
    auto circuit = firstCircuit(*module);
    auto before = print(*module);
    auto &block = circuit.getBody().front();
    auto native = *block.getOps<mlir::quantum::TOp>().begin();
    auto rotation = *block.getOps<mlir::quantum::RzOp>().begin();
    CHECK_FALSE(mlir::quantum::getAffinePhaseGateKind(nullptr));
    CHECK_FALSE(mlir::quantum::getAffinePhaseGateMetadata(nullptr));
    CHECK_FALSE(
        mlir::quantum::getAffinePhaseGateMetadata(block.getTerminator()));
    CHECK(mlir::quantum::getAffinePhaseGateKind(native).has_value());
    CHECK(mlir::quantum::getAffinePhaseGateMetadata(rotation).has_value());
    CHECK(print(*module) == before);
    CHECK(mlir::succeeded(mlir::verify(*module)));
    auto excluded = fixture.circuit(
        R"(
      %s = "quantum.Sdg"(%q) : (!quantum.qubit<1>) -> !quantum.qubit<1>
      "quantum.deallocate"(%s) : (!quantum.qubit<1>) -> ()
      "qpu.return"() : () -> ()
    )",
        "(!quantum.qubit<1>) -> ()",
        "^bb0(%q: !quantum.qubit<1>):");
    auto excludedCircuit = firstCircuit(*excluded);
    auto sdg = *excludedCircuit.getBody()
                    .front()
                    .getOps<mlir::quantum::SdgOp>()
                    .begin();
    CHECK_FALSE(mlir::quantum::getAffinePhaseGateMetadata(sdg));
    CHECK_FALSE(mlir::quantum::getAffinePhaseGateKind(sdg));
    CHECK(
        AffinePhaseAnalysis(excludedCircuit).analyze().coverage
        == AffinePhaseCoverage::Ineligible);
}

TEST_CASE(
    "Affine phase events retain shared ordered predicates from existing "
    "fixtures")
{
    Fixture fixture;
    size_t circuits = 0;
    size_t events = 0;
    auto inspect = [&](auto module, auto circuit) {
        auto before = print(module);
        AffinePhaseAnalysis analysis(circuit);
        auto result = analysis.collectPhaseEvents();
        if (circuit.getSymName() == "swap_rz") {
            CHECK(result.status.coverage == AffinePhaseCoverage::Ineligible);
            CHECK_FALSE(result.collection);
            CHECK(analysis.getStatistics().phaseEvents == 0);
            return;
        }
        REQUIRE(result.status.coverage == AffinePhaseCoverage::Supported);
        REQUIRE(result.collection);
        auto collection = result.collection;
        auto context = collection->context;
        REQUIRE(context);
        CHECK(context->circuit == circuit);
        std::set<const mlir::quantum::gf2::AffineExpr*> unique;
        size_t references = 0;
        std::optional<size_t> previous;
        for (const auto &event : collection->events) {
            CHECK(event.context == context);
            if (previous) CHECK(*previous < event.position);
            previous = event.position;
            auto state =
                transferred(analysis.query(event.operation->getOperand(0)));
            CHECK(state[0].lanes == event.predicates);
            REQUIRE(
                std::holds_alternative<mlir::quantum::RzPhaseMetadata>(
                    event.metadata));
            CHECK(
                std::get<mlir::quantum::RzPhaseMetadata>(event.metadata).theta
                == mlir::cast<mlir::quantum::RzOp>(event.operation).getTheta());
            references += event.predicates.size();
            for (const auto &predicate : event.predicates)
                unique.insert(predicate.get());
        }
        auto statistics = analysis.getStatistics();
        CHECK(statistics.phaseEvents == collection->events.size());
        CHECK(statistics.phasePredicateReferences == references);
        CHECK(statistics.uniquePhasePredicates == unique.size());
        auto symbols = analysis.getEnvironment().getNumSymbols();
        analysis.clearCache();
        CHECK(analysis.collectPhaseEvents().collection == collection);
        CHECK(analysis.getStatistics().phaseEvents == statistics.phaseEvents);
        for (const auto &event : collection->events) {
            auto state =
                transferred(analysis.query(event.operation->getOperand(0)));
            CHECK(state[0].lanes == event.predicates);
        }
        CHECK(analysis.getEnvironment().getNumSymbols() == symbols);
        CHECK(print(module) == before);
        events += collection->events.size();
        ++circuits;
    };
    existingFixture(fixture, "phase-polynomial.mlir", inspect);
    existingFixture(fixture, "phase-polynomial-allocation.mlir", inspect);
    CHECK(circuits == 6);
    CHECK(events == 26);
}

TEST_CASE(
    "Affine phase events preserve distinct consumer metadata for shared "
    "predicates")
{
    Fixture fixture;
    auto module = fixture.circuit(
        R"(
      %constant = arith.constant 0.25 : f64
      %t = "quantum.T"(%q) : (!quantum.qubit<2>) -> !quantum.qubit<2>
      %td = "quantum.Tdg"(%t) : (!quantum.qubit<2>) -> !quantum.qubit<2>
      %s = "quantum.S"(%td) : (!quantum.qubit<2>) -> !quantum.qubit<2>
      %r = "quantum.Rz"(%s, %theta) : (!quantum.qubit<2>, f64) -> !quantum.qubit<2>
      %rc = "quantum.Rz"(%r, %constant) : (!quantum.qubit<2>, f64) -> !quantum.qubit<2>
      "qpu.return"(%rc) : (!quantum.qubit<2>) -> ()
    )",
        "(!quantum.qubit<2>, f64) -> (!quantum.qubit<2>)",
        "^bb0(%q: !quantum.qubit<2>, %theta: f64):");
    auto before = print(*module);
    AffinePhaseAnalysis analysis(firstCircuit(*module));
    auto result = analysis.collectPhaseEvents();
    REQUIRE(result.collection);
    const auto &events = result.collection->events;
    REQUIRE(events.size() == 5);
    CHECK(
        std::holds_alternative<mlir::quantum::TPhaseMetadata>(
            events[0].metadata));
    CHECK(
        std::holds_alternative<mlir::quantum::TdgPhaseMetadata>(
            events[1].metadata));
    CHECK(
        std::holds_alternative<mlir::quantum::SPhaseMetadata>(
            events[2].metadata));
    CHECK(
        std::get<mlir::quantum::TPhaseMetadata>(events[0].metadata)
            .adjointOperationName
        == mlir::quantum::TdgOp::getOperationName());
    for (size_t i : {size_t(3), size_t(4)}) {
        CHECK(
            std::get<mlir::quantum::RzPhaseMetadata>(events[i].metadata).theta
            == events[i].operation->getOperand(1));
        CHECK(
            domainValue(provePhasePredicatesEqual(events[0], events[i]))
            == PredicateProof::Proven);
    }
    CHECK(
        domainValue(provePhasePredicatesZero(events[0]))
        == PredicateProof::NotProven);
    CHECK(analysis.getStatistics().phaseEvents == 5);
    CHECK(analysis.getStatistics().phasePredicateReferences == 10);
    CHECK(analysis.getStatistics().uniquePhasePredicates == 2);
    CHECK(print(*module) == before);
}

TEST_CASE(
    "Affine phase event queries validate whole registers restrictions and "
    "unreachable contexts")
{
    Fixture fixture;
    auto module = fixture.circuit(
        R"(
      %r0 = "quantum.Rz"(%q, %theta) : (!quantum.qubit<2>, f64) -> !quantum.qubit<2>
      %a, %b = "quantum.split"(%r0) : (!quantum.qubit<2>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
      %bx = "quantum.X"(%b) : (!quantum.qubit<1>) -> !quantum.qubit<1>
      %ab = "quantum.merge"(%a, %bx) : (!quantum.qubit<1>, !quantum.qubit<1>) -> !quantum.qubit<2>
      %r1 = "quantum.Rz"(%ab, %theta) : (!quantum.qubit<2>, f64) -> !quantum.qubit<2>
      %h = "quantum.H"(%r1) : (!quantum.qubit<2>) -> !quantum.qubit<2>
      %r2 = "quantum.Rz"(%h, %theta) : (!quantum.qubit<2>, f64) -> !quantum.qubit<2>
      "qpu.return"(%r2) : (!quantum.qubit<2>) -> ()
    )",
        "(!quantum.qubit<2>, f64) -> (!quantum.qubit<2>)",
        "^bb0(%q: !quantum.qubit<2>, %theta: f64):");
    auto circuit = firstCircuit(*module);
    AffinePhaseAnalysis analysis(circuit);
    auto collection = analysis.collectPhaseEvents().collection;
    REQUIRE(collection);
    const auto &events = collection->events;
    REQUIRE(events.size() == 3);
    CHECK(events[0].predicates[0] == events[1].predicates[0]);
    CHECK(events[0].predicates[1] != events[1].predicates[1]);
    CHECK(
        domainValue(provePhasePredicatesEqual(events[0], events[1]))
        == PredicateProof::NotProven);
    CHECK(
        domainValue(provePhasePredicatesEqual(events[0], events[2]))
        == PredicateProof::NotProven);
    auto signature = collection->context->relation.getSignature();
    auto zeroInputs = domainValue(
        GF2AffineRelation::fromEquations(
            signature,
            {*events[0].predicates[0], *events[0].predicates[1]}));
    CHECK(
        domainValue(provePhasePredicatesZero(events[0], &zeroInputs))
        == PredicateProof::Proven);
    CHECK(
        domainValue(provePhasePredicatesZero(events[1], &zeroInputs))
        == PredicateProof::NotProven);
    CHECK(
        domainValue(provePhasePredicatesZero(events[2], &zeroInputs))
        == PredicateProof::NotProven);
    auto bottom = GF2AffineRelation::bottom(signature);
    auto repartitioned = domainValue(
        mlir::quantum::gf2::RelationSignature::create(
            signature.getEnvironment(),
            {},
            signature.getInputSymbols()));
    auto incompatible = GF2AffineRelation::top(repartitioned);
    CHECK(llvm::failed(provePhasePredicatesZero(events[0], &incompatible)));
    CHECK(
        domainValue(provePhasePredicatesZero(events[0], &bottom))
        == PredicateProof::Unreachable);
    CHECK(
        domainValue(provePhasePredicatesEqual(events[0], events[1], &bottom))
        == PredicateProof::Unreachable);
    auto invalid = events[1];
    invalid.predicates[1].reset();
    CHECK(llvm::failed(provePhasePredicatesEqual(events[0], invalid, &bottom)));
    CHECK(llvm::failed(provePhasePredicatesZero(invalid, &bottom)));
    invalid = events[1];
    invalid.predicates.pop_back();
    CHECK(llvm::failed(provePhasePredicatesEqual(events[0], invalid)));
    CHECK(llvm::failed(provePhasePredicatesZero(invalid)));
    AffinePhaseAnalysis other(circuit);
    auto otherEvents = other.collectPhaseEvents().collection;
    REQUIRE(otherEvents);
    CHECK(
        llvm::failed(
            provePhasePredicatesEqual(events[0], otherEvents->events[0])));
    CHECK(
        llvm::failed(provePhasePredicatesZero(
            events[0],
            &otherEvents->context->relation)));
    invalid = events[0];
    invalid.predicates[1] = otherEvents->events[0].predicates[1];
    CHECK(llvm::failed(provePhasePredicatesZero(invalid, &bottom)));
    CHECK(llvm::failed(provePhasePredicatesEqual(events[0], invalid, &bottom)));
    auto historical = events[0].predicates;
    analysis.clearCache();
    CHECK(analysis.collectPhaseEvents().collection == collection);
    CHECK(
        transferred(analysis.query(events[0].operation->getOperand(0)))[0].lanes
        == historical);
    CHECK(
        domainValue(provePhasePredicatesZero(events[0]))
        == PredicateProof::NotProven);
    CHECK(analysis.getEnvironment().getNumSymbols() == 4);
}

TEST_CASE(
    "Affine phase event proofs track growing restrictions without semantic "
    "interning")
{
    Fixture fixture;
    auto module = fixture.circuit(
        R"(
      %r0 = "quantum.Rz"(%q, %theta) : (!quantum.qubit<2>, f64) -> !quantum.qubit<2>
      %h = "quantum.H"(%r0) : (!quantum.qubit<2>) -> !quantum.qubit<2>
      %r1 = "quantum.Rz"(%h, %theta) : (!quantum.qubit<2>, f64) -> !quantum.qubit<2>
      "qpu.return"(%r1) : (!quantum.qubit<2>) -> ()
    )",
        "(!quantum.qubit<2>, f64) -> (!quantum.qubit<2>)",
        "^bb0(%q: !quantum.qubit<2>, %theta: f64):");
    AffinePhaseAnalysis analysis(firstCircuit(*module));
    auto collection = analysis.collectPhaseEvents().collection;
    REQUIRE(collection);
    const auto &left = collection->events[0];
    const auto &right = collection->events[1];
    auto equation = [&](size_t a, size_t b) {
        return domainValue(left.predicates[a]->xorWith(*right.predicates[b]));
    };
    auto signature = collection->context->relation.getSignature();
    auto identity = domainValue(
        GF2AffineRelation::fromEquations(
            signature,
            {equation(0, 0), equation(1, 1)}));
    auto exchange = domainValue(
        GF2AffineRelation::fromEquations(
            signature,
            {equation(0, 1), equation(1, 0)}));
    CHECK(
        domainValue(provePhasePredicatesEqual(left, right, &identity))
        == PredicateProof::Proven);
    CHECK(left.predicates[0] != right.predicates[0]);
    auto grown = domainValue(identity.join(exchange));
    CHECK(
        domainValue(provePhasePredicatesEqual(left, right, &grown))
        == PredicateProof::NotProven);
    auto inputXor =
        domainValue(left.predicates[0]->xorWith(*left.predicates[1]));
    auto outputXor =
        domainValue(right.predicates[0]->xorWith(*right.predicates[1]));
    CHECK(
        domainValue(grown.proveEqual(inputXor, outputXor))
        == PredicateProof::Proven);
    CHECK(
        domainValue(provePhasePredicatesEqual(left, right))
        == PredicateProof::NotProven);
    CHECK(
        domainValue(provePhasePredicatesEqual(left, right, &identity))
        == PredicateProof::Proven);
    CHECK(left.predicates[0] != right.predicates[0]);
    CHECK(analysis.getStatistics().uniquePhasePredicates == 4);
}

TEST_CASE(
    "Affine phase events retain contexts and expressions until the last "
    "external owner releases them")
{
    Fixture fixture;
    auto module = fixture.circuit(
        R"(
      %r = "quantum.Rz"(%q, %theta) : (!quantum.qubit<1>, f64) -> !quantum.qubit<1>
      %h = "quantum.H"(%r) : (!quantum.qubit<1>) -> !quantum.qubit<1>
      "qpu.return"(%h) : (!quantum.qubit<1>) -> ()
    )",
        "(!quantum.qubit<1>, f64) -> (!quantum.qubit<1>)",
        "^bb0(%q: !quantum.qubit<1>, %theta: f64):");
    std::shared_ptr<const mlir::quantum::AffinePhaseEventCollection> external;
    std::weak_ptr<const mlir::quantum::AffinePhaseContext> weakContext;
    std::weak_ptr<const mlir::quantum::gf2::AffineExpr> weakPredicate;
    {
        AffinePhaseAnalysis analysis(firstCircuit(*module));
        external = analysis.collectPhaseEvents().collection;
        REQUIRE(external);
        weakContext = external->context;
        weakPredicate = external->events[0].predicates[0];
        analysis.clearCache();
        CHECK_FALSE(weakPredicate.expired());
        CHECK(analysis.collectPhaseEvents().collection == external);
        CHECK(
            external->context->relation.getSignature().getNumCoordinates()
            == 2);
        auto h = *firstCircuit(*module)
                      .getBody()
                      .front()
                      .getOps<mlir::quantum::HOp>()
                      .begin();
        transferred(analysis.query(h->getResult(0)));
        CHECK(analysis.getEnvironment().getNumSymbols() == 2);
        // Full analysis includes the H coordinate. Cache recomputation keeps
        // both the retained signature and predicate meaning unchanged.
        CHECK(
            external->context->relation.getSignature().getNumCoordinates()
            == 2);
        CHECK(
            domainValue(provePhasePredicatesEqual(
                external->events[0],
                external->events[0]))
            == PredicateProof::Proven);
        CHECK(analysis.collectPhaseEvents().collection == external);
    }
    CHECK_FALSE(weakContext.expired());
    CHECK_FALSE(weakPredicate.expired());
    CHECK(
        domainValue(
            provePhasePredicatesEqual(external->events[0], external->events[0]))
        == PredicateProof::Proven);
    external.reset();
    CHECK(weakPredicate.expired());
    CHECK(weakContext.expired());
}

TEST_CASE(
    "Affine phase events distinguish supported empty collections from deferred "
    "circuits")
{
    Fixture fixture;
    auto module = fixture.circuit("\"qpu.return\"() : () -> ()");
    AffinePhaseAnalysis empty(firstCircuit(*module));
    auto result = empty.collectPhaseEvents();
    CHECK(result.status.coverage == AffinePhaseCoverage::Supported);
    REQUIRE(result.collection);
    CHECK(result.collection->events.empty());
    CHECK(result.collection->context->relation.isTop());
    CHECK(empty.getStatistics().phaseEvents == 0);
    CHECK(empty.getStatistics().phasePredicateReferences == 0);
    size_t deferred = 0;
    existingFixture(
        fixture,
        "phase-polynomial-cflow.mlir",
        [&](auto, auto circuit) {
            AffinePhaseAnalysis analysis(circuit);
            auto blocked = analysis.collectPhaseEvents();
            CHECK(blocked.status.coverage == AffinePhaseCoverage::Deferred);
            CHECK_FALSE(blocked.collection);
            CHECK(analysis.getStatistics().phaseEvents == 0);
            ++deferred;
        });
    CHECK(deferred == 5);
}

TEST_CASE(
    "Affine phase observations name symbols by IR origin independently of "
    "demand order")
{
    Fixture fixture;
    size_t circuits = 0;
    auto inspect = [&](auto module, auto circuit) {
        if (circuit.getSymName() == "swap_rz") return;
        auto before = print(module);
        llvm::SmallVector<mlir::Value> values;
        for (auto argument : circuit.getBody().front().getArguments())
            if (mlir::isa<mlir::quantum::QubitType>(argument.getType()))
                values.push_back(argument);
        for (mlir::Operation &operation : circuit.getBody().front())
            for (mlir::Value value : operation.getResults())
                if (mlir::isa<mlir::quantum::QubitType>(value.getType()))
                    values.push_back(value);
        AffinePhaseAnalysis forward(circuit);
        AffinePhaseAnalysis reverse(circuit);
        for (auto value : values) transferred(forward.query(value));
        for (auto value : llvm::reverse(values))
            transferred(reverse.query(value));
        std::string first, second;
        llvm::raw_string_ostream firstStream(first), secondStream(second);
        forward.print(firstStream);
        reverse.print(secondStream);
        // Counters measure real demand histories. Predicate/event names must
        // agree despite different physical coordinate allocation orders.
        CHECK(
            first.substr(0, first.find("  stats "))
            == second.substr(0, second.find("  stats ")));
        CHECK(first.find("affine-phase circuit #0") != std::string::npos);
        CHECK(first.find("context=straight-line") != std::string::npos);
        CHECK(print(module) == before);
        AffinePhaseAnalysis quiet(circuit);
        AffinePhaseAnalysis verbose(circuit);
        CHECK(quiet.analyze().coverage == AffinePhaseCoverage::Supported);
        std::string dump;
        llvm::raw_string_ostream stream(dump);
        verbose.print(stream);
        CHECK(quiet.getStatistics().visits == verbose.getStatistics().visits);
        CHECK(
            quiet.getStatistics().cacheHits
            == verbose.getStatistics().cacheHits);
        CHECK(
            quiet.getStatistics().cacheMisses
            == verbose.getStatistics().cacheMisses);
        CHECK(
            quiet.getStatistics().phaseEvents
            == verbose.getStatistics().phaseEvents);
        ++circuits;
    };
    existingFixture(fixture, "phase-polynomial.mlir", inspect);
    existingFixture(fixture, "phase-polynomial-allocation.mlir", inspect);
    CHECK(circuits == 6);
}
