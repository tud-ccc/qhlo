//===---- QASM3Visitor.h -  OpenQASM 3 Quantum Visitor ------------------===//
//
// @author  Lars Schütze (lars.schuetze@tu-dresden.de)
//===----------------------------------------------------------------------===//

#ifndef QUANTUM_MLIR_FRONTEND_QASM_QASM3_QASM3VISITOR_H
#define QUANTUM_MLIR_FRONTEND_QASM_QASM3_QASM3VISITOR_H

#include "QASMAST.h"
#include "QASMIncludeResolver.h"
#include "qasm3ParserBaseVisitor.h"

#include <any>
#include <llvm/ADT/StringRef.h>
#include <optional>

namespace quantum::frontend::qasm3 {

class QASM3Visitor final : public qasm3ParserBaseVisitor {
public:
    /// The context owns the unit and all nodes produced during traversal.
    QASM3Visitor(
        ast::ASTContext &context,
        ast::CompilationUnit &unit,
        QASMIncludeResolver &includeResolver);

    bool failed() const { return hadError; }

    std::any visitProgram(qasm3Parser::ProgramContext* ctx) override;

    std::any visitScope(qasm3Parser::ScopeContext* ctx) override;

    std::any visitIfStatement(qasm3Parser::IfStatementContext* ctx) override;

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

    std::any
    visitResetStatement(qasm3Parser::ResetStatementContext* ctx) override;

    std::any
    visitGateStatement(qasm3Parser::GateStatementContext* ctx) override;

    std::any
    visitGateCallStatement(qasm3Parser::GateCallStatementContext* ctx) override;

    std::any
    visitBarrierStatement(qasm3Parser::BarrierStatementContext* ctx) override;

private:
    std::any unimplemented(llvm::StringRef method);
    ast::Expr* buildExpression(antlr4::ParserRuleContext* expression);
    std::optional<ast::TypeSyntax>
    buildScalarType(qasm3Parser::ScalarTypeContext* scalar);

    ast::ASTContext &context;
    ast::CompilationUnit &unit;
    QASMIncludeResolver &includeResolver;
    bool hadError = false;
};

} // namespace quantum::frontend::qasm3

#endif // QUANTUM_MLIR_FRONTEND_QASM_QASM3_QASM3VISITOR_H
