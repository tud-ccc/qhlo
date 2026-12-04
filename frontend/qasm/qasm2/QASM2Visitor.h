//===---- QASM2Visitor.h -  OpenQASM 2.0 Quantum Visitor ------------------===//
//
// @author  Lars Schütze (lars.schuetze@tu-dresden.de)
//===----------------------------------------------------------------------===//

#ifndef QUANTUM_MLIR_FRONTEND_QASM_QASM2_QASM2VISITOR_H
#define QUANTUM_MLIR_FRONTEND_QASM_QASM2_QASM2VISITOR_H

#include "QASMAST.h"
#include "QASMIncludeResolver.h"
#include "qasm2ParserBaseVisitor.h"

#include <any>
#include <llvm/ADT/StringRef.h>

namespace quantum::frontend::qasm2 {

class QASM2Visitor final : public qasm2ParserBaseVisitor {
public:
    /// The context owns the unit and all nodes produced during traversal.
    QASM2Visitor(
        ast::ASTContext &context,
        ast::CompilationUnit &unit,
        QASMIncludeResolver &includeResolver);

    bool failed() const { return hadError; }

    std::any visitProgram(qasm2Parser::ProgramContext* ctx) override;

    std::any
    visitIncludeStatement(qasm2Parser::IncludeStatementContext* ctx) override;

    std::any visitVersion(qasm2Parser::VersionContext* ctx) override;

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

private:
    std::any unimplemented(llvm::StringRef method);

    ast::ASTContext &context;
    ast::CompilationUnit &unit;
    [[maybe_unused]] QASMIncludeResolver &includeResolver;
    bool hadError = false;
};

} // namespace quantum::frontend::qasm2

#endif // QUANTUM_MLIR_FRONTEND_QASM_QASM2_QASM2VISITOR_H
