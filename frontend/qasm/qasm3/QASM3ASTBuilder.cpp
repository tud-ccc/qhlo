//===---- QASM3ASTBuilder.cpp -  OpenQASM 3 AST Builder ------------------===//
//
// @author  Lars Schütze (lars.schuetze@tu-dresden.de)
//===----------------------------------------------------------------------===//

#include "qasm/qasm3/QASM3ASTBuilder.h"

#include "qasm/qasm3/QASM3Parser.h"

#include <cassert>
#include <llvm/ADT/ScopeExit.h>
#include <llvm/ADT/StringSwitch.h>
#include <llvm/ADT/Twine.h>

namespace quantum::frontend::qasm3 {

static ast::Expr::Operator getBinaryOperator(llvm::StringRef spelling)
{
    auto op = llvm::StringSwitch<std::optional<ast::Expr::Operator>>(spelling)
                  .Case("**", ast::Expr::Operator::Power)
                  .Case("*", ast::Expr::Operator::Multiply)
                  .Case("/", ast::Expr::Operator::Divide)
                  .Case("%", ast::Expr::Operator::Remainder)
                  .Case("+", ast::Expr::Operator::Add)
                  .Case("-", ast::Expr::Operator::Subtract)
                  .Case("<<", ast::Expr::Operator::ShiftLeft)
                  .Case(">>", ast::Expr::Operator::ShiftRight)
                  .Case("<", ast::Expr::Operator::Less)
                  .Case("<=", ast::Expr::Operator::LessEqual)
                  .Case(">", ast::Expr::Operator::Greater)
                  .Case(">=", ast::Expr::Operator::GreaterEqual)
                  .Case("==", ast::Expr::Operator::Equal)
                  .Case("!=", ast::Expr::Operator::NotEqual)
                  .Case("&", ast::Expr::Operator::BitAnd)
                  .Case("|", ast::Expr::Operator::BitOr)
                  .Case("^", ast::Expr::Operator::BitXor)
                  .Case("&&", ast::Expr::Operator::LogicalAnd)
                  .Case("||", ast::Expr::Operator::LogicalOr)
                  .Default(std::nullopt);
    assert(op && "unknown binary operator");
    return *op;
}

QASM3ASTBuilder::QASM3ASTBuilder(
    ast::ASTContext &context,
    ast::CompilationUnit &unit,
    IncludeResolver &includeResolver)
        : context(context),
          unit(unit),
          includeResolver(includeResolver)
{}

std::any QASM3ASTBuilder::unimplemented(llvm::StringRef method)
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

std::any QASM3ASTBuilder::visitChildren(antlr4::tree::ParseTree* node)
{
    if (hadError) return {};
    auto* rule = dynamic_cast<antlr4::ParserRuleContext*>(node);
    assert(rule && "expected a parser rule");
    // Only transparent grammar wrappers may inherit child traversal. Pending
    // constructs must not masquerade as an AST node returned by their children.
    switch (rule->getRuleIndex()) {
    case qasm3Parser::RuleStatementOrScope:
        return qasm3ParserBaseVisitor::visitChildren(node);
    case qasm3Parser::RuleStatement:
    {
        auto* statement = static_cast<qasm3Parser::StatementContext*>(rule);
        if (statement->annotation().empty())
            return qasm3ParserBaseVisitor::visitChildren(node);
        rule = statement->annotation(0);
        break;
    }
    default: break;
    }
    context.sources.PrintMessage(
        getSourceRange(context.sources, unit.sourceBuffer, rule).Start,
        llvm::SourceMgr::DK_Error,
        "OpenQASM 3 construct '" + rule->getStart()->getText()
            + "' is not supported");
    hadError = true;
    return {};
}

ast::Stmt* QASM3ASTBuilder::buildStatement(antlr4::ParserRuleContext* statement)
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
QASM3ASTBuilder::visitExpression(antlr4::ParserRuleContext* expression)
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

ast::Expr* QASM3ASTBuilder::buildUnary(
    antlr4::ParserRuleContext* source,
    ast::Expr::Operator op,
    qasm3Parser::ExpressionContext* operand)
{
    auto* value = visitExpression(operand);
    if (!value) return nullptr;
    return context.addExpr(
        ast::Expr{
            ast::Expr::Unary{op, value},
            getSourceRange(context.sources, unit.sourceBuffer, source)
    });
}

ast::Expr* QASM3ASTBuilder::buildBinary(
    antlr4::ParserRuleContext* source,
    ast::Expr::Operator op,
    qasm3Parser::ExpressionContext* lhs,
    qasm3Parser::ExpressionContext* rhs)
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
QASM3ASTBuilder::buildArguments(qasm3Parser::ExpressionListContext* arguments)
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

std::optional<ast::TypeSyntax>
QASM3ASTBuilder::buildScalarType(qasm3Parser::ScalarTypeContext* scalar)
{
    ast::TypeSyntax type;
    switch (scalar->getStart()->getType()) {
    case qasm3Parser::BIT: type.kind = ast::Type::Kind::Bit; break;
    case qasm3Parser::INT: type.kind = ast::Type::Kind::Int; break;
    case qasm3Parser::UINT: type.kind = ast::Type::Kind::UInt; break;
    case qasm3Parser::FLOAT: type.kind = ast::Type::Kind::Float; break;
    case qasm3Parser::ANGLE:
        context.sources.PrintMessage(
            getSourceRange(context.sources, unit.sourceBuffer, scalar).Start,
            llvm::SourceMgr::DK_Error,
            "angle types are not supported yet; their IR representation is "
            "undecided");
        hadError = true;
        return std::nullopt;
    case qasm3Parser::BOOL: type.kind = ast::Type::Kind::Bool; break;
    case qasm3Parser::COMPLEX:
        type.kind = ast::Type::Kind::Complex;
        if (auto* element = scalar->scalarType()) {
            auto elementType = buildScalarType(element);
            if (!elementType) return std::nullopt;
            type.element = context.addTypeSyntax(std::move(*elementType));
        }
        break;
    default:
        context.sources.PrintMessage(
            getSourceRange(context.sources, unit.sourceBuffer, scalar).Start,
            llvm::SourceMgr::DK_Error,
            "timing types are not supported");
        hadError = true;
        return std::nullopt;
    }
    if (auto* designator = scalar->designator()) {
        auto* size = visitExpression(designator->expression());
        if (!size) return std::nullopt;
        if (type.kind == ast::Type::Kind::Bit)
            type.dimensions.push_back(size);
        else
            type.width = size;
    }
    return type;
}

std::optional<ast::TypeSyntax> QASM3ASTBuilder::buildArrayType(
    qasm3Parser::ScalarTypeContext* scalar,
    qasm3Parser::ExpressionListContext* dimensions)
{
    auto element = buildScalarType(scalar);
    if (!element) return std::nullopt;
    ast::TypeSyntax type;
    type.kind = ast::Type::Kind::Array;
    type.element = context.addTypeSyntax(std::move(*element));
    if (!dimensions) return type;
    for (auto* dimension : dimensions->expression()) {
        auto* size = visitExpression(dimension);
        if (!size) return std::nullopt;
        type.dimensions.push_back(size);
    }
    return type;
}

std::optional<ast::TypeSyntax>
QASM3ASTBuilder::buildQubitType(qasm3Parser::QubitTypeContext* qubit)
{
    ast::TypeSyntax type{.kind = ast::Type::Kind::Qubit};
    if (auto* designator = qubit->designator()) {
        auto* size = visitExpression(designator->expression());
        if (!size) return std::nullopt;
        type.dimensions.push_back(size);
    }
    return type;
}

ast::Stmt* QASM3ASTBuilder::buildParameter(
    qasm3Parser::ArgumentDefinitionContext* argument)
{
    std::optional<ast::TypeSyntax> type;
    if (auto* scalar = argument->scalarType()) {
        // Classical parameters are mutable local copies.
        type = buildScalarType(scalar);
    } else if (auto* qubit = argument->qubitType()) {
        type = buildQubitType(qubit);
        if (type) type->direction = ast::Direction::InOut;
    } else if (auto* array = argument->arrayReferenceType()) {
        type = buildArrayType(array->scalarType(), array->expressionList());
        if (!type) return nullptr;
        type->direction =
            array->READONLY() ? ast::Direction::Input : ast::Direction::InOut;
        if (auto* rank = array->expression()) {
            type->rank = visitExpression(rank);
            if (!type->rank) return nullptr;
        }
    } else {
        visitChildren(argument);
        return nullptr;
    }
    if (!type) return nullptr;
    return context.addStmt(
        ast::Stmt{
            ast::Stmt::Declaration{
                                   .kind = ast::SymbolKind::Variable,
                                   .name = argument->Identifier()->getText(),
                                   .type = std::move(*type)},
            getSourceRange(context.sources, unit.sourceBuffer, argument)
    });
}

ast::Expr* QASM3ASTBuilder::buildIndex(
    ast::Expr* base,
    qasm3Parser::IndexOperatorContext* index)
{
    ast::Expr::Index access{base, {}};
    for (auto* child : index->children) {
        auto* rule = dynamic_cast<antlr4::ParserRuleContext*>(child);
        if (!rule) continue;
        auto* selector = visitExpression(rule);
        if (!selector) return nullptr;
        access.selectors.push_back(selector);
    }
    auto range = getSourceRange(context.sources, unit.sourceBuffer, index);
    range.Start = base->source.Start;
    return context.addExpr(ast::Expr{std::move(access), range});
}

std::any QASM3ASTBuilder::visitProgram(qasm3Parser::ProgramContext* ctx)
{
    if (auto* version = ctx->version()) {
        visit(version);
        if (hadError) return {};
    }

    for (auto* statement : ctx->statementOrScope()) {
        auto* value = buildStatement(statement);
        if (!value) return {};
        unit.statements.push_back(value);
    }
    return &unit;
}

std::any QASM3ASTBuilder::visitScope(qasm3Parser::ScopeContext* ctx)
{
    ast::Stmt::Block block;
    for (auto* statement : ctx->statementOrScope()) {
        auto* value = buildStatement(statement);
        if (!value) return {};
        block.statements.push_back(value);
    }
    return context.addStmt(
        ast::Stmt{
            std::move(block),
            getSourceRange(context.sources, unit.sourceBuffer, ctx)});
}

std::any
QASM3ASTBuilder::visitForStatement(qasm3Parser::ForStatementContext* ctx)
{
    auto type = buildScalarType(ctx->scalarType());
    if (!type) return {};
    ast::Expr* iterable = nullptr;
    if (auto* set = ctx->setExpression())
        iterable = visitExpression(set);
    else if (auto* range = ctx->rangeExpression())
        iterable = visitExpression(range);
    else
        iterable = visitExpression(ctx->expression());
    if (!iterable) return {};
    auto* body = buildStatement(ctx->body);
    if (!body) return {};
    auto variableRange =
        getSourceRange(context.sources, unit.sourceBuffer, ctx->scalarType());
    variableRange.End = getSourceRange(
                            context.sources,
                            unit.sourceBuffer,
                            ctx->Identifier()->getSymbol())
                            .End;
    ast::Stmt::Declaration declaration{
        .kind = ast::SymbolKind::Variable,
        .name = ctx->Identifier()->getText(),
        .type = std::move(*type)};
    auto* variable =
        context.addStmt(ast::Stmt{std::move(declaration), variableRange});
    ast::Stmt::Control control{
        .kind = ast::Stmt::Control::Kind::For,
        .variable = variable,
        .iterable = iterable,
        .body = body};
    return context.addStmt(
        ast::Stmt{
            std::move(control),
            getSourceRange(context.sources, unit.sourceBuffer, ctx)});
}

std::any QASM3ASTBuilder::visitIfStatement(qasm3Parser::IfStatementContext* ctx)
{
    auto* condition = visitExpression(ctx->expression());
    if (!condition) return {};
    auto* body = buildStatement(ctx->if_body);
    if (!body) return {};
    ast::Stmt* elseBody = nullptr;
    if (ctx->else_body) {
        elseBody = buildStatement(ctx->else_body);
        if (!elseBody) return {};
    }
    ast::Stmt::Control control{
        .kind = ast::Stmt::Control::Kind::If,
        .condition = condition,
        .body = body,
        .elseBody = elseBody};
    return context.addStmt(
        ast::Stmt{
            std::move(control),
            getSourceRange(context.sources, unit.sourceBuffer, ctx)});
}

std::any
QASM3ASTBuilder::visitSwitchStatement(qasm3Parser::SwitchStatementContext* ctx)
{
    auto* selector = visitExpression(ctx->expression());
    if (!selector) return {};
    ast::Stmt::Control control{
        .kind = ast::Stmt::Control::Kind::Switch,
        .condition = selector};
    for (auto* item : ctx->switchCaseItem()) {
        ast::Stmt::Control::Case arm;
        arm.isDefault = item->DEFAULT() != nullptr;
        if (!arm.isDefault) {
            arm.labels = buildArguments(item->expressionList());
            if (hadError || arm.labels.empty()) return {};
        }
        arm.body = buildStatement(item->scope());
        if (!arm.body) return {};
        control.cases.push_back(std::move(arm));
    }
    return context.addStmt(
        ast::Stmt{
            std::move(control),
            getSourceRange(context.sources, unit.sourceBuffer, ctx)});
}

std::any
QASM3ASTBuilder::visitWhileStatement(qasm3Parser::WhileStatementContext* ctx)
{
    auto* condition = visitExpression(ctx->expression());
    if (!condition) return {};
    auto* body = buildStatement(ctx->body);
    if (!body) return {};
    ast::Stmt::Control control{
        .kind = ast::Stmt::Control::Kind::While,
        .condition = condition,
        .body = body};
    return context.addStmt(
        ast::Stmt{
            std::move(control),
            getSourceRange(context.sources, unit.sourceBuffer, ctx)});
}

std::any QASM3ASTBuilder::visitIncludeStatement(
    qasm3Parser::IncludeStatementContext* ctx)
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
    QASM3Parser parsed(context.sources, child->sourceBuffer);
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
    QASM3ASTBuilder builder(context, *child, includeResolver);
    builder.visit(tree);
    if (builder.failed()) {
        hadError = true;
        return {};
    }
    return context.addStmt(
        ast::Stmt{
            ast::Stmt::Include{name.str(), child},
            range
    });
}

std::any QASM3ASTBuilder::visitVersion(qasm3Parser::VersionContext* ctx)
{
    unit.version = ctx->VersionSpecifier()->getText();
    return {};
}

std::any QASM3ASTBuilder::visitQuantumDeclarationStatement(
    qasm3Parser::QuantumDeclarationStatementContext* ctx)
{
    auto type = buildQubitType(ctx->qubitType());
    if (!type) return {};
    ast::Stmt::Declaration declaration{
        .kind = ast::SymbolKind::Variable,
        .name = ctx->Identifier()->getText(),
        .type = std::move(*type)};
    return context.addStmt(
        ast::Stmt{
            std::move(declaration),
            getSourceRange(context.sources, unit.sourceBuffer, ctx)});
}

std::any QASM3ASTBuilder::visitClassicalDeclarationStatement(
    qasm3Parser::ClassicalDeclarationStatementContext* ctx)
{
    ast::TypeSyntax type;
    if (auto* array = ctx->arrayType()) {
        auto arrayType =
            buildArrayType(array->scalarType(), array->expressionList());
        if (!arrayType) return {};
        type = std::move(*arrayType);
    } else {
        auto scalar = buildScalarType(ctx->scalarType());
        if (!scalar) return {};
        type = std::move(*scalar);
    }
    ast::Expr* initializer = nullptr;
    if (auto* expression = ctx->declarationExpression()) {
        initializer = visitExpression(expression);
        if (!initializer) return {};
    }
    ast::Stmt::Declaration declaration{
        .kind = ast::SymbolKind::Variable,
        .name = ctx->Identifier()->getText(),
        .type = std::move(type),
        .initializer = initializer};
    return context.addStmt(
        ast::Stmt{
            std::move(declaration),
            getSourceRange(context.sources, unit.sourceBuffer, ctx)});
}

std::any QASM3ASTBuilder::visitLiteralExpression(
    qasm3Parser::LiteralExpressionContext* ctx)
{
    auto range = getSourceRange(context.sources, unit.sourceBuffer, ctx);
    auto spelling = ctx->getText();
    if (ctx->TimingLiteral()) {
        context.sources.PrintMessage(
            range.Start,
            llvm::SourceMgr::DK_Error,
            "timing literals are not supported");
        hadError = true;
        return {};
    }
    if (ctx->HardwareQubit()) {
        context.sources.PrintMessage(
            range.Start,
            llvm::SourceMgr::DK_Error,
            "hardware qubit operands are not supported");
        hadError = true;
        return {};
    }
    if (ctx->Identifier())
        return context.addExpr(
            ast::Expr{ast::Expr::Name{std::move(spelling)}, range});

    ast::Expr::LiteralKind kind = ast::Expr::LiteralKind::Integer;
    if (ctx->FloatLiteral())
        kind = ast::Expr::LiteralKind::Real;
    else if (ctx->ImaginaryLiteral())
        kind = ast::Expr::LiteralKind::Imaginary;
    else if (ctx->BooleanLiteral())
        kind = ast::Expr::LiteralKind::Boolean;
    else if (ctx->BitstringLiteral())
        kind = ast::Expr::LiteralKind::BitString;
    return context.addExpr(
        ast::Expr{
            ast::Expr::Literal{kind, std::move(spelling)},
            range
    });
}

std::any QASM3ASTBuilder::visitMeasureArrowAssignmentStatement(
    qasm3Parser::MeasureArrowAssignmentStatementContext* ctx)
{
    ast::Expr* value = ctx->measureExpression()
                           ? visitExpression(ctx->measureExpression())
                           : visitExpression(ctx->quantumCallExpression());
    if (!value) return {};
    auto range = getSourceRange(context.sources, unit.sourceBuffer, ctx);
    if (auto* destination = ctx->indexedIdentifier()) {
        auto* target = visitExpression(destination);
        if (!target) return {};
        ast::Stmt::Assignment assignment{.target = target, .value = value};
        return context.addStmt(ast::Stmt{std::move(assignment), range});
    }
    ast::Stmt::Action action{ast::Stmt::Action::Kind::Expression, {value}};
    return context.addStmt(ast::Stmt{std::move(action), range});
}

std::any QASM3ASTBuilder::visitAssignmentStatement(
    qasm3Parser::AssignmentStatementContext* ctx)
{
    ast::Stmt::Assignment assignment;
    assignment.target = visitExpression(ctx->indexedIdentifier());
    if (!assignment.target) return {};
    if (auto* expression = ctx->expression())
        assignment.value = visitExpression(expression);
    else if (auto* measurement = ctx->measureExpression())
        assignment.value = visitExpression(measurement);
    else
        assignment.value = visitExpression(ctx->quantumCallExpression());
    if (!assignment.value) return {};
    auto spelling = ctx->op->getText();
    if (spelling != "=")
        assignment.compound =
            getBinaryOperator(llvm::StringRef(spelling).drop_back());
    return context.addStmt(
        ast::Stmt{
            std::move(assignment),
            getSourceRange(context.sources, unit.sourceBuffer, ctx)});
}

std::any QASM3ASTBuilder::visitConstDeclarationStatement(
    qasm3Parser::ConstDeclarationStatementContext* ctx)
{
    auto type = buildScalarType(ctx->scalarType());
    if (!type) return {};
    type->isConst = true;
    auto* initializer = visitExpression(ctx->declarationExpression());
    if (!initializer) return {};
    ast::Stmt::Declaration declaration{
        .kind = ast::SymbolKind::Constant,
        .name = ctx->Identifier()->getText(),
        .type = std::move(*type),
        .initializer = initializer};
    return context.addStmt(
        ast::Stmt{
            std::move(declaration),
            getSourceRange(context.sources, unit.sourceBuffer, ctx)});
}

std::any QASM3ASTBuilder::visitAliasDeclarationStatement(
    qasm3Parser::AliasDeclarationStatementContext* ctx)
{
    auto* initializer = visitExpression(ctx->aliasExpression());
    if (!initializer) return {};
    ast::Stmt::Declaration declaration{
        .kind = ast::SymbolKind::Alias,
        .name = ctx->Identifier()->getText(),
        .type = {},
        .initializer = initializer};
    return context.addStmt(
        ast::Stmt{
            std::move(declaration),
            getSourceRange(context.sources, unit.sourceBuffer, ctx)});
}

std::any
QASM3ASTBuilder::visitResetStatement(qasm3Parser::ResetStatementContext* ctx)
{
    auto* operand = visitExpression(ctx->gateOperand());
    if (!operand) return {};
    ast::Stmt::Action reset{ast::Stmt::Action::Kind::Reset, {operand}};
    return context.addStmt(
        ast::Stmt{
            std::move(reset),
            getSourceRange(context.sources, unit.sourceBuffer, ctx)});
}

std::any QASM3ASTBuilder::visitExpressionStatement(
    qasm3Parser::ExpressionStatementContext* ctx)
{
    auto* expression = visitExpression(ctx->expression());
    if (!expression) return {};
    return context.addStmt(
        ast::Stmt{
            ast::Stmt::Action{
                              ast::Stmt::Action::Kind::Expression,
                              {expression}},
            getSourceRange(context.sources, unit.sourceBuffer, ctx)
    });
}

std::any
QASM3ASTBuilder::visitDefStatement(qasm3Parser::DefStatementContext* ctx)
{
    ast::Stmt::Declaration declaration{
        .kind = ast::SymbolKind::Subroutine,
        .name = ctx->Identifier()->getText(),
        .type = {}};
    if (auto* signature = ctx->returnSignature()) {
        auto type = buildScalarType(signature->scalarType());
        if (!type) return {};
        declaration.type = std::move(*type);
    }
    if (auto* arguments = ctx->argumentDefinitionList()) {
        for (auto* argument : arguments->argumentDefinition()) {
            auto* parameter = buildParameter(argument);
            if (!parameter) return {};
            declaration.parameters.push_back(parameter);
        }
    }
    declaration.body = buildStatement(ctx->scope());
    if (!declaration.body) return {};
    return context.addStmt(
        ast::Stmt{
            std::move(declaration),
            getSourceRange(context.sources, unit.sourceBuffer, ctx)});
}

std::any
QASM3ASTBuilder::visitReturnStatement(qasm3Parser::ReturnStatementContext* ctx)
{
    antlr4::ParserRuleContext* expression = ctx->expression();
    if (ctx->measureExpression()) expression = ctx->measureExpression();
    if (ctx->quantumCallExpression()) expression = ctx->quantumCallExpression();
    ast::Expr* value = expression ? visitExpression(expression) : nullptr;
    if (expression && !value) return {};
    return context.addStmt(
        ast::Stmt{
            ast::Stmt::Exit{ast::Stmt::Exit::Kind::Return, value},
            getSourceRange(context.sources, unit.sourceBuffer, ctx)
    });
}

std::any
QASM3ASTBuilder::visitGateStatement(qasm3Parser::GateStatementContext* ctx)
{
    ast::Stmt::Declaration declaration{
        .kind = ast::SymbolKind::Gate,
        .name = ctx->Identifier()->getText(),
        .type = {}};
    auto addParameters = [&](qasm3Parser::IdentifierListContext* identifiers,
                             ast::Type::Kind kind,
                             ast::Direction direction) {
        if (!identifiers) return;
        for (auto* identifier : identifiers->Identifier()) {
            ast::Stmt::Declaration parameter{
                .kind = ast::SymbolKind::Variable,
                .name = identifier->getText(),
                .type = {.kind = kind, .direction = direction}
            };
            auto range = getSourceRange(
                context.sources,
                unit.sourceBuffer,
                identifier->getSymbol());
            auto* statement =
                context.addStmt(ast::Stmt{std::move(parameter), range});
            declaration.parameters.push_back(statement);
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

std::any QASM3ASTBuilder::visitGateCallStatement(
    qasm3Parser::GateCallStatementContext* ctx)
{
    if (auto* duration = ctx->designator()) {
        context.sources.PrintMessage(
            getSourceRange(context.sources, unit.sourceBuffer, duration).Start,
            llvm::SourceMgr::DK_Error,
            "gate-call durations are not supported");
        hadError = true;
        return {};
    }
    auto* name =
        (ctx->Identifier() ? ctx->Identifier() : ctx->GPHASE())->getSymbol();
    ast::Stmt::Gate call;
    call.callee = context.addExpr(
        ast::Expr{
            ast::Expr::Name{name->getText()},
            getSourceRange(context.sources, unit.sourceBuffer, name)});
    call.parameters = buildArguments(ctx->expressionList());
    if (hadError) return {};
    for (auto* modifier : ctx->gateModifier()) {
        ast::Stmt::Gate::Modifier value;
        if (modifier->INV())
            value.kind = ast::Stmt::Gate::Modifier::Kind::Inverse;
        else if (modifier->POW())
            value.kind = ast::Stmt::Gate::Modifier::Kind::Power;
        else if (modifier->CTRL())
            value.kind = ast::Stmt::Gate::Modifier::Kind::Control;
        else
            value.kind = ast::Stmt::Gate::Modifier::Kind::NegativeControl;
        if (auto* expression = modifier->expression()) {
            value.argument = visitExpression(expression);
            if (!value.argument) return {};
        }
        value.source =
            getSourceRange(context.sources, unit.sourceBuffer, modifier);
        call.modifiers.push_back(value);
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

std::any QASM3ASTBuilder::visitBarrierStatement(
    qasm3Parser::BarrierStatementContext* ctx)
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

std::any QASM3ASTBuilder::visitParenthesisExpression(
    qasm3Parser::ParenthesisExpressionContext* ctx)
{ return visit(ctx->expression()); }

std::any
QASM3ASTBuilder::visitExpressionList(qasm3Parser::ExpressionListContext* ctx)
{
    auto values = buildArguments(ctx);
    if (hadError) return {};
    return values;
}

std::any
QASM3ASTBuilder::visitPowerExpression(qasm3Parser::PowerExpressionContext* ctx)
{
    auto* value = buildBinary(
        ctx,
        getBinaryOperator(ctx->op->getText()),
        ctx->expression(0),
        ctx->expression(1));
    if (!value) return {};
    return value;
}

std::any QASM3ASTBuilder::visitMultiplicativeExpression(
    qasm3Parser::MultiplicativeExpressionContext* ctx)
{
    auto* value = buildBinary(
        ctx,
        getBinaryOperator(ctx->op->getText()),
        ctx->expression(0),
        ctx->expression(1));
    if (!value) return {};
    return value;
}

std::any QASM3ASTBuilder::visitAdditiveExpression(
    qasm3Parser::AdditiveExpressionContext* ctx)
{
    auto* value = buildBinary(
        ctx,
        getBinaryOperator(ctx->op->getText()),
        ctx->expression(0),
        ctx->expression(1));
    if (!value) return {};
    return value;
}

std::any QASM3ASTBuilder::visitBitshiftExpression(
    qasm3Parser::BitshiftExpressionContext* ctx)
{
    auto* value = buildBinary(
        ctx,
        getBinaryOperator(ctx->op->getText()),
        ctx->expression(0),
        ctx->expression(1));
    if (!value) return {};
    return value;
}

std::any QASM3ASTBuilder::visitComparisonExpression(
    qasm3Parser::ComparisonExpressionContext* ctx)
{
    auto* value = buildBinary(
        ctx,
        getBinaryOperator(ctx->op->getText()),
        ctx->expression(0),
        ctx->expression(1));
    if (!value) return {};
    return value;
}

std::any QASM3ASTBuilder::visitEqualityExpression(
    qasm3Parser::EqualityExpressionContext* ctx)
{
    auto* value = buildBinary(
        ctx,
        getBinaryOperator(ctx->op->getText()),
        ctx->expression(0),
        ctx->expression(1));
    if (!value) return {};
    return value;
}

std::any QASM3ASTBuilder::visitBitwiseAndExpression(
    qasm3Parser::BitwiseAndExpressionContext* ctx)
{
    auto* value = buildBinary(
        ctx,
        getBinaryOperator(ctx->op->getText()),
        ctx->expression(0),
        ctx->expression(1));
    if (!value) return {};
    return value;
}

std::any QASM3ASTBuilder::visitBitwiseOrExpression(
    qasm3Parser::BitwiseOrExpressionContext* ctx)
{
    auto* value = buildBinary(
        ctx,
        getBinaryOperator(ctx->op->getText()),
        ctx->expression(0),
        ctx->expression(1));
    if (!value) return {};
    return value;
}

std::any QASM3ASTBuilder::visitBitwiseXorExpression(
    qasm3Parser::BitwiseXorExpressionContext* ctx)
{
    auto* value = buildBinary(
        ctx,
        getBinaryOperator(ctx->op->getText()),
        ctx->expression(0),
        ctx->expression(1));
    if (!value) return {};
    return value;
}

std::any QASM3ASTBuilder::visitLogicalAndExpression(
    qasm3Parser::LogicalAndExpressionContext* ctx)
{
    auto* value = buildBinary(
        ctx,
        getBinaryOperator(ctx->op->getText()),
        ctx->expression(0),
        ctx->expression(1));
    if (!value) return {};
    return value;
}

std::any QASM3ASTBuilder::visitLogicalOrExpression(
    qasm3Parser::LogicalOrExpressionContext* ctx)
{
    auto* value = buildBinary(
        ctx,
        getBinaryOperator(ctx->op->getText()),
        ctx->expression(0),
        ctx->expression(1));
    if (!value) return {};
    return value;
}

std::any
QASM3ASTBuilder::visitUnaryExpression(qasm3Parser::UnaryExpressionContext* ctx)
{
    auto* value = buildUnary(
        ctx,
        ctx->TILDE()               ? ast::Expr::Operator::BitNot
        : ctx->EXCLAMATION_POINT() ? ast::Expr::Operator::LogicalNot
                                   : ast::Expr::Operator::Minus,
        ctx->expression());
    if (!value) return {};
    return value;
}

std::any
QASM3ASTBuilder::visitCallExpression(qasm3Parser::CallExpressionContext* ctx)
{
    auto arguments = buildArguments(ctx->expressionList());
    if (hadError) return {};
    auto* identifier = ctx->Identifier()->getSymbol();
    auto* callee = context.addExpr(
        ast::Expr{
            ast::Expr::Name{identifier->getText()},
            getSourceRange(context.sources, unit.sourceBuffer, identifier)});
    ast::Expr::Call call{.callee = callee, .arguments = std::move(arguments)};
    return context.addExpr(
        ast::Expr{
            std::move(call),
            getSourceRange(context.sources, unit.sourceBuffer, ctx)});
}

std::any
QASM3ASTBuilder::visitCastExpression(qasm3Parser::CastExpressionContext* ctx)
{
    auto type = ctx->scalarType() ? buildScalarType(ctx->scalarType())
                                  : buildArrayType(
                                        ctx->arrayType()->scalarType(),
                                        ctx->arrayType()->expressionList());
    if (!type) return {};
    auto* operand = visitExpression(ctx->expression());
    if (!operand) return {};
    return context.addExpr(
        ast::Expr{
            ast::Expr::Cast{std::move(*type), operand},
            getSourceRange(context.sources, unit.sourceBuffer, ctx)
    });
}

std::any QASM3ASTBuilder::visitDurationofExpression(
    qasm3Parser::DurationofExpressionContext* ctx)
{
    context.sources.PrintMessage(
        getSourceRange(context.sources, unit.sourceBuffer, ctx).Start,
        llvm::SourceMgr::DK_Error,
        "timing expressions are not supported");
    hadError = true;
    return {};
}

std::any
QASM3ASTBuilder::visitIndexExpression(qasm3Parser::IndexExpressionContext* ctx)
{
    auto* base = visitExpression(ctx->expression());
    if (!base) return {};
    auto* value = buildIndex(base, ctx->indexOperator());
    if (!value) return {};
    value->source = getSourceRange(context.sources, unit.sourceBuffer, ctx);
    return value;
}

std::any QASM3ASTBuilder::visitIndexedIdentifier(
    qasm3Parser::IndexedIdentifierContext* ctx)
{
    auto* identifier = ctx->Identifier()->getSymbol();
    auto* base = context.addExpr(
        ast::Expr{
            ast::Expr::Name{identifier->getText()},
            getSourceRange(context.sources, unit.sourceBuffer, identifier)});
    for (auto* index : ctx->indexOperator()) {
        base = buildIndex(base, index);
        if (!base) return {};
    }
    return base;
}

std::any QASM3ASTBuilder::visitGateOperand(qasm3Parser::GateOperandContext* ctx)
{
    if (auto* identifier = ctx->indexedIdentifier()) return visit(identifier);
    context.sources.PrintMessage(
        getSourceRange(context.sources, unit.sourceBuffer, ctx).Start,
        llvm::SourceMgr::DK_Error,
        "hardware qubit operands are not supported");
    hadError = true;
    return {};
}

std::any QASM3ASTBuilder::visitMeasureExpression(
    qasm3Parser::MeasureExpressionContext* ctx)
{
    auto* operand = visitExpression(ctx->gateOperand());
    if (!operand) return {};
    return context.addExpr(
        ast::Expr{
            ast::Expr::Measure{operand},
            getSourceRange(context.sources, unit.sourceBuffer, ctx)});
}

std::any QASM3ASTBuilder::visitQuantumCallExpression(
    qasm3Parser::QuantumCallExpressionContext* ctx)
{
    auto arguments = buildArguments(ctx->expressionList());
    if (hadError) return {};
    auto* identifier = ctx->Identifier()->getSymbol();
    auto* callee = context.addExpr(
        ast::Expr{
            ast::Expr::Name{identifier->getText()},
            getSourceRange(context.sources, unit.sourceBuffer, identifier)});
    ast::Expr::Call call{.callee = callee, .arguments = std::move(arguments)};
    for (auto* operand : ctx->gateOperandList()->gateOperand()) {
        auto* value = visitExpression(operand);
        if (!value) return {};
        call.operands.push_back(value);
    }
    return context.addExpr(
        ast::Expr{
            std::move(call),
            getSourceRange(context.sources, unit.sourceBuffer, ctx)});
}

std::any QASM3ASTBuilder::visitDeclarationExpression(
    qasm3Parser::DeclarationExpressionContext* ctx)
{
    if (auto* array = ctx->arrayLiteral()) return visit(array);
    if (auto* expression = ctx->expression()) return visit(expression);
    if (auto* measure = ctx->measureExpression()) return visit(measure);
    return visit(ctx->quantumCallExpression());
}

std::any
QASM3ASTBuilder::visitRangeExpression(qasm3Parser::RangeExpressionContext* ctx)
{
    ast::Expr::Range range;
    if (ctx->start) {
        range.start = visitExpression(ctx->start);
        if (!range.start) return {};
    }
    if (ctx->COLON().size() == 1) {
        if (ctx->stepOrStop) {
            range.stop = visitExpression(ctx->stepOrStop);
            if (!range.stop) return {};
        }
    } else {
        if (ctx->stepOrStop) {
            range.step = visitExpression(ctx->stepOrStop);
            if (!range.step) return {};
        }
        if (ctx->stop) {
            range.stop = visitExpression(ctx->stop);
            if (!range.stop) return {};
        }
    }
    return context.addExpr(
        ast::Expr{
            range,
            getSourceRange(context.sources, unit.sourceBuffer, ctx)});
}

std::any
QASM3ASTBuilder::visitAliasExpression(qasm3Parser::AliasExpressionContext* ctx)
{
    if (ctx->expression().size() == 1) return visit(ctx->expression(0));
    ast::Expr::Aggregate concat{ast::Expr::Aggregate::Kind::Concat, {}};
    for (auto* expression : ctx->expression()) {
        auto* value = visitExpression(expression);
        if (!value) return {};
        concat.elements.push_back(value);
    }
    return context.addExpr(
        ast::Expr{
            std::move(concat),
            getSourceRange(context.sources, unit.sourceBuffer, ctx)});
}

std::any
QASM3ASTBuilder::visitSetExpression(qasm3Parser::SetExpressionContext* ctx)
{
    ast::Expr::Aggregate set{ast::Expr::Aggregate::Kind::Set, {}};
    for (auto* expression : ctx->expression()) {
        auto* value = visitExpression(expression);
        if (!value) return {};
        set.elements.push_back(value);
    }
    return context.addExpr(
        ast::Expr{
            std::move(set),
            getSourceRange(context.sources, unit.sourceBuffer, ctx)});
}

std::any
QASM3ASTBuilder::visitArrayLiteral(qasm3Parser::ArrayLiteralContext* ctx)
{
    ast::Expr::Aggregate array{ast::Expr::Aggregate::Kind::Array, {}};
    // Mixed nested arrays and scalar expressions must retain source order.
    for (auto* child : ctx->children) {
        auto* rule = dynamic_cast<antlr4::ParserRuleContext*>(child);
        if (!rule) continue;
        auto* value = visitExpression(rule);
        if (!value) return {};
        array.elements.push_back(value);
    }
    return context.addExpr(
        ast::Expr{
            std::move(array),
            getSourceRange(context.sources, unit.sourceBuffer, ctx)});
}

} // namespace quantum::frontend::qasm3
