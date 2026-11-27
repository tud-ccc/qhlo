/// Tests joint solver states and typed edge contracts.
///
/// @file

#include "quantum-mlir/Dialect/Quantum/Analysis/AffinePhaseAnalysisState.h"

#include "GF2TestOracle.h"
#include "quantum-mlir/Dialect/Quantum/IR/QuantumOps.h"

#include <algorithm>
#include <doctest/doctest.h>
#include <mlir/IR/Block.h>
#include <mlir/IR/BuiltinTypes.h>

namespace {

using mlir::quantum::AffinePhaseEdgeMapping;
using mlir::quantum::ArmSummaryState;
using mlir::quantum::AffinePhaseLattice;
using mlir::quantum::AffinePhaseAnalysisStorage;
using mlir::quantum::AffineLaneTuple;
using mlir::quantum::AffineQuantumValueState;
using mlir::quantum::alignAffinePhaseRelation;
using mlir::quantum::gf2::AffineExpr;
using mlir::quantum::gf2::AffineGeneratorForm;
using mlir::quantum::gf2::GF2AffineRelation;
using mlir::quantum::gf2::PredicateProof;
using mlir::quantum::gf2::RelationSignature;
using mlir::quantum::gf2::SymbolEnvironment;

using State = ArmSummaryState;

template<typename T>
T take(llvm::FailureOr<T> result)
{
    REQUIRE(llvm::succeeded(result));
    return std::move(*result);
}

bool changed(llvm::FailureOr<mlir::ChangeResult> result)
{ return take(std::move(result)) == mlir::ChangeResult::Change; }

RelationSignature signature(size_t inputs, size_t outputs)
{
    SymbolEnvironment environment;
    llvm::SmallVector<size_t> in, out;
    for (size_t i = 0; i < inputs; ++i) in.push_back(environment.addSymbol());
    for (size_t i = 0; i < outputs; ++i) out.push_back(environment.addSymbol());
    return take(RelationSignature::create(environment, in, out));
}

AffineExpr variable(const RelationSignature &signature, size_t slot)
{
    return take(
        AffineExpr::variable(
            signature.getEnvironment(),
            signature.getSymbols()[slot]));
}

AffineExpr parity(
    const RelationSignature &signature,
    llvm::ArrayRef<size_t> slots,
    bool constant = false)
{
    auto result = constant ? AffineExpr::one(signature.getEnvironment())
                           : AffineExpr::zero(signature.getEnvironment());
    for (size_t slot : slots)
        result = take(result.xorWith(variable(signature, slot)));
    return result;
}

GF2AffineRelation exchange(const RelationSignature &sig)
{
    return take(
        GF2AffineRelation::fromEquations(
            sig,
            {parity(sig, {0, 3}), parity(sig, {1, 2})}));
}

bool contains(const GF2AffineRelation &relation, unsigned assignment)
{
    const auto &sig = relation.getSignature();
    gf2_test::checkBudget({sig.getNumCoordinates()});
    llvm::SmallVector<bool> inputs, outputs;
    for (size_t i = 0; i < sig.getNumInputs(); ++i)
        inputs.push_back((assignment >> i) & 1);
    for (size_t i = 0; i < sig.getNumOutputs(); ++i)
        outputs.push_back((assignment >> (sig.getNumInputs() + i)) & 1);
    return take(relation.contains(inputs, outputs));
}

struct Types {
    mlir::MLIRContext context;
    mlir::DataFlowSolver solver;
    mlir::Block anchor;
    mlir::ProgramPoint* point()
    { return solver.getProgramPointBefore(&anchor); }
    Types() { context.loadDialect<mlir::quantum::QuantumDialect>(); }
    mlir::Type qubit(size_t width = 1)
    { return mlir::quantum::QubitType::get(&context, width); }
};

} // namespace

TEST_CASE("Affine phase joint state separates initialization bottom and top")
{
    Types types;
    auto sig = signature(1, 1);
    State state(types.point());
    CHECK_FALSE(state.getRelation());
    CHECK(
        take(state.join(GF2AffineRelation::bottom(sig)))
        == mlir::ChangeResult::Change);
    auto bottom = state.getRelation();
    CHECK(bottom->isBottom());
    CHECK(
        take(state.join(GF2AffineRelation::bottom(sig)))
        == mlir::ChangeResult::NoChange);
    CHECK(state.getRelation() == bottom);
    CHECK(
        take(state.join(GF2AffineRelation::top(sig)))
        == mlir::ChangeResult::Change);
    CHECK(state.getRelation()->isTop());
    CHECK(bottom->isBottom());
    CHECK(
        take(state.join(GF2AffineRelation::bottom(sig)))
        == mlir::ChangeResult::NoChange);
    CHECK(llvm::failed(state.join(GF2AffineRelation::top(signature(0, 0)))));
}

TEST_CASE("Affine phase joint growth preserves XOR and historical contexts")
{
    Types types;
    auto sig = signature(2, 2);
    auto identity = take(GF2AffineRelation::identity(sig));
    auto swapped = exchange(sig);
    State state(types.point());
    changed(state.join(identity));
    auto original = state.getRelation();
    CHECK(state.getRelation() == original);
    CHECK(
        take(original->proveEqual(variable(sig, 0), variable(sig, 2)))
        == PredicateProof::Proven);
    auto normal = take(original->normalize(variable(sig, 0)));
    CHECK(changed(state.join(swapped)));
    CHECK(state.getRelation() != original);
    auto current = state.getRelation();

    CHECK(
        take(current->proveEqual(variable(sig, 0), variable(sig, 2)))
        == PredicateProof::NotProven);
    CHECK(
        take(current->proveZero(parity(sig, {0, 1, 2, 3})))
        == PredicateProof::Proven);
    CHECK(take(current->project({0, 1}, {0})).isTop());
    CHECK(take(current->project({0, 1}, {1})).isTop());
    for (unsigned point = 0; point < 16; ++point) {
        CHECK(
            contains(*current, point)
            == gf2_test::satisfies({0b1111}, 4, point));
        if (contains(identity, point) || contains(swapped, point))
            CHECK(contains(*current, point));
    }
    CHECK_FALSE(changed(state.join(identity)));
    CHECK_FALSE(changed(state.join(swapped)));
    CHECK(state.getRelation() == current);
    CHECK(take(original->normalize(variable(sig, 0))) == normal);
    CHECK(take(current->normalize(variable(sig, 0))) != normal);

    State reverse(types.point());
    changed(reverse.join(swapped));
    changed(reverse.join(identity));
    CHECK(*reverse.getRelation() == *state.getRelation());

    // Restricting after hull admits outputs neither restricted arm admits.
    auto equalInputs = parity(sig, {0, 1});
    auto restrictedIdentity = take(identity.restrict({equalInputs}));
    auto restrictedExchange = take(swapped.restrict({equalInputs}));
    CHECK(restrictedIdentity == restrictedExchange);
    auto beforeHull = take(restrictedIdentity.join(restrictedExchange));
    auto afterHull = take(current->restrict({equalInputs}));
    CHECK(
        take(beforeHull.proveEqual(variable(sig, 0), variable(sig, 2)))
        == PredicateProof::Proven);
    CHECK(
        take(afterHull.proveEqual(variable(sig, 0), variable(sig, 2)))
        == PredicateProof::NotProven);
}

TEST_CASE("Affine phase alignment preserves semantic identity across renaming")
{
    Types types;
    auto target = signature(2, 2);
    auto source = signature(2, 2);
    auto original = take(GF2AffineRelation::identity(target));
    auto form = take(GF2AffineRelation::identity(source)).toGenerators();
    llvm::SmallVector<mlir::quantum::gf2::Vector> directions(
        form.getDirections());
    directions.push_back(directions.front());
    std::reverse(directions.begin(), directions.end());
    auto redundant = GF2AffineRelation::fromGenerators(take(
        AffineGeneratorForm::create(source, *form.getBasePoint(), directions)));
    State state(types.point());
    changed(state.join(original));
    auto snapshot = state.getRelation();
    CHECK(llvm::failed(state.join(redundant)));
    CHECK_FALSE(changed(state.join(
        take(alignAffinePhaseRelation(redundant, target, {1, 0}, {1, 0})))));
    CHECK(state.getRelation() == snapshot);
    CHECK(
        llvm::failed(
            alignAffinePhaseRelation(redundant, target, {0, 0}, {0, 1})));
    CHECK(
        llvm::failed(alignAffinePhaseRelation(
            GF2AffineRelation::bottom(source),
            target,
            {0, 1},
            {2, 0})));
    CHECK(
        llvm::failed(
            alignAffinePhaseRelation(redundant, signature(1, 2), {0}, {0, 1})));
    CHECK(
        llvm::failed(alignAffinePhaseRelation(redundant, target, {0}, {0, 1})));
    CHECK(state.getRelation() == snapshot);
    CHECK(take(alignAffinePhaseRelation(
                   GF2AffineRelation::bottom(source),
                   target,
                   {0, 1},
                   {0, 1}))
              .isBottom());
    CHECK(target.getEnvironment().getNumSymbols() == 4);
    CHECK(source.getEnvironment().getNumSymbols() == 4);
}

TEST_CASE("Affine phase tuple updates are atomic and retain immutable contexts")
{
    Types types;
    mlir::Block block;
    auto location = mlir::UnknownLoc::get(&types.context);
    auto a = block.addArgument(types.qubit(), location);
    auto classical =
        block.addArgument(mlir::Float64Type::get(&types.context), location);
    auto b = block.addArgument(types.qubit(), location);
    auto sig = signature(2, 2);
    auto identity = std::make_shared<const GF2AffineRelation>(
        take(GF2AffineRelation::identity(sig)));
    AffinePhaseAnalysisStorage storage;
    llvm::SmallVector<AffineQuantumValueState> values{
        {a, {storage.intern(variable(sig, 2))}},
        {b, {storage.intern(variable(sig, 3))}}
    };
    llvm::SmallVector<mlir::Value> outputs{a, classical, b};
    AffinePhaseLattice state(types.point());
    state.prepareBindings({values[1]});
    CHECK_FALSE(state.isInitialized());
    CHECK(state.lookup(a) == nullptr);
    CHECK(state.getBindings()[0].lanes == values[1].lanes);
    CHECK(llvm::failed(state.join(identity, outputs, {values[0]})));
    CHECK_FALSE(state.isInitialized());
    CHECK(
        take(state.join(identity, outputs, values))
        == mlir::ChangeResult::Change);
    CHECK(state.getContext() == identity);
    CHECK(state.lookup(a)->lanes == values[0].lanes);
    CHECK(state.lookup(b)->lanes == values[1].lanes);
    CHECK(state.lookup(classical) == nullptr);

    auto top =
        std::make_shared<const GF2AffineRelation>(GF2AffineRelation::top(sig));
    auto rebound = values;
    rebound[1].lanes = {storage.intern(variable(sig, 2))};
    CHECK(llvm::failed(state.join(top, outputs, rebound)));
    CHECK(llvm::failed(state.join(top, outputs, {values[0]})));
    CHECK(state.getContext() == identity);
    CHECK(state.lookup(b)->lanes == values[1].lanes);
    CHECK(
        take(state.join(
            std::make_shared<const GF2AffineRelation>(*identity),
            outputs,
            values))
        == mlir::ChangeResult::NoChange);
    CHECK(state.getContext() == identity);
    CHECK(take(state.join(top, outputs, values)) == mlir::ChangeResult::Change);
    CHECK(state.getContext()->isTop());
    CHECK(
        take(identity->proveEqual(variable(sig, 0), variable(sig, 2)))
        == PredicateProof::Proven);
    CHECK(
        take(state.getContext()->proveEqual(variable(sig, 0), variable(sig, 2)))
        == PredicateProof::NotProven);
    CHECK(llvm::failed(state.join({}, outputs, values)));
    CHECK(
        llvm::failed(state.join(
            std::make_shared<const GF2AffineRelation>(
                GF2AffineRelation::bottom(sig)),
            outputs,
            values)));
}

TEST_CASE(
    "Affine phase summary applications freshen joint choices and retain "
    "history")
{
    auto formal = signature(1, 2);
    // Both outputs share a local choice; the summary restricts its input to 0.
    auto summary = take(
        GF2AffineRelation::fromEquations(
            formal,
            {variable(formal, 0), parity(formal, {1, 2})}));
    auto caller = signature(2, 0);
    auto result = signature(2, 2);
    auto incoming = variable(caller, 0);
    auto history = take(
        GF2AffineRelation::fromEquations(caller, {parity(caller, {0, 1})}));
    auto first = take(summary.apply({incoming}, history, result));
    auto secondSignature = signature(2, 2);
    auto second = take(summary.apply({incoming}, history, secondSignature));
    REQUIRE(first.parameterization);
    REQUIRE(second.parameterization);
    CHECK_FALSE(
        first.parameterization->environment
        == second.parameterization->environment);
    CHECK(
        first.relation
        == take(
            alignAffinePhaseRelation(second.relation, result, {0, 1}, {0, 1})));
    CHECK(first.parameterization->localSymbols.size() == 1);
    CHECK(
        first.parameterization->outputs[0]
        == first.parameterization->outputs[1]);
    auto constraints = take(first.relation.project({0, 1}, {}));
    CHECK(
        take(constraints.proveZero(variable(result, 0)))
        == PredicateProof::Proven);
    CHECK(
        take(constraints.proveZero(variable(result, 1)))
        == PredicateProof::Proven);
    for (unsigned point = 0; point < 16; ++point)
        CHECK(
            contains(first.relation, point)
            == (((point & 3) == 0)
                && (((point >> 2) & 1) == ((point >> 3) & 1))));
    // A second invocation retains the first outputs as caller history.
    auto sequential = signature(4, 2);
    auto next =
        take(summary.apply({variable(result, 0)}, first.relation, sequential));
    for (unsigned point = 0; point < 64; ++point)
        CHECK(
            contains(next.relation, point)
            == (((point & 3) == 0) && (((point >> 2) & 1) == ((point >> 3) & 1))
                && (((point >> 4) & 1) == ((point >> 5) & 1))));
    CHECK(contains(next.relation, 0b110000));
    CHECK(contains(next.relation, 0b001100));
    const auto &joint = next.relation;
    CHECK(
        take(joint.proveEqual(variable(sequential, 4), variable(sequential, 5)))
        == PredicateProof::Proven);
    CHECK(
        take(joint.proveEqual(variable(sequential, 2), variable(sequential, 4)))
        == PredicateProof::NotProven);
    CHECK(sequential.getEnvironment().getNumSymbols() == 6);
    CHECK(caller.getEnvironment().getNumSymbols() == 2);
    CHECK(formal.getEnvironment().getNumSymbols() == 3);
}

TEST_CASE("Affine phase anchored iteration keeps a finite entry interface")
{
    Types types;
    auto sig = signature(1, 1);
    State closure(types.point());
    changed(closure.join(take(GF2AffineRelation::identity(sig))));
    size_t changes = 0;
    for (size_t iteration = 0; iteration < 8; ++iteration) {
        // A fresh formal scope models iteration-local H support.
        auto body = GF2AffineRelation::top(signature(1, 1));
        auto next = take(closure.getRelation()->compose(body, sig));
        if (changed(closure.join(next))) ++changes;
        CHECK(closure.getRelation()->getSignature() == sig);
        CHECK(sig.getEnvironment().getNumSymbols() == 2);
    }
    CHECK(changes == 1);
    CHECK(closure.getRelation()->isTop());
    auto caller = signature(1, 0);
    auto entryZero =
        take(GF2AffineRelation::fromEquations(caller, {variable(caller, 0)}));
    auto applied = take(
        closure.getRelation()->apply({variable(caller, 0)}, entryZero, sig));
    CHECK(contains(applied.relation, 0));
    CHECK(contains(applied.relation, 2));
    CHECK_FALSE(contains(applied.relation, 1));
    CHECK_FALSE(contains(applied.relation, 3));
}

TEST_CASE("Affine phase edges validate classical ports before flattening lanes")
{
    Types types;
    auto f64 = mlir::Float64Type::get(&types.context);
    auto i1 = mlir::IntegerType::get(&types.context, 1);
    llvm::SmallVector<mlir::Type> source{
        f64,
        types.qubit(2),
        i1,
        types.qubit()};
    llvm::SmallVector<mlir::Type> target{
        types.qubit(),
        i1,
        types.qubit(2),
        f64};
    auto edge =
        take(AffinePhaseEdgeMapping::create(source, target, {3, 2, 1, 0}));
    CHECK(edge.getNumSourceLanes() == 3);
    CHECK(edge.getSourcePorts() == llvm::ArrayRef<size_t>({3, 2, 1, 0}));
    CHECK(edge.getSourceLanes() == llvm::ArrayRef<size_t>({2, 0, 1}));
    auto sig = signature(3, 0);
    AffinePhaseAnalysisStorage storage;
    AffineLaneTuple input;
    for (size_t lane = 0; lane < 3; ++lane)
        input.push_back(storage.intern(variable(sig, lane)));
    CHECK(
        take(edge.map(input)) == AffineLaneTuple{input[2], input[0], input[1]});
    CHECK(
        llvm::failed(
            AffinePhaseEdgeMapping::create(source, target, {3, 0, 1, 2})));
    CHECK(
        llvm::failed(
            AffinePhaseEdgeMapping::create(source, target, {3, 2, 1})));
    CHECK(
        llvm::failed(
            AffinePhaseEdgeMapping::create(source, target, {4, 2, 1, 0})));
    CHECK(llvm::failed(edge.map({input[0]})));
    CHECK(llvm::failed(edge.map({input[0], {}, input[2]})));
    CHECK(
        llvm::failed(edge.map(
            {storage.intern(variable(signature(1, 0), 0)),
             input[1],
             input[2]})));
    CHECK(
        llvm::failed(
            AffinePhaseEdgeMapping::create(
                {mlir::NoneType::get(&types.context)},
                {},
                {})));
    auto empty = take(AffinePhaseEdgeMapping::create({f64}, {f64}, {0}));
    CHECK(take(empty.map({})).empty());
}

TEST_CASE(
    "Affine phase formal while edges retain captures and before-exit effects")
{
    Types types;
    auto f64 = mlir::Float64Type::get(&types.context);
    auto i1 = mlir::IntegerType::get(&types.context, 1);
    llvm::SmallVector<mlir::Type> u{i1, types.qubit(), f64};
    llvm::SmallVector<mlir::Type> v{types.qubit(2), f64, i1};
    auto toAfter = take(AffinePhaseEdgeMapping::create(v, v, {0, 1, 2}));
    auto toResult =
        take(AffinePhaseEdgeMapping::create(v, {f64, types.qubit(2)}, {1, 0}));
    auto backedge = take(
        AffinePhaseEdgeMapping::create({types.qubit(), f64, i1}, u, {2, 0, 1}));
    CHECK(toAfter.getSourceLanes() == toResult.getSourceLanes());
    CHECK(backedge.getNumSourceLanes() == 1);
    CHECK(backedge.getSourceLanes() == llvm::ArrayRef<size_t>({0}));
    // Appended capture/history ports map explicitly on each exclusive edge.
    auto captured = take(
        AffinePhaseEdgeMapping::create(
            {types.qubit(), f64, types.qubit()},
            {types.qubit(), types.qubit()},
            {0, 2}));
    CHECK(captured.getSourceLanes() == llvm::ArrayRef<size_t>({0, 1}));
    auto thenEdge = take(
        AffinePhaseEdgeMapping::create({types.qubit()}, {types.qubit()}, {0}));
    auto elseEdge = take(
        AffinePhaseEdgeMapping::create({types.qubit()}, {types.qubit()}, {0}));
    auto capturedSig = signature(1, 0);
    AffinePhaseAnalysisStorage storage;
    AffineLaneTuple capture{storage.intern(variable(capturedSig, 0))};
    CHECK(take(thenEdge.map(capture)) == capture);
    CHECK(take(elseEdge.map(capture)) == capture);
    auto before = signature(1, 2);
    auto beforeExit = take(
        GF2AffineRelation::fromEquations(
            before,
            {parity(before, {0, 1}, true), parity(before, {0, 2})}));
    auto caller = signature(1, 0);
    auto result = signature(1, 2);
    auto zeroTrips = take(beforeExit.apply(
        {variable(caller, 0)},
        GF2AffineRelation::top(caller),
        result));
    for (unsigned point = 0; point < 8; ++point)
        CHECK(
            contains(zeroTrips.relation, point)
            == ((((point >> 1) & 1) != (point & 1))
                && (((point >> 2) & 1) == (point & 1))));
}
