//===---- QASM2ASTBuilder.cpp -  OpenQASM 2.0 AST Builder
//----------------===//
//
// @author  Lars Schütze (lars.schuetze@tu-dresden.de)
//===----------------------------------------------------------------------===//

#include "qasm/qasm2/QASM2ASTBuilder.h"

#include "qasm/qasm2/QASM2Parser.h"

#include <llvm/ADT/ScopeExit.h>
#include <llvm/ADT/Twine.h>

namespace quantum::frontend::qasm2 {

QASM2ASTBuilder::QASM2ASTBuilder(
    ast::ASTContext &context,
    ast::CompilationUnit &unit,
    QASMIncludeResolver &includeResolver)
        : context(context),
          unit(unit),
          includeResolver(includeResolver)
{}

std::any QASM2ASTBuilder::unimplemented(llvm::StringRef method)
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

ast::Stmt* QASM2ASTBuilder::buildStatement(antlr4::ParserRuleContext* statement)
{
    auto result = visit(statement);
    if (hadError) return nullptr;
    auto* value = std::any_cast<ast::Stmt*>(&result);
    if (!value || !*value) {
        unimplemented("statement");
        return nullptr;
    }
    return *value;
}

ast::Expr*
QASM2ASTBuilder::visitExpression(antlr4::ParserRuleContext* expression)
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

ast::Expr* QASM2ASTBuilder::buildUnary(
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

ast::Expr* QASM2ASTBuilder::buildBinary(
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
QASM2ASTBuilder::buildArguments(qasm2Parser::ExpressionListContext* arguments)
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

std::any QASM2ASTBuilder::visitProgram(qasm2Parser::ProgramContext* ctx)
{
    visit(ctx->version());
    if (hadError) return {};

    for (auto* statement : ctx->statement()) {
        auto* value = buildStatement(statement);
        if (!value) return {};
        unit.statements.push_back(value);
    }
    return &unit;
}

std::any QASM2ASTBuilder::visitScope(qasm2Parser::ScopeContext* ctx)
{
    ast::Stmt::Block block;
    for (auto* statement : ctx->gateOperation()) {
        auto* value = buildStatement(statement);
        if (!value) return {};
        block.statements.push_back(value);
    }
    return context.addStmt(
        ast::Stmt{
            std::move(block),
            getSourceRange(context.sources, unit.sourceBuffer, ctx)});
}

std::any QASM2ASTBuilder::visitIncludeStatement(
    qasm2Parser::IncludeStatementContext* ctx)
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
    QASM2Parser parsed(context.sources, child->sourceBuffer);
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
    QASM2ASTBuilder builder(context, *child, includeResolver);
    for (auto* statement : tree->statement()) {
        auto* value = builder.buildStatement(statement);
        if (!value) {
            hadError = true;
            return {};
        }
        child->statements.push_back(value);
    }
    return context.addStmt(
        ast::Stmt{
            ast::Stmt::Include{name.str(), child},
            range
    });
}

std::any QASM2ASTBuilder::visitVersion(qasm2Parser::VersionContext* ctx)
{
    unit.version = ctx->VersionSpecifier()->getText();
    return {};
}

std::any QASM2ASTBuilder::visitLiteralExpression(
    qasm2Parser::LiteralExpressionContext* ctx)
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

std::any QASM2ASTBuilder::visitOldStyleDeclarationStatement(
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

std::any QASM2ASTBuilder::visitGateCallStatement(
    qasm2Parser::GateCallStatementContext* ctx)
{
    auto* name = (ctx->Identifier() ? ctx->Identifier()
                                    : (ctx->U() ? ctx->U() : ctx->CX()))
                     ->getSymbol();
    ast::Stmt::Gate call;
    call.callee = context.addExpr(
        ast::Expr{
            ast::Expr::Name{name->getText()},
            getSourceRange(context.sources, unit.sourceBuffer, name)});
    call.parameters = buildArguments(ctx->expressionList());
    if (hadError) return {};
    // Built-in U and CX operands occur directly in the call rule.
    for (auto* operand : ctx->gateOperand()) {
        auto* value = visitExpression(operand);
        if (!value) return {};
        call.operands.push_back(value);
    }
    if (auto* operands = ctx->gateOperandList()) {
        for (auto* operand : operands->gateOperand()) {
            auto* value = visitExpression(operand);
            if (!value) return {};
            call.operands.push_back(value);
        }
    }
    return context.addStmt(
        ast::Stmt{
            std::move(call),
            getSourceRange(context.sources, unit.sourceBuffer, ctx)});
}

std::any QASM2ASTBuilder::visitMeasureArrowAssignmentStatement(
    qasm2Parser::MeasureArrowAssignmentStatementContext* ctx)
{
    auto* operand = visitExpression(ctx->gateOperand(0));
    if (!operand) return {};
    auto* target = visitExpression(ctx->gateOperand(1));
    if (!target) return {};
    auto range = getSourceRange(context.sources, unit.sourceBuffer, ctx);
    auto* measurement = context.addExpr(
        ast::Expr{
            ast::Expr::Measure{operand},
            llvm::SMRange{range.Start, operand->source.End}
    });
    return context.addStmt(
        ast::Stmt{
            ast::Stmt::Assignment{.target = target, .value = measurement},
            range
    });
}

std::any
QASM2ASTBuilder::visitResetStatement(qasm2Parser::ResetStatementContext* ctx)
{
    auto* operand = visitExpression(ctx->gateOperand());
    if (!operand) return {};
    return context.addStmt(
        ast::Stmt{
            ast::Stmt::Action{ast::Stmt::Action::Kind::Reset, {operand}},
            getSourceRange(context.sources, unit.sourceBuffer, ctx)
    });
}

std::any QASM2ASTBuilder::visitBarrierStatement(
    qasm2Parser::BarrierStatementContext* ctx)
{
    ast::Stmt::Action barrier{ast::Stmt::Action::Kind::Barrier, {}};
    if (auto* operands = ctx->gateOperandList()) {
        for (auto* operand : operands->gateOperand()) {
            auto* value = visitExpression(operand);
            if (!value) return {};
            barrier.operands.push_back(value);
        }
    }
    return context.addStmt(
        ast::Stmt{
            std::move(barrier),
            getSourceRange(context.sources, unit.sourceBuffer, ctx)});
}

std::any
QASM2ASTBuilder::visitGateStatement(qasm2Parser::GateStatementContext* ctx)
{
    ast::Stmt::Declaration declaration{
        .kind = ast::SymbolKind::Gate,
        .name = ctx->Identifier()->getText(),
        .type = {}};
    auto addParameters = [&](qasm2Parser::IdentifierListContext* identifiers,
                             ast::Type::Kind kind,
                             ast::Direction direction) {
        if (!identifiers) return;
        for (auto* identifier : identifiers->Identifier()) {
            ast::Stmt::Declaration parameter{
                .kind = ast::SymbolKind::Variable,
                .name = identifier->getText(),
                .type = {.kind = kind, .direction = direction}
            };
            declaration.parameters.push_back(context.addStmt(
                ast::Stmt{
                    std::move(parameter),
                    getSourceRange(
                        context.sources,
                        unit.sourceBuffer,
                        identifier->getSymbol())}));
        }
    };
    // Gate angles use the frontend's floating-point representation in radians.
    addParameters(ctx->params, ast::Type::Kind::Float, ast::Direction::Input);
    addParameters(ctx->qubits, ast::Type::Kind::Qubit, ast::Direction::InOut);
    declaration.body = buildStatement(ctx->scope());
    if (!declaration.body) return {};
    return context.addStmt(
        ast::Stmt{
            std::move(declaration),
            getSourceRange(context.sources, unit.sourceBuffer, ctx)});
}

std::any QASM2ASTBuilder::visitOpaqueDeclarationStatement(
    qasm2Parser::OpaqueDeclarationStatementContext* ctx)
{
    context.sources.PrintMessage(
        getSourceRange(context.sources, unit.sourceBuffer, ctx).Start,
        llvm::SourceMgr::DK_Error,
        "opaque gate declarations are unsupported");
    hadError = true;
    return {};
}

std::any QASM2ASTBuilder::visitIfStatement(qasm2Parser::IfStatementContext* ctx)
{
    auto* name = ctx->Identifier()->getSymbol();
    auto* lhs = context.addExpr(
        ast::Expr{
            ast::Expr::Name{name->getText()},
            getSourceRange(context.sources, unit.sourceBuffer, name)});
    auto* literal = ctx->DecimalIntegerLiteral()->getSymbol();
    auto* rhs = context.addExpr(
        ast::Expr{
            ast::Expr::Literal{
                               ast::Expr::LiteralKind::Integer,
                               literal->getText()},
            getSourceRange(context.sources, unit.sourceBuffer, literal)
    });
    auto* condition = context.addExpr(
        ast::Expr{
            ast::Expr::Binary{ast::Expr::Operator::Equal, lhs, rhs},
            llvm::SMRange{lhs->source.Start, rhs->source.End}
    });
    auto* body = buildStatement(ctx->quantumOperation());
    if (!body) return {};
    return context.addStmt(
        ast::Stmt{
            ast::Stmt::Control{
                               .kind = ast::Stmt::Control::Kind::If,
                               .condition = condition,
                               .body = body},
            getSourceRange(context.sources, unit.sourceBuffer, ctx)
    });
}

std::any QASM2ASTBuilder::visitParenthesisExpression(
    qasm2Parser::ParenthesisExpressionContext* ctx)
{ return visit(ctx->expression()); }

std::any
QASM2ASTBuilder::visitExpressionList(qasm2Parser::ExpressionListContext* ctx)
{
    auto values = buildArguments(ctx);
    if (hadError) return {};
    return values;
}

std::any
QASM2ASTBuilder::visitPowerExpression(qasm2Parser::PowerExpressionContext* ctx)
{
    auto* value = buildBinary(
        ctx,
        ast::Expr::Operator::Power,
        ctx->expression(0),
        ctx->expression(1));
    if (!value) return {};
    return value;
}

std::any QASM2ASTBuilder::visitMultiplicativeExpression(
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

std::any QASM2ASTBuilder::visitAdditiveExpression(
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
QASM2ASTBuilder::visitUnaryExpression(qasm2Parser::UnaryExpressionContext* ctx)
{
    auto* value =
        buildUnary(ctx, ast::Expr::Operator::Minus, ctx->expression());
    if (!value) return {};
    return value;
}

std::any
QASM2ASTBuilder::visitCallExpression(qasm2Parser::CallExpressionContext* ctx)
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

std::any QASM2ASTBuilder::visitIndexedIdentifier(
    qasm2Parser::IndexedIdentifierContext* ctx)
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

std::any QASM2ASTBuilder::visitGateOperand(qasm2Parser::GateOperandContext* ctx)
{ return visit(ctx->indexedIdentifier()); }

} // namespace quantum::frontend::qasm2
