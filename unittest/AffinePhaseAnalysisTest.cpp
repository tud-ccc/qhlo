/// Unit tests for affine-phase API contracts and primitive interfaces.

#include "quantum-mlir/Dialect/Quantum/Analysis/AffinePhaseAnalysis.h"

#include "quantum-mlir/Dialect/Quantum/IR/QuantumOps.h"

#include <doctest/doctest.h>
#include <mlir/IR/Builders.h>
#include <mlir/IR/BuiltinOps.h>
#include <mlir/IR/Diagnostics.h>
#include <utility>

namespace {
using mlir::quantum::AffinePhaseAnalysis;
using mlir::quantum::gf2::GF2AffineRelation;
using mlir::quantum::gf2::PredicateProof;
using mlir::quantum::provePhasePredicatesEqual;

template<typename T>
T checked(llvm::FailureOr<T> result)
{
    REQUIRE(llvm::succeeded(result));
    return std::move(*result);
}

// A single circuit anchors ownership/query contracts. No parser or pass
// pipeline participates in these tests.
struct Fixture {
    mlir::MLIRContext context;
    mlir::OpBuilder builder{&context};
    mlir::Location loc = builder.getUnknownLoc();
    mlir::OwningOpRef<mlir::ModuleOp> module;
    mlir::qpu::CircuitOp circuit;
    mlir::Value q;

    Fixture()
    {
        context.loadDialect<
            mlir::qpu::QPUDialect,
            mlir::quantum::QuantumDialect>();
        module = mlir::ModuleOp::create(loc);
        builder.setInsertionPointToEnd(module->getBody());
        mlir::OperationState state(loc, "qpu.module");
        state.addAttribute("sym_name", builder.getStringAttr("test"));
        state.addRegion()->emplaceBlock();
        auto* owner = builder.create(state);
        builder.setInsertionPointToEnd(&owner->getRegion(0).front());
        auto type = builder.getFunctionType({qubit(2)}, {qubit(2)});
        circuit = mlir::qpu::CircuitOp::create(builder, loc, "test", type);
        auto* block = circuit.addEntryBlock();
        q = block->getArgument(0);
        builder.setInsertionPointToEnd(block);
    }
    mlir::Type qubit(unsigned width)
    { return mlir::quantum::QubitType::get(&context, width); }
    mlir::Operation*
    add(llvm::StringRef name,
        mlir::ValueRange operands,
        mlir::TypeRange results)
    {
        mlir::OperationState state(loc, name);
        state.addOperands(operands);
        state.addTypes(results);
        return builder.create(state);
    }
    void finish(mlir::Value value)
    { mlir::qpu::ReturnOp::create(builder, loc, mlir::ValueRange{value}); }
};
} // namespace

TEST_CASE("Affine phase lookups borrow complete dense tuples")
{
    Fixture fixture;
    auto split = mlir::cast<mlir::quantum::SplitOp>(fixture.add(
        "quantum.split",
        {fixture.q},
        {fixture.qubit(1), fixture.qubit(1)}));
    auto* merge =
        fixture.add("quantum.merge", split.getResults(), {fixture.qubit(2)});
    fixture.finish(merge->getResult(0));
    auto circuit = fixture.circuit;
    AffinePhaseAnalysis analysis(circuit);
    CHECK(analysis.getSolver() == nullptr);
    CHECK(analysis.getStateAfter(split) == nullptr);
    REQUIRE(mlir::succeeded(analysis.analyze()));
    auto &block = circuit.getBody().front();
    auto* state = analysis.getStateAfter(split);
    REQUIRE(state);
    auto* entry = analysis.getEntryState(&block);
    REQUIRE(entry);
    auto* input = entry->lookup(block.getArgument(0));
    REQUIRE(input);
    CHECK(state->lookup(split.getResult()[0])->lanes[0] == input->lanes[0]);
    CHECK(state->lookup(split.getResult()[1])->lanes[0] == input->lanes[1]);
    CHECK(mlir::succeeded(analysis.analyze()));
    CHECK(analysis.getStateAfter(split) == state);
}

TEST_CASE(
    "Affine phase proofs use supplied joint contexts without identifying "
    "predicates")
{
    Fixture fixture;
    auto* leftOp = fixture.add("quantum.T", {fixture.q}, {fixture.qubit(2)});
    auto* rightOp = fixture.add("quantum.S", {fixture.q}, {fixture.qubit(2)});
    mlir::quantum::gf2::SymbolEnvironment environment;
    for (unsigned i = 0; i < 4; ++i) environment.addSymbol();
    auto signature = checked(
        mlir::quantum::gf2::RelationSignature::create(
            environment,
            {0, 1, 2, 3},
            {}));
    auto top = GF2AffineRelation::top(signature);
    mlir::quantum::AffinePhaseAnalysisStorage storage;
    auto lane = [&](size_t index) {
        return storage.intern(checked(
            mlir::quantum::gf2::AffineExpr::variable(environment, index)));
    };
    mlir::quantum::AffinePhaseCandidate left{
        leftOp,
        {lane(0), lane(1)},
        &top
    };
    mlir::quantum::AffinePhaseCandidate right{
        rightOp,
        {lane(2), lane(3)},
        &top
    };
    auto equal = checked(
        GF2AffineRelation::fromEquations(
            signature,
            {checked(left.predicates[0]->xorWith(*right.predicates[0])),
             checked(left.predicates[1]->xorWith(*right.predicates[1]))}));
    CHECK(
        checked(provePhasePredicatesEqual(left, right, &equal))
        == PredicateProof::Proven);
    CHECK(
        checked(provePhasePredicatesEqual(left, right))
        == PredicateProof::NotProven);
    CHECK(left.predicates[0] != right.predicates[0]);
    auto bottom = GF2AffineRelation::bottom(signature);
    CHECK(
        checked(provePhasePredicatesEqual(left, right, &bottom))
        == PredicateProof::Unreachable);
    mlir::quantum::gf2::SymbolEnvironment foreignEnvironment;
    foreignEnvironment.addSymbol();
    auto foreignSignature = checked(
        mlir::quantum::gf2::RelationSignature::create(
            foreignEnvironment,
            {0},
            {}));
    auto foreignContext = GF2AffineRelation::top(foreignSignature);
    auto foreignLane = storage.intern(checked(
        mlir::quantum::gf2::AffineExpr::variable(foreignEnvironment, 0)));
    mlir::quantum::AffinePhaseCandidate foreign{
        rightOp,
        {foreignLane, foreignLane},
        &foreignContext
    };
    CHECK(llvm::failed(provePhasePredicatesEqual(left, foreign)));
}

TEST_CASE("Affine phase solver releases borrowed predicates at owner teardown")
{
    Fixture fixture;
    auto* t = fixture.add("quantum.T", {fixture.q}, {fixture.qubit(2)});
    auto* h = fixture.add("quantum.H", {t->getResult(0)}, {fixture.qubit(2)});
    auto* s = fixture.add("quantum.S", {h->getResult(0)}, {fixture.qubit(2)});
    fixture.finish(s->getResult(0));
    std::weak_ptr<const mlir::quantum::gf2::AffineExpr> entry, hadamard;
    {
        AffinePhaseAnalysis analysis(fixture.circuit);
        auto result = checked(analysis.collectPhaseCandidates());
        REQUIRE(result.size() == 2);
        entry = result[0].predicates[0];
        hadamard = result[1].predicates[0];
        CHECK_FALSE(entry.expired());
        CHECK_FALSE(hadamard.expired());
    }
    CHECK(entry.expired());
    CHECK(hadamard.expired());
}

TEST_CASE(
    "Affine phase failure queries retain the first failure without diagnostics")
{
    Fixture fixture;
    auto* z = fixture.add("quantum.Z", {fixture.q}, {fixture.qubit(2)});
    fixture.finish(z->getResult(0));
    unsigned diagnostics = 0;
    mlir::ScopedDiagnosticHandler handler(
        &fixture.context,
        [&](mlir::Diagnostic &) {
            ++diagnostics;
            return mlir::success();
        });
    auto circuit = fixture.circuit;
    AffinePhaseAnalysis analysis(circuit);
    CHECK(mlir::failed(analysis.analyze()));
    REQUIRE(analysis.getFailure());
    CHECK(mlir::isa<mlir::quantum::ZOp>(analysis.getFailure()->operation));
    CHECK_FALSE(analysis.getFailure()->reason.empty());
    auto firstFailure = *analysis.getFailure();
    CHECK(mlir::failed(analysis.analyze()));
    CHECK(analysis.getSolver() == nullptr);
    CHECK(analysis.getEntryState(&circuit.getBody().front()) == nullptr);
    CHECK(mlir::failed(analysis.collectPhaseCandidates()));
    CHECK(analysis.getFailure()->operation == firstFailure.operation);
    CHECK(analysis.getFailure()->reason == firstFailure.reason);
    CHECK(diagnostics == 0);
}

TEST_CASE("Affine support interfaces preserve fresh origins and joint outputs")
{
    Fixture fixture;
    auto* split = fixture.add(
        "quantum.split",
        {fixture.q},
        {fixture.qubit(1), fixture.qubit(1)});
    auto aValue = split->getResult(0);
    auto bValue = split->getResult(1);
    auto* hOp = fixture.add("quantum.H", {aValue}, {fixture.qubit(1)});
    auto* cnotOp = fixture.add(
        "quantum.CNOT",
        {hOp->getResult(0), bValue},
        {fixture.qubit(1), fixture.qubit(1)});
    auto h = mlir::cast<mlir::quantum::InferAffineSupportInterface>(hOp);
    auto cnot = mlir::cast<mlir::quantum::InferAffineSupportInterface>(cnotOp);
    CHECK(h.getFreshQuantumResultIndices() == llvm::ArrayRef<unsigned>({0}));
    CHECK(cnot.getFreshQuantumResultIndices().empty());
    mlir::quantum::gf2::SymbolEnvironment environment;
    for (unsigned i = 0; i < 3; ++i) environment.addSymbol();
    auto a = checked(mlir::quantum::gf2::AffineExpr::variable(environment, 0));
    auto b = checked(mlir::quantum::gf2::AffineExpr::variable(environment, 1));
    auto fresh =
        checked(mlir::quantum::gf2::AffineExpr::variable(environment, 2));
    auto first = checked(h.inferAffineSupport(environment, {{a}}, {{fresh}}));
    auto repeated =
        checked(h.inferAffineSupport(environment, {{a}}, {{fresh}}));
    REQUIRE(first.size() == 1);
    CHECK(first == repeated);
    CHECK(first[0] == mlir::quantum::AffineSupportTuple{fresh});
    auto pair =
        checked(cnot.inferAffineSupport(environment, {first[0], {b}}, {}));
    REQUIRE(pair.size() == 2);
    CHECK(pair[0] == first[0]);
    CHECK(
        pair[1]
        == mlir::quantum::AffineSupportTuple{checked(fresh.xorWith(b))});
    CHECK(environment.getNumSymbols() == 3);
}
