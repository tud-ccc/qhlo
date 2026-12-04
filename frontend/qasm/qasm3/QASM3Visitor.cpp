//===---- QASM3Visitor.cpp -  OpenQASM 3 Quantum Visitor ----------------===//
//
// @author  Lars Schütze (lars.schuetze@tu-dresden.de)
//===----------------------------------------------------------------------===//

#include "QASM3Visitor.h"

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

std::any QASM3Visitor::visitProgram(qasm3Parser::ProgramContext*)
{ return unimplemented("visitProgram"); }

std::any QASM3Visitor::visitScope(qasm3Parser::ScopeContext*)
{ return unimplemented("visitScope"); }

std::any QASM3Visitor::visitIfStatement(qasm3Parser::IfStatementContext*)
{ return unimplemented("visitIfStatement"); }

std::any QASM3Visitor::visitWhileStatement(qasm3Parser::WhileStatementContext*)
{ return unimplemented("visitWhileStatement"); }

std::any QASM3Visitor::visitStatement(qasm3Parser::StatementContext*)
{ return unimplemented("visitStatement"); }

std::any
QASM3Visitor::visitIncludeStatement(qasm3Parser::IncludeStatementContext*)
{ return unimplemented("visitIncludeStatement"); }

std::any QASM3Visitor::visitVersion(qasm3Parser::VersionContext*)
{ return unimplemented("visitVersion"); }

std::any QASM3Visitor::visitQuantumDeclarationStatement(
    qasm3Parser::QuantumDeclarationStatementContext*)
{ return unimplemented("visitQuantumDeclarationStatement"); }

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
