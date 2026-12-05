//===---- QASM2Visitor.cpp -  OpenQASM 2.0 Quantum Visitor ----------------===//
//
// @author  Lars Schütze (lars.schuetze@tu-dresden.de)
//===----------------------------------------------------------------------===//

#include "QASM2Visitor.h"

#include "QASM2TranslationUnit.h"

#include <llvm/ADT/ScopeExit.h>
#include <llvm/ADT/Twine.h>

namespace quantum::frontend::qasm2 {

QASM2Visitor::QASM2Visitor(
    ast::ASTContext &context,
    ast::CompilationUnit &unit,
    QASMIncludeResolver &includeResolver)
        : context(context),
          unit(unit),
          includeResolver(includeResolver)
{}

std::any QASM2Visitor::unimplemented(llvm::StringRef method)
{
    // Pending visitors must not silently return an incomplete AST as success.
    if (!hadError) {
        const auto* buffer = context.sources.getMemoryBuffer(unit.sourceBuffer);
        context.sources.PrintMessage(
            llvm::SMLoc::getFromPointer(buffer->getBufferStart()),
            llvm::SourceMgr::DK_Error,
            "AST construction for " + method + " is not implemented");
    }
    hadError = true;
    return {};
}

ast::Expr* QASM2Visitor::visitExpression(antlr4::ParserRuleContext* expression)
{
    auto result = visit(expression);
    if (hadError) return nullptr;
    auto* value = std::any_cast<ast::Expr*>(&result);
    if (!value || !*value) {
        unimplemented("expression");
        return nullptr;
    }
    return *value;
}

ast::Expr* QASM2Visitor::buildUnary(
    antlr4::ParserRuleContext* source,
    ast::Expr::Operator op,
    qasm2Parser::ExpressionContext* operand)
{
    auto* value = visitExpression(operand);
    if (!value) return nullptr;
    return context.addExpr(
        ast::Expr{
            ast::Expr::Unary{op, value},
            getSourceRange(context.sources, unit.sourceBuffer, source)
    });
}

ast::Expr* QASM2Visitor::buildBinary(
    antlr4::ParserRuleContext* source,
    ast::Expr::Operator op,
    qasm2Parser::ExpressionContext* lhs,
    qasm2Parser::ExpressionContext* rhs)
{
    auto* left = visitExpression(lhs);
    if (!left) return nullptr;
    auto* right = visitExpression(rhs);
    if (!right) return nullptr;
    return context.addExpr(
        ast::Expr{
            ast::Expr::Binary{op, left, right},
            getSourceRange(context.sources, unit.sourceBuffer, source)
    });
}

std::vector<ast::Expr*>
QASM2Visitor::buildArguments(qasm2Parser::ExpressionListContext* arguments)
{
    std::vector<ast::Expr*> values;
    if (!arguments) return values;
    for (auto* argument : arguments->expression()) {
        auto* value = visitExpression(argument);
        if (!value) return {};
        values.push_back(value);
    }
    return values;
}

std::any QASM2Visitor::visitProgram(qasm2Parser::ProgramContext* ctx)
{
    visit(ctx->version());
    if (hadError) return {};

    for (auto* statement : ctx->statement()) {
        auto result = visit(statement);
        if (hadError) return {};
        unit.statements.push_back(std::any_cast<ast::Stmt*>(result));
    }
    return &unit;
}

std::any
QASM2Visitor::visitIncludeStatement(qasm2Parser::IncludeStatementContext* ctx)
{
    auto range = getSourceRange(context.sources, unit.sourceBuffer, ctx);
    auto spelling = ctx->StringLiteral()->getText();
    auto name = llvm::StringRef(spelling).drop_front().drop_back();
    auto filename = context.sources.getMemoryBuffer(unit.sourceBuffer)
                        ->getBufferIdentifier();
    auto resolved = includeResolver.resolve(name, filename);
    if (!resolved) {
        context.sources.PrintMessage(
            range.Start,
            llvm::SourceMgr::DK_Error,
            llvm::toString(resolved.takeError()));
        hadError = true;
        return {};
    }
    if (includeResolver.isSourceActive(resolved->filename)) {
        context.sources.PrintMessage(
            range.Start,
            llvm::SourceMgr::DK_Error,
            "recursive include '" + name + "'");
        hadError = true;
        return {};
    }

    auto* child = context.addUnit(
        unit.language,
        unit.version,
        llvm::MemoryBuffer::getMemBufferCopy(
            resolved->source,
            resolved->filename),
        range.Start);
    ParsedQASM2Source parsed(context.sources, child->sourceBuffer);
    if (parsed.failed()) {
        hadError = true;
        return {};
    }
    auto* tree = parsed.parseInclude();
    if (!tree || parsed.failed()) {
        hadError = true;
        return {};
    }

    includeResolver.enterSource(resolved->filename);
    llvm::scope_exit leaveSource([&] { includeResolver.leaveSource(); });
    QASM2Visitor visitor(context, *child, includeResolver);
    for (auto* statement : tree->statement()) {
        auto result = visitor.visit(statement);
        if (visitor.failed()) {
            hadError = true;
            return {};
        }
        child->statements.push_back(std::any_cast<ast::Stmt*>(result));
    }
    return context.addStmt(
        ast::Stmt{
            ast::Stmt::Include{name.str(), child},
            range
    });
}

std::any QASM2Visitor::visitVersion(qasm2Parser::VersionContext* ctx)
{
    unit.version = ctx->VersionSpecifier()->getText();
    return {};
}

std::any
QASM2Visitor::visitLiteralExpression(qasm2Parser::LiteralExpressionContext* ctx)
{
    auto range = getSourceRange(context.sources, unit.sourceBuffer, ctx);
    auto spelling = ctx->getText();
    if (ctx->Identifier() || ctx->PI())
        return context.addExpr(
            ast::Expr{ast::Expr::Name{std::move(spelling)}, range});

    auto kind = ctx->FloatLiteral() ? ast::Expr::LiteralKind::Real
                                    : ast::Expr::LiteralKind::Integer;
    return context.addExpr(
        ast::Expr{
            ast::Expr::Literal{kind, std::move(spelling)},
            range
    });
}

std::any QASM2Visitor::visitOldStyleDeclarationStatement(
    qasm2Parser::OldStyleDeclarationStatementContext* ctx)
{
    ast::TypeSyntax type;
    type.kind = ctx->QREG() ? ast::Type::Kind::Qubit : ast::Type::Kind::Bit;
    auto* literal = ctx->designator()->DecimalIntegerLiteral()->getSymbol();
    auto location = getSourceLocation(
        context.sources,
        unit.sourceBuffer,
        literal->getLine(),
        literal->getCharPositionInLine());
    auto end = llvm::SMLoc::getFromPointer(
        location.getPointer() + literal->getText().size());
    auto* size = context.addExpr(
        ast::Expr{
            ast::Expr::Literal{
                               ast::Expr::LiteralKind::Integer,
                               literal->getText()                  },
            llvm::SMRange{                       location, end}
    });
    type.dimensions.push_back(size);
    ast::Stmt::Declaration declaration{
        .kind = ast::SymbolKind::Variable,
        .name = ctx->Identifier()->getText(),
        .type = std::move(type)};
    return context.addStmt(
        ast::Stmt{
            std::move(declaration),
            getSourceRange(context.sources, unit.sourceBuffer, ctx)});
}

std::any
QASM2Visitor::visitGateCallStatement(qasm2Parser::GateCallStatementContext*)
{ return unimplemented("visitGateCallStatement"); }

std::any QASM2Visitor::visitMeasureArrowAssignmentStatement(
    qasm2Parser::MeasureArrowAssignmentStatementContext*)
{ return unimplemented("visitMeasureArrowAssignmentStatement"); }

std::any QASM2Visitor::visitResetStatement(qasm2Parser::ResetStatementContext*)
{ return unimplemented("visitResetStatement"); }

std::any
QASM2Visitor::visitBarrierStatement(qasm2Parser::BarrierStatementContext*)
{ return unimplemented("visitBarrierStatement"); }

std::any QASM2Visitor::visitGateStatement(qasm2Parser::GateStatementContext*)
{ return unimplemented("visitGateStatement"); }

std::any QASM2Visitor::visitOpaqueDeclarationStatement(
    qasm2Parser::OpaqueDeclarationStatementContext*)
{ return unimplemented("visitOpaqueDeclarationStatement"); }

std::any QASM2Visitor::visitIfStatement(qasm2Parser::IfStatementContext*)
{ return unimplemented("visitIfStatement"); }

std::any QASM2Visitor::visitParenthesisExpression(
    qasm2Parser::ParenthesisExpressionContext* ctx)
{ return visit(ctx->expression()); }

std::any
QASM2Visitor::visitExpressionList(qasm2Parser::ExpressionListContext* ctx)
{
    auto values = buildArguments(ctx);
    if (hadError) return {};
    return values;
}

std::any
QASM2Visitor::visitPowerExpression(qasm2Parser::PowerExpressionContext* ctx)
{
    auto* value = buildBinary(
        ctx,
        ast::Expr::Operator::Power,
        ctx->expression(0),
        ctx->expression(1));
    if (!value) return {};
    return value;
}

std::any QASM2Visitor::visitMultiplicativeExpression(
    qasm2Parser::MultiplicativeExpressionContext* ctx)
{
    auto* value = buildBinary(
        ctx,
        ctx->op->getType() == qasm2Parser::ASTERISK
            ? ast::Expr::Operator::Multiply
            : ast::Expr::Operator::Divide,
        ctx->expression(0),
        ctx->expression(1));
    if (!value) return {};
    return value;
}

std::any QASM2Visitor::visitAdditiveExpression(
    qasm2Parser::AdditiveExpressionContext* ctx)
{
    auto* value = buildBinary(
        ctx,
        ctx->op->getType() == qasm2Parser::PLUS ? ast::Expr::Operator::Add
                                                : ast::Expr::Operator::Subtract,
        ctx->expression(0),
        ctx->expression(1));
    if (!value) return {};
    return value;
}

std::any
QASM2Visitor::visitUnaryExpression(qasm2Parser::UnaryExpressionContext* ctx)
{
    auto* value =
        buildUnary(ctx, ast::Expr::Operator::Minus, ctx->expression());
    if (!value) return {};
    return value;
}

std::any
QASM2Visitor::visitCallExpression(qasm2Parser::CallExpressionContext* ctx)
{
    auto* argument = visitExpression(ctx->expression());
    if (!argument) return {};
    auto* callee = context.addExpr(
        ast::Expr{
            ast::Expr::Name{ctx->unaryOperator()->getText()},
            getSourceRange(
                context.sources,
                unit.sourceBuffer,
                ctx->unaryOperator())});
    ast::Expr::Call call{.callee = callee, .arguments = {argument}};
    return context.addExpr(
        ast::Expr{
            std::move(call),
            getSourceRange(context.sources, unit.sourceBuffer, ctx)});
}

std::any
QASM2Visitor::visitIndexedIdentifier(qasm2Parser::IndexedIdentifierContext* ctx)
{
    auto* identifier = ctx->Identifier()->getSymbol();
    auto* base = context.addExpr(
        ast::Expr{
            ast::Expr::Name{identifier->getText()},
            getSourceRange(context.sources, unit.sourceBuffer, identifier)});
    if (auto* designator = ctx->designator()) {
        auto* literal = designator->DecimalIntegerLiteral()->getSymbol();
        auto* selector = context.addExpr(
            ast::Expr{
                ast::Expr::Literal{
                                   ast::Expr::LiteralKind::Integer,
                                   literal->getText()},
                getSourceRange(context.sources, unit.sourceBuffer, literal)
        });
        base = context.addExpr(
            ast::Expr{
                ast::Expr::Index{base, {selector}},
                getSourceRange(context.sources, unit.sourceBuffer, ctx)
        });
    }
    return base;
}

std::any QASM2Visitor::visitGateOperand(qasm2Parser::GateOperandContext* ctx)
{ return visit(ctx->indexedIdentifier()); }

} // namespace quantum::frontend::qasm2
