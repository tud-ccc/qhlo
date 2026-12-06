//===---- QASM2Frontend.h -  OpenQASM 2.0 Quantum Frontend ----------------===//
//
// @author  Lars Schütze (lars.schuetze@tu-dresden.de)
//===----------------------------------------------------------------------===//

#include "qasm/qasm2/QASM2Frontend.h"

#include "qasm/qasm2/QASM2ASTBuilder.h"
#include "qasm/qasm2/QASM2Parser.h"
#include "qasm/qasm2/resources/QELib1.h"

#include <llvm/Support/MemoryBuffer.h>

namespace quantum::frontend::qasm2 {

ast::CompilationUnit* parseQASM2(
    llvm::StringRef source,
    llvm::StringRef filename,
    ast::ASTContext &context)
{
    auto* unit = context.addUnit(
        ast::Language::QASM2,
        {},
        llvm::MemoryBuffer::getMemBufferCopy(source, filename));

    QASM2Parser parsed(context.sources, unit->sourceBuffer);
    if (parsed.failed()) return nullptr;
    auto* program = parsed.parseProgram();
    if (!program || parsed.failed()) return nullptr;

    IncludeResolver includeResolver;
    includeResolver.addFallback(
        "qelib1.inc",
        getQELib1Source(),
        "<qelib1.inc>");
    includeResolver.enterSource(filename);
    QASM2ASTBuilder builder(context, *unit, includeResolver);
    builder.visit(program);
    return builder.failed() ? nullptr : unit;
}

} // namespace quantum::frontend::qasm2
