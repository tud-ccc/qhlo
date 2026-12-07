//===---- QASM3ASTBuilder.h -  OpenQASM 3 AST Builder
//------------------===//
//
// @author  Lars Schütze (lars.schuetze@tu-dresden.de)
//===----------------------------------------------------------------------===//

#ifndef QUANTUM_MLIR_FRONTEND_QASM_QASM3_QASM3ASTBUILDER_H
#define QUANTUM_MLIR_FRONTEND_QASM_QASM3_QASM3ASTBUILDER_H

#include "qasm/ast/AST.h"
#include "qasm/parsing/IncludeResolver.h"
#include "qasm/qasm3/generated/qasm3ParserBaseVisitor.h"

#include <any>
#include <llvm/ADT/StringRef.h>
#include <optional>

namespace quantum::frontend::qasm3 {

class QASM3ASTBuilder final : public qasm3ParserBaseVisitor {
public:
    /// The context owns the unit and all nodes produced during traversal.
    QASM3ASTBuilder(
        ast::ASTContext &context,
        ast::CompilationUnit &unit,
        IncludeResolver &includeResolver);

    bool failed() const { return hadError; }

    std::any visitChildren(antlr4::tree::ParseTree* node) override;

    std::any visitProgram(qasm3Parser::ProgramContext* ctx) override;

    std::any visitScope(qasm3Parser::ScopeContext* ctx) override;

    std::any visitForStatement(qasm3Parser::ForStatementContext* ctx) override;

    std::any visitIfStatement(qasm3Parser::IfStatementContext* ctx) override;

    std::any
    visitSwitchStatement(qasm3Parser::SwitchStatementContext* ctx) override;

    std::any
    visitWhileStatement(qasm3Parser::WhileStatementContext* ctx) override;

    std::any
    visitIncludeStatement(qasm3Parser::IncludeStatementContext* ctx) override;

    std::any visitVersion(qasm3Parser::VersionContext* ctx) override;

    std::any visitQuantumDeclarationStatement(
        qasm3Parser::QuantumDeclarationStatementContext* ctx) override;

    std::any visitClassicalDeclarationStatement(
        qasm3Parser::ClassicalDeclarationStatementContext* ctx) override;

    std::any visitParenthesisExpression(
        qasm3Parser::ParenthesisExpressionContext* ctx) override;

    std::any
    visitLiteralExpression(qasm3Parser::LiteralExpressionContext* ctx) override;

    std::any
    visitMeasureExpression(qasm3Parser::MeasureExpressionContext* ctx) override;

    std::any visitMeasureArrowAssignmentStatement(
        qasm3Parser::MeasureArrowAssignmentStatementContext* ctx) override;

    std::any visitAssignmentStatement(
        qasm3Parser::AssignmentStatementContext* ctx) override;

    std::any visitConstDeclarationStatement(
        qasm3Parser::ConstDeclarationStatementContext* ctx) override;

    std::any visitAliasDeclarationStatement(
        qasm3Parser::AliasDeclarationStatementContext* ctx) override;

    std::any
    visitResetStatement(qasm3Parser::ResetStatementContext* ctx) override;

    std::any visitExpressionStatement(
        qasm3Parser::ExpressionStatementContext* ctx) override;

    std::any visitDefStatement(qasm3Parser::DefStatementContext* ctx) override;

    std::any
    visitReturnStatement(qasm3Parser::ReturnStatementContext* ctx) override;

    std::any
    visitGateStatement(qasm3Parser::GateStatementContext* ctx) override;

    std::any
    visitGateCallStatement(qasm3Parser::GateCallStatementContext* ctx) override;

    std::any
    visitBarrierStatement(qasm3Parser::BarrierStatementContext* ctx) override;

    std::any
    visitUnaryExpression(qasm3Parser::UnaryExpressionContext* ctx) override;
    std::any
    visitPowerExpression(qasm3Parser::PowerExpressionContext* ctx) override;
    std::any visitMultiplicativeExpression(
        qasm3Parser::MultiplicativeExpressionContext* ctx) override;
    std::any visitAdditiveExpression(
        qasm3Parser::AdditiveExpressionContext* ctx) override;
    std::any
    visitCallExpression(qasm3Parser::CallExpressionContext* ctx) override;
    std::any
    visitExpressionList(qasm3Parser::ExpressionListContext* ctx) override;
    std::any
    visitIndexedIdentifier(qasm3Parser::IndexedIdentifierContext* ctx) override;
    std::any visitGateOperand(qasm3Parser::GateOperandContext* ctx) override;
    std::any visitBitshiftExpression(
        qasm3Parser::BitshiftExpressionContext* ctx) override;
    std::any visitComparisonExpression(
        qasm3Parser::ComparisonExpressionContext* ctx) override;
    std::any visitEqualityExpression(
        qasm3Parser::EqualityExpressionContext* ctx) override;
    std::any visitBitwiseAndExpression(
        qasm3Parser::BitwiseAndExpressionContext* ctx) override;
    std::any visitBitwiseOrExpression(
        qasm3Parser::BitwiseOrExpressionContext* ctx) override;
    std::any visitBitwiseXorExpression(
        qasm3Parser::BitwiseXorExpressionContext* ctx) override;
    std::any visitLogicalAndExpression(
        qasm3Parser::LogicalAndExpressionContext* ctx) override;
    std::any visitLogicalOrExpression(
        qasm3Parser::LogicalOrExpressionContext* ctx) override;
    std::any
    visitIndexExpression(qasm3Parser::IndexExpressionContext* ctx) override;
    std::any
    visitCastExpression(qasm3Parser::CastExpressionContext* ctx) override;
    std::any visitDurationofExpression(
        qasm3Parser::DurationofExpressionContext* ctx) override;
    std::any
    visitAliasExpression(qasm3Parser::AliasExpressionContext* ctx) override;
    std::any visitDeclarationExpression(
        qasm3Parser::DeclarationExpressionContext* ctx) override;
    std::any visitQuantumCallExpression(
        qasm3Parser::QuantumCallExpressionContext* ctx) override;
    std::any
    visitRangeExpression(qasm3Parser::RangeExpressionContext* ctx) override;
    std::any
    visitSetExpression(qasm3Parser::SetExpressionContext* ctx) override;
    std::any visitArrayLiteral(qasm3Parser::ArrayLiteralContext* ctx) override;

private:
    std::any unimplemented(llvm::StringRef method);
    ast::Stmt* buildStatement(antlr4::ParserRuleContext* statement);
    ast::Expr* visitExpression(antlr4::ParserRuleContext* expression);

    ast::Expr* buildUnary(
        antlr4::ParserRuleContext* source,
        ast::Expr::Operator op,
        qasm3Parser::ExpressionContext* operand);
    ast::Expr* buildBinary(
        antlr4::ParserRuleContext* source,
        ast::Expr::Operator op,
        qasm3Parser::ExpressionContext* lhs,
        qasm3Parser::ExpressionContext* rhs);
    std::vector<ast::Expr*>
    buildArguments(qasm3Parser::ExpressionListContext* arguments);
    ast::Expr*
    buildIndex(ast::Expr* base, qasm3Parser::IndexOperatorContext* index);
    std::optional<ast::TypeSyntax> buildArrayType(
        qasm3Parser::ScalarTypeContext* element,
        qasm3Parser::ExpressionListContext* dimensions);

    std::optional<ast::TypeSyntax>
    buildQubitType(qasm3Parser::QubitTypeContext* qubit);

    ast::Stmt* buildParameter(qasm3Parser::ArgumentDefinitionContext* argument);

    std::optional<ast::TypeSyntax>
    buildScalarType(qasm3Parser::ScalarTypeContext* scalar);

    ast::ASTContext &context;
    ast::CompilationUnit &unit;
    IncludeResolver &includeResolver;
    bool hadError = false;
};

} // namespace quantum::frontend::qasm3

#endif // QUANTUM_MLIR_FRONTEND_QASM_QASM3_QASM3ASTBUILDER_H
