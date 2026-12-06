//===---- QASM2ASTBuilder.h -  OpenQASM 2.0 AST Builder
//------------------===//
//
// @author  Lars Schütze (lars.schuetze@tu-dresden.de)
//===----------------------------------------------------------------------===//

#ifndef QUANTUM_MLIR_FRONTEND_QASM_QASM2_QASM2ASTBUILDER_H
#define QUANTUM_MLIR_FRONTEND_QASM_QASM2_QASM2ASTBUILDER_H

#include "qasm/ast/QASMAST.h"
#include "qasm/parsing/QASMIncludeResolver.h"
#include "qasm/qasm2/generated/qasm2ParserBaseVisitor.h"

#include <any>
#include <llvm/ADT/StringRef.h>

namespace quantum::frontend::qasm2 {

class QASM2ASTBuilder final : public qasm2ParserBaseVisitor {
public:
    /// The context owns the unit and all nodes produced during traversal.
    QASM2ASTBuilder(
        ast::ASTContext &context,
        ast::CompilationUnit &unit,
        QASMIncludeResolver &includeResolver);

    bool failed() const { return hadError; }

    std::any visitProgram(qasm2Parser::ProgramContext* ctx) override;

    std::any visitScope(qasm2Parser::ScopeContext* ctx) override;

    std::any
    visitIncludeStatement(qasm2Parser::IncludeStatementContext* ctx) override;

    std::any visitVersion(qasm2Parser::VersionContext* ctx) override;

    std::any
    visitLiteralExpression(qasm2Parser::LiteralExpressionContext* ctx) override;

    std::any visitOldStyleDeclarationStatement(
        qasm2Parser::OldStyleDeclarationStatementContext* ctx) override;

    std::any
    visitGateCallStatement(qasm2Parser::GateCallStatementContext* ctx) override;

    std::any visitMeasureArrowAssignmentStatement(
        qasm2Parser::MeasureArrowAssignmentStatementContext* ctx) override;

    std::any
    visitResetStatement(qasm2Parser::ResetStatementContext* ctx) override;

    std::any
    visitBarrierStatement(qasm2Parser::BarrierStatementContext* ctx) override;

    std::any
    visitGateStatement(qasm2Parser::GateStatementContext* ctx) override;

    std::any visitOpaqueDeclarationStatement(
        qasm2Parser::OpaqueDeclarationStatementContext* ctx) override;

    std::any visitIfStatement(qasm2Parser::IfStatementContext* ctx) override;

    std::any visitParenthesisExpression(
        qasm2Parser::ParenthesisExpressionContext* ctx) override;
    std::any
    visitUnaryExpression(qasm2Parser::UnaryExpressionContext* ctx) override;
    std::any
    visitPowerExpression(qasm2Parser::PowerExpressionContext* ctx) override;
    std::any visitMultiplicativeExpression(
        qasm2Parser::MultiplicativeExpressionContext* ctx) override;
    std::any visitAdditiveExpression(
        qasm2Parser::AdditiveExpressionContext* ctx) override;
    std::any
    visitCallExpression(qasm2Parser::CallExpressionContext* ctx) override;
    std::any
    visitExpressionList(qasm2Parser::ExpressionListContext* ctx) override;
    std::any
    visitIndexedIdentifier(qasm2Parser::IndexedIdentifierContext* ctx) override;
    std::any visitGateOperand(qasm2Parser::GateOperandContext* ctx) override;

private:
    std::any unimplemented(llvm::StringRef method);
    ast::Stmt* buildStatement(antlr4::ParserRuleContext* statement);
    ast::Expr* visitExpression(antlr4::ParserRuleContext* expression);

    ast::Expr* buildUnary(
        antlr4::ParserRuleContext* source,
        ast::Expr::Operator op,
        qasm2Parser::ExpressionContext* operand);
    ast::Expr* buildBinary(
        antlr4::ParserRuleContext* source,
        ast::Expr::Operator op,
        qasm2Parser::ExpressionContext* lhs,
        qasm2Parser::ExpressionContext* rhs);
    std::vector<ast::Expr*>
    buildArguments(qasm2Parser::ExpressionListContext* arguments);

    ast::ASTContext &context;
    ast::CompilationUnit &unit;
    QASMIncludeResolver &includeResolver;
    bool hadError = false;
};

} // namespace quantum::frontend::qasm2

#endif // QUANTUM_MLIR_FRONTEND_QASM_QASM2_QASM2ASTBUILDER_H
