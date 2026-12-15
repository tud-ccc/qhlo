//===---- QASM3Frontend.cpp -  OpenQASM 3 Frontend ----------------------===//
//
// @author  Lars Schütze (lars.schuetze@tu-dresden.de)
//===----------------------------------------------------------------------===//

#include "qasm/qasm3/QASM3Frontend.h"

#include "qasm/qasm3/QASM3ASTBuilder.h"
#include "qasm/qasm3/QASM3Parser.h"
#include "qasm/qasm3/resources/StdGates.h"

#include <llvm/Support/MemoryBuffer.h>

namespace quantum::frontend::qasm3 {

ast::CompilationUnit* parseQASM3(
    llvm::StringRef source,
    llvm::StringRef filename,
    ast::ASTContext &context)
{
    auto* unit = context.addUnit(
        ast::Language::QASM3,
        {},
        llvm::MemoryBuffer::getMemBufferCopy(source, filename));

    QASM3Parser parsed(context.sources, unit->sourceBuffer);
    if (parsed.failed()) return nullptr;
    auto* program = parsed.parseProgram();
    if (!program || parsed.failed()) return nullptr;

    IncludeResolver includeResolver;
    includeResolver.addFallback(
        "stdgates.inc",
        getStdGatesSource(),
        "<stdgates.inc>");
    includeResolver.enterSource(filename);
    QASM3ASTBuilder builder(context, *unit, includeResolver);
    builder.visit(program);
    return builder.failed() ? nullptr : unit;
}

} // namespace quantum::frontend::qasm3
