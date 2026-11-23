/// Tests joint state and interface contracts for solver migration.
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
using mlir::quantum::AffinePhaseRelationState;
using mlir::quantum::AffinePhaseValueBundle;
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

using State = AffinePhaseRelationState;

template<typename T>
T take(llvm::FailureOr<T> result)
{
    REQUIRE(llvm::succeeded(result));
    return std::move(*result);
}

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
    Types() { context.loadDialect<mlir::quantum::QuantumDialect>(); }
    mlir::Type qubit(size_t width = 1)
    { return mlir::quantum::QubitType::get(&context, width); }
};

} // namespace

TEST_CASE("Affine phase joint state separates initialization bottom and top")
{
    auto sig = signature(1, 1);
    State state(sig);
    CHECK_FALSE(state.isInitialized());
    CHECK(state.getRelation() == nullptr);
    CHECK(state.getVersion() == 0);
    CHECK(llvm::failed(state.publish()));
    CHECK(take(state.join(GF2AffineRelation::bottom(sig))));
    REQUIRE(state.getRelation());
    CHECK(state.getRelation()->isBottom());
    CHECK(state.getVersion() == 1);
    auto bottom = take(state.publish());
    CHECK(
        take(bottom->relation.proveEqual(variable(sig, 0), variable(sig, 0)))
        == PredicateProof::Unreachable);
    CHECK_FALSE(take(state.join(GF2AffineRelation::bottom(sig))));
    CHECK(state.isCurrent(bottom));
    CHECK(take(state.join(GF2AffineRelation::top(sig))));
    CHECK(state.getRelation()->isTop());
    CHECK_FALSE(state.isCurrent(bottom));
    CHECK_FALSE(take(state.join(GF2AffineRelation::bottom(sig))));
    CHECK_FALSE(take(state.join(GF2AffineRelation::top(sig))));
    CHECK(state.getVersion() == 2);
    State other(sig);
    take(other.join(*state.getRelation()));
    CHECK_FALSE(other.isCurrent(take(state.publish())));

    auto empty = signature(0, 0);
    State zeroDimensional(empty);
    take(zeroDimensional.join(GF2AffineRelation::bottom(empty)));
    auto unreachable = take(zeroDimensional.publish());
    take(zeroDimensional.join(GF2AffineRelation::top(empty)));
    CHECK_FALSE(zeroDimensional.isCurrent(unreachable));
    CHECK(contains(*zeroDimensional.getRelation(), 0));
}

TEST_CASE("Affine phase joint chains have finite monotone growth")
{
    auto sig = signature(2, 0);
    State state(sig);
    llvm::SmallVector<GF2AffineRelation> chain{
        GF2AffineRelation::bottom(sig),
        take(
            GF2AffineRelation::fromEquations(
                sig,
                {variable(sig, 0), variable(sig, 1)})),
        take(GF2AffineRelation::fromEquations(sig, {variable(sig, 1)})),
        GF2AffineRelation::top(sig)};
    for (size_t stage = 0; stage < chain.size(); ++stage) {
        CHECK(take(state.join(chain[stage])));
        CHECK(state.getVersion() == stage + 1);
        for (size_t earlier = 0; earlier <= stage; ++earlier) {
            CHECK_FALSE(take(state.join(chain[earlier])));
            for (unsigned point = 0; point < 4; ++point)
                if (contains(chain[earlier], point))
                    CHECK(contains(*state.getRelation(), point));
        }
    }
    CHECK(state.getVersion() == sig.getNumCoordinates() + 2);
    State equivalent(sig);
    take(equivalent.join(GF2AffineRelation::bottom(sig)));
    auto snapshot = take(equivalent.publish());
    State independent(sig);
    take(independent.join(GF2AffineRelation::bottom(sig)));
    auto other = take(independent.publish());
    CHECK(other->version == snapshot->version);
    CHECK_FALSE(equivalent.isCurrent(other));
    CHECK_FALSE(independent.isCurrent(snapshot));
}

TEST_CASE("Affine phase relation snapshots survive their owner")
{
    mlir::quantum::AffinePhaseRelationSnapshotRef retained;
    std::weak_ptr<const mlir::quantum::AffinePhaseRelationSnapshot> weak;
    {
        auto sig = signature(1, 1);
        State state(sig);
        take(state.join(take(GF2AffineRelation::identity(sig))));
        retained = take(state.publish());
        weak = retained;
    }
    CHECK_FALSE(weak.expired());
    const auto &sig = retained->relation.getSignature();
    CHECK(
        take(retained->relation.proveEqual(variable(sig, 0), variable(sig, 1)))
        == PredicateProof::Proven);
    retained.reset();
    CHECK(weak.expired());
}

TEST_CASE("Affine phase joint growth preserves XOR and invalidates versions")
{
    auto sig = signature(2, 2);
    auto identity = take(GF2AffineRelation::identity(sig));
    auto swapped = exchange(sig);
    State state(sig);
    take(state.join(identity));
    auto original = take(state.publish());
    CHECK(take(state.publish()) == original);
    CHECK(
        take(original->relation.proveEqual(variable(sig, 0), variable(sig, 2)))
        == PredicateProof::Proven);
    auto normal = take(original->relation.normalize(variable(sig, 0)));
    CHECK(take(state.join(swapped)));
    CHECK_FALSE(state.isCurrent(original));
    auto current = take(state.publish());
    CHECK(current->version == original->version + 1);
    CHECK(
        take(current->relation.proveEqual(variable(sig, 0), variable(sig, 2)))
        == PredicateProof::NotProven);
    CHECK(
        take(current->relation.proveZero(parity(sig, {0, 1, 2, 3})))
        == PredicateProof::Proven);
    CHECK(take(current->relation.project({0, 1}, {0})).isTop());
    CHECK(take(current->relation.project({0, 1}, {1})).isTop());
    for (unsigned point = 0; point < 16; ++point) {
        CHECK(
            contains(current->relation, point)
            == gf2_test::satisfies({0b1111}, 4, point));
        if (contains(identity, point) || contains(swapped, point))
            CHECK(contains(current->relation, point));
    }
    CHECK_FALSE(take(state.join(identity)));
    CHECK_FALSE(take(state.join(swapped)));
    CHECK(state.isCurrent(current));
    CHECK(take(original->relation.normalize(variable(sig, 0))) == normal);
    CHECK(take(current->relation.normalize(variable(sig, 0))) != normal);

    State reverse(sig);
    take(reverse.join(swapped));
    take(reverse.join(identity));
    CHECK(*reverse.getRelation() == *state.getRelation());

    // Restricting after hull admits outputs neither restricted arm admits.
    auto equalInputs = parity(sig, {0, 1});
    auto restrictedIdentity = take(identity.restrict({equalInputs}));
    auto restrictedExchange = take(swapped.restrict({equalInputs}));
    CHECK(restrictedIdentity == restrictedExchange);
    auto beforeHull = take(restrictedIdentity.join(restrictedExchange));
    auto afterHull = take(current->relation.restrict({equalInputs}));
    CHECK(
        take(beforeHull.proveEqual(variable(sig, 0), variable(sig, 2)))
        == PredicateProof::Proven);
    CHECK(
        take(afterHull.proveEqual(variable(sig, 0), variable(sig, 2)))
        == PredicateProof::NotProven);
}

TEST_CASE("Affine phase alignment preserves semantic versions across renaming")
{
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
    State state(target);
    take(state.join(original));
    auto snapshot = take(state.publish());
    CHECK(llvm::failed(state.join(redundant)));
    CHECK_FALSE(take(state.join(
        take(alignAffinePhaseRelation(redundant, target, {1, 0}, {1, 0})))));
    CHECK(state.isCurrent(snapshot));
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
    CHECK(state.isCurrent(snapshot));
    CHECK(take(alignAffinePhaseRelation(
                   GF2AffineRelation::bottom(source),
                   target,
                   {0, 1},
                   {0, 1}))
              .isBottom());
    CHECK(target.getEnvironment().getNumSymbols() == 4);
    CHECK(source.getEnvironment().getNumSymbols() == 4);
}

TEST_CASE("Affine phase bundles publish complete correlated tuples")
{
    Types types;
    mlir::Block block;
    auto location = mlir::UnknownLoc::get(&types.context);
    auto first = block.addArgument(types.qubit(), location);
    auto second = block.addArgument(types.qubit(), location);
    auto sig = signature(2, 2);
    State state(sig);
    take(state.join(
        take(take(GF2AffineRelation::identity(sig)).join(exchange(sig)))));
    auto snapshot = take(state.publish());
    AffinePhaseAnalysisStorage storage;
    llvm::SmallVector<AffineQuantumValueState> values{
        { first, {storage.intern(variable(sig, 2))}},
        {second, {storage.intern(variable(sig, 3))}}
    };
    llvm::SmallVector<mlir::Value> outputs{first, second};
    auto bundle =
        take(AffinePhaseValueBundle::create(snapshot, outputs, values));
    CHECK(bundle->getContext() == snapshot);
    CHECK(bundle->getContext()->version == state.getVersion());
    CHECK(bundle->lookup(first)->lanes == values[0].lanes);
    CHECK(bundle->lookup(second)->lanes == values[1].lanes);
    CHECK(bundle->lookup({}) == nullptr);
    auto classical =
        block.addArgument(mlir::Float64Type::get(&types.context), location);
    CHECK(
        llvm::succeeded(
            AffinePhaseValueBundle::create(
                snapshot,
                {first, classical, second},
                values)));
    auto extended = sig.getEnvironment();
    auto unlisted = extended.addSymbol();
    auto wrongSymbol = values;
    wrongSymbol[1].lanes = {
        storage.intern(take(AffineExpr::variable(extended, unlisted)))};
    CHECK(
        llvm::failed(
            AffinePhaseValueBundle::create(snapshot, outputs, wrongSymbol)));
    CHECK(
        llvm::failed(
            AffinePhaseValueBundle::create(snapshot, outputs, {values[0]})));
    CHECK(
        llvm::failed(
            AffinePhaseValueBundle::create(
                snapshot,
                outputs,
                {values[1], values[0]})));
    auto invalid = values;
    invalid[1].lanes[0].reset();
    CHECK(
        llvm::failed(
            AffinePhaseValueBundle::create(snapshot, outputs, invalid)));
    invalid[1].lanes = {storage.intern(variable(signature(0, 1), 0))};
    CHECK(
        llvm::failed(
            AffinePhaseValueBundle::create(snapshot, outputs, invalid)));
    invalid[1].lanes = {};
    CHECK(
        llvm::failed(
            AffinePhaseValueBundle::create(snapshot, outputs, invalid)));
    CHECK(
        llvm::failed(
            AffinePhaseValueBundle::create(
                snapshot,
                {first, first},
                {values[0], values[0]})));
    CHECK(llvm::failed(AffinePhaseValueBundle::create({}, {}, {})));
    State bottom(sig);
    take(bottom.join(GF2AffineRelation::bottom(sig)));
    CHECK(
        llvm::failed(
            AffinePhaseValueBundle::create(take(bottom.publish()), {}, {})));
    auto external = bundle;
    take(state.join(GF2AffineRelation::top(sig)));
    CHECK_FALSE(state.isCurrent(external->getContext()));
    CHECK(
        take(external->getContext()->relation.proveZero(
            parity(sig, {0, 1, 2, 3})))
        == PredicateProof::Proven);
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
    State state(sequential);
    take(state.join(next.relation));
    Types types;
    mlir::Block outputs;
    auto location = mlir::UnknownLoc::get(&types.context);
    auto a = outputs.addArgument(types.qubit(), location);
    auto b = outputs.addArgument(types.qubit(), location);
    AffinePhaseAnalysisStorage storage;
    auto bundle = take(
        AffinePhaseValueBundle::create(
            take(state.publish()),
            {
                a,
                b
    },
            {{a, {storage.intern(variable(sequential, 4))}},
             {b, {storage.intern(variable(sequential, 5))}}}));
    const auto &joint = bundle->getContext()->relation;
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
    auto sig = signature(1, 1);
    State closure(sig);
    take(closure.join(take(GF2AffineRelation::identity(sig))));
    size_t changes = 0;
    for (size_t iteration = 0; iteration < 8; ++iteration) {
        // A fresh formal scope models iteration-local H support.
        auto body = GF2AffineRelation::top(signature(1, 1));
        auto next = take(closure.getRelation()->compose(body, sig));
        if (take(closure.join(next))) ++changes;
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
