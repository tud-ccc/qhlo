//===- GF2AffineRelation.h - Affine relation domain --------------*- C++
//-*-===//

#ifndef QUANTUM_MLIR_DIALECT_QUANTUM_ANALYSIS_AFFINE_GF2AFFINERELATION_H
#define QUANTUM_MLIR_DIALECT_QUANTUM_ANALYSIS_AFFINE_GF2AFFINERELATION_H

#include "quantum-mlir/Dialect/Quantum/Analysis/affine/AffineExpr.h"

#include <cstddef>
#include <llvm/ADT/ArrayRef.h>
#include <llvm/ADT/SmallVector.h>
#include <llvm/Support/LogicalResult.h>

namespace mlir::quantum::gf2 {

/// Fixed ordered interface over a subset of one symbolic environment. Inputs
/// precede outputs in the formal coordinate order. Each symbol may occur only
/// once; scope extension does not add coordinates to an existing signature.
class RelationSignature {
public:
    static llvm::FailureOr<RelationSignature> create(
        const SymbolEnvironment &environment,
        llvm::ArrayRef<size_t> inputSymbols,
        llvm::ArrayRef<size_t> outputSymbols);

    const SymbolEnvironment &getEnvironment() const { return environment; }
    size_t getNumInputs() const { return numInputs; }
    size_t getNumOutputs() const { return symbols.size() - numInputs; }
    size_t getNumCoordinates() const { return symbols.size(); }
    llvm::ArrayRef<size_t> getSymbols() const { return symbols; }
    llvm::ArrayRef<size_t> getInputSymbols() const
    { return getSymbols().take_front(numInputs); }
    llvm::ArrayRef<size_t> getOutputSymbols() const
    { return getSymbols().drop_front(numInputs); }

    /// Compatibility requires the same scope and the same ordered partition.
    bool operator==(const RelationSignature &other) const;

private:
    RelationSignature(
        const SymbolEnvironment &environment,
        llvm::ArrayRef<size_t> inputSymbols,
        llvm::ArrayRef<size_t> outputSymbols);

    SymbolEnvironment environment;
    size_t numInputs;
    llvm::SmallVector<size_t> symbols;
};

/// Affine KS relation with canonical constraints. Public predicates are affine
/// expressions interpreted as equal to zero; no packed rows are exposed.
/// Every instance is initialized, including top and unreachable bottom.
/// Invalid dimensions, unlisted symbols, or incompatible scopes/signatures
/// return failure, whereas an inconsistent system successfully yields bottom.
class GF2AffineRelation {
public:
    static GF2AffineRelation top(const RelationSignature &signature);
    static GF2AffineRelation bottom(const RelationSignature &signature);
    /// Identity requires equally many input and output slots and pairs them
    /// by position, not by their environment symbol indices.
    static llvm::FailureOr<GF2AffineRelation>
    identity(const RelationSignature &signature);
    static llvm::FailureOr<GF2AffineRelation> fromEquations(
        const RelationSignature &signature,
        llvm::ArrayRef<AffineExpr> equations);

    const RelationSignature &getSignature() const { return signature; }
    bool isBottom() const { return unreachable; }
    bool isTop() const { return !unreachable && constraints.getNumRows() == 0; }
    size_t getNumConstraints() const { return constraints.getNumRows(); }
    /// Returns independent canonical equations in pivot order. Top has no
    /// equations; bottom has the single equation one = zero.
    llvm::SmallVector<AffineExpr> getConstraints() const;

    /// Point tuples use signature slot order, not environment symbol order.
    /// Arity is checked even for top and bottom, including empty tuples.
    llvm::FailureOr<bool>
    contains(llvm::ArrayRef<bool> inputs, llvm::ArrayRef<bool> outputs) const;

    llvm::FailureOr<GF2AffineRelation>
    intersect(const GF2AffineRelation &other) const;
    llvm::FailureOr<GF2AffineRelation> restrict(
        llvm::ArrayRef<AffineExpr> equations) const;

    /// Exact semantic equality for a fixed signature. Incompatible interfaces
    /// compare unequal; align them explicitly before comparison/intersection.
    bool operator==(const GF2AffineRelation &other) const;

private:
    GF2AffineRelation(
        const RelationSignature &signature,
        Matrix constraints,
        bool unreachable);
    static GF2AffineRelation
    canonicalize(const RelationSignature &signature, Matrix equations);

    RelationSignature signature;
    Matrix constraints;
    bool unreachable;
};

} // namespace mlir::quantum::gf2

#endif // QUANTUM_MLIR_DIALECT_QUANTUM_ANALYSIS_AFFINE_GF2AFFINERELATION_H
