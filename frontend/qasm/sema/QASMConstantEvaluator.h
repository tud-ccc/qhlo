//===---- QASMConstantEvaluator.h - QASM Constant Evaluation ------------===//
//
// @author  Lars Schütze (lars.schuetze@tu-dresden.de)
//===----------------------------------------------------------------------===//

#ifndef QUANTUM_MLIR_FRONTEND_QASM_SEMA_QASMCONSTANTEVALUATOR_H
#define QUANTUM_MLIR_FRONTEND_QASM_SEMA_QASMCONSTANTEVALUATOR_H

#include "qasm/ast/QASMAST.h"

#include <functional>
#include <llvm/ADT/APFloat.h>
#include <llvm/ADT/APInt.h>
#include <llvm/ADT/DenseMap.h>
#include <llvm/ADT/SmallPtrSet.h>
#include <llvm/ADT/Twine.h>

namespace quantum::frontend {

class QASMConstantEvaluator {
    std::function<void(llvm::SMLoc, const llvm::Twine &)> diagnose;
    std::function<ast::Type*(ast::TypeSyntax &, llvm::SMLoc)> resolveType;
    llvm::DenseMap<ast::Symbol*, llvm::APInt> constants;
    llvm::SmallPtrSet<ast::Symbol*, 8> evaluating;

    static llvm::APInt normalize(llvm::APInt value);
    std::optional<unsigned> bitWidth(uint64_t width, llvm::SMLoc location);
    std::optional<llvm::APInt> multiply(
        const llvm::APInt &lhs,
        const llvm::APInt &rhs,
        llvm::SMLoc location);
    std::optional<llvm::APInt> evaluateBinary(
        ast::Expr::Operator op,
        ast::Expr* lhs,
        ast::Expr* rhs,
        llvm::SMLoc location);
    static std::optional<llvm::APInt>
    normalizeOperation(ast::Expr &expression, std::optional<llvm::APInt> value);
    std::optional<llvm::APInt>
    evaluate(ast::Expr &expression, ast::Expr::Literal &node);
    std::optional<llvm::APInt>
    evaluate(ast::Expr &expression, ast::Expr::Name &node);
    std::optional<llvm::APInt>
    evaluate(ast::Expr &expression, ast::Expr::Unary &node);
    std::optional<llvm::APInt>
    evaluate(ast::Expr &expression, ast::Expr::Binary &node);
    std::optional<llvm::APInt>
    evaluate(ast::Expr &expression, ast::Expr::Cast &node);
    std::optional<llvm::APInt>
    evaluate(ast::Expr &expression, ast::Expr::Call &node);
    template<typename Node>
    std::optional<llvm::APInt> evaluate(ast::Expr &expression, Node &)
    {
        diagnose(
            expression.source.Start,
            "unsupported compile-time integer size expression");
        return std::nullopt;
    }
    static bool
    supports(const ast::Expr &expression, const ast::Expr::Literal &node);
    static bool
    supports(const ast::Expr &expression, const ast::Expr::Name &node);
    static bool
    supports(const ast::Expr &expression, const ast::Expr::Unary &node);
    static bool
    supports(const ast::Expr &expression, const ast::Expr::Binary &node);
    static bool
    supports(const ast::Expr &expression, const ast::Expr::Cast &node);
    static bool
    supports(const ast::Expr &expression, const ast::Expr::Call &node);
    template<typename Node>
    static bool supports(const ast::Expr &, const Node &)
    { return false; }

public:
    QASMConstantEvaluator(
        std::function<void(llvm::SMLoc, const llvm::Twine &)> diagnose,
        std::function<ast::Type*(ast::TypeSyntax &, llvm::SMLoc)> resolveType)
            : diagnose(std::move(diagnose)),
              resolveType(std::move(resolveType))
    {}

    std::optional<llvm::APInt> evaluateInteger(ast::Expr &expression);
    std::optional<uint64_t> evaluateSize(ast::Expr &expression);
    std::optional<llvm::APFloat> floatingLiteral(ast::Expr &expression);
    static bool canEvaluateInteger(const ast::Expr &expression);
};

} // namespace quantum::frontend

#endif // QUANTUM_MLIR_FRONTEND_QASM_SEMA_QASMCONSTANTEVALUATOR_H
