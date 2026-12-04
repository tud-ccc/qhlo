//===---- QASM3Visitor.cpp -  OpenQASM 3 Quantum Visitor ----------------===//
//
// @author  Lars Schütze (lars.schuetze@tu-dresden.de)
//===----------------------------------------------------------------------===//

#include "QASM3Visitor.h"

#include "QASM3TranslationUnit.h"

#include <llvm/ADT/ScopeExit.h>
#include <llvm/ADT/Twine.h>

namespace quantum::frontend::qasm3 {

QASM3Visitor::QASM3Visitor(
    ast::ASTContext &context,
    ast::CompilationUnit &unit,
    QASMIncludeResolver &includeResolver)
        : context(context),
          unit(unit),
          includeResolver(includeResolver)
{}

std::any QASM3Visitor::unimplemented(llvm::StringRef method)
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

std::any QASM3Visitor::visitProgram(qasm3Parser::ProgramContext* ctx)
{
    if (auto* version = ctx->version()) {
        visit(version);
        if (hadError) return {};
    }

    for (auto* statement : ctx->statementOrScope()) {
        auto result = visit(statement);
        if (hadError) return {};
        unit.statements.push_back(std::any_cast<ast::Stmt*>(result));
    }
    return &unit;
}

std::any QASM3Visitor::visitScope(qasm3Parser::ScopeContext*)
{ return unimplemented("visitScope"); }

std::any QASM3Visitor::visitIfStatement(qasm3Parser::IfStatementContext*)
{ return unimplemented("visitIfStatement"); }

std::any QASM3Visitor::visitWhileStatement(qasm3Parser::WhileStatementContext*)
{ return unimplemented("visitWhileStatement"); }

std::any
QASM3Visitor::visitIncludeStatement(qasm3Parser::IncludeStatementContext* ctx)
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
    ParsedQASM3Source parsed(context.sources, child->sourceBuffer);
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
    QASM3Visitor visitor(context, *child, includeResolver);
    visitor.visit(tree);
    if (visitor.failed()) {
        hadError = true;
        return {};
    }
    return context.addStmt(
        ast::Stmt{
            ast::Stmt::Include{name.str(), child},
            range
    });
}

std::any QASM3Visitor::visitVersion(qasm3Parser::VersionContext* ctx)
{
    unit.version = ctx->VersionSpecifier()->getText();
    return {};
}

std::any QASM3Visitor::visitQuantumDeclarationStatement(
    qasm3Parser::QuantumDeclarationStatementContext* ctx)
{
    ast::TypeSyntax type;
    type.kind = ast::Type::Kind::Qubit;
    if (auto* designator = ctx->qubitType()->designator()) {
        auto result = visit(designator->expression());
        if (hadError) return {};
        auto* size = std::any_cast<ast::Expr*>(&result);
        if (!size || !*size) return unimplemented("register size expression");
        type.dimensions.push_back(*size);
    }
    ast::Stmt::Declaration declaration{
        .kind = ast::SymbolKind::Variable,
        .name = ctx->Identifier()->getText(),
        .type = std::move(type)};
    return context.addStmt(
        ast::Stmt{
            std::move(declaration),
            getSourceRange(context.sources, unit.sourceBuffer, ctx)});
}

std::any QASM3Visitor::visitClassicalDeclarationStatement(
    qasm3Parser::ClassicalDeclarationStatementContext*)
{ return unimplemented("visitClassicalDeclarationStatement"); }

std::any QASM3Visitor::visitParenthesisExpression(
    qasm3Parser::ParenthesisExpressionContext*)
{ return unimplemented("visitParenthesisExpression"); }

std::any
QASM3Visitor::visitLiteralExpression(qasm3Parser::LiteralExpressionContext*)
{ return unimplemented("visitLiteralExpression"); }

std::any
QASM3Visitor::visitMeasureExpression(qasm3Parser::MeasureExpressionContext*)
{ return unimplemented("visitMeasureExpression"); }

std::any QASM3Visitor::visitMeasureArrowAssignmentStatement(
    qasm3Parser::MeasureArrowAssignmentStatementContext*)
{ return unimplemented("visitMeasureArrowAssignmentStatement"); }

std::any
QASM3Visitor::visitAssignmentStatement(qasm3Parser::AssignmentStatementContext*)
{ return unimplemented("visitAssignmentStatement"); }

std::any QASM3Visitor::visitConstDeclarationStatement(
    qasm3Parser::ConstDeclarationStatementContext*)
{ return unimplemented("visitConstDeclarationStatement"); }

std::any QASM3Visitor::visitResetStatement(qasm3Parser::ResetStatementContext*)
{ return unimplemented("visitResetStatement"); }

std::any QASM3Visitor::visitGateStatement(qasm3Parser::GateStatementContext*)
{ return unimplemented("visitGateStatement"); }

std::any
QASM3Visitor::visitGateCallStatement(qasm3Parser::GateCallStatementContext*)
{ return unimplemented("visitGateCallStatement"); }

std::any
QASM3Visitor::visitBarrierStatement(qasm3Parser::BarrierStatementContext*)
{ return unimplemented("visitBarrierStatement"); }

} // namespace quantum::frontend::qasm3
