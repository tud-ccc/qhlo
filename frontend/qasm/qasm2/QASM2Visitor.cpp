//===---- QASM2Visitor.cpp -  OpenQASM 2.0 Quantum Visitor ----------------===//
//
// @author  Lars Schütze (lars.schuetze@tu-dresden.de)
//===----------------------------------------------------------------------===//

#include "QASM2Visitor.h"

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

std::any QASM2Visitor::visitProgram(qasm2Parser::ProgramContext*)
{ return unimplemented("visitProgram"); }

std::any
QASM2Visitor::visitIncludeStatement(qasm2Parser::IncludeStatementContext*)
{ return unimplemented("visitIncludeStatement"); }

std::any QASM2Visitor::visitVersion(qasm2Parser::VersionContext*)
{ return unimplemented("visitVersion"); }

std::any QASM2Visitor::visitOldStyleDeclarationStatement(
    qasm2Parser::OldStyleDeclarationStatementContext*)
{ return unimplemented("visitOldStyleDeclarationStatement"); }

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

} // namespace quantum::frontend::qasm2
