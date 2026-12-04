//===---- QASM3Frontend.cpp -  OpenQASM 3 Frontend ----------------------===//
//
// @author  Lars Schütze (lars.schuetze@tu-dresden.de)
//===----------------------------------------------------------------------===//

#include "QASM3Frontend.h"

#include "QASM3TranslationUnit.h"
#include "QASM3Visitor.h"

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

    ParsedQASM3Source parsed(context.sources, unit->sourceBuffer);
    if (parsed.failed()) return nullptr;
    auto* program = parsed.parseProgram();
    if (!program || parsed.failed()) return nullptr;

    QASMIncludeResolver includeResolver;
    includeResolver.enterSource(filename);
    QASM3Visitor visitor(context, *unit, includeResolver);
    visitor.visit(program);
    return visitor.failed() ? nullptr : unit;
}

} // namespace quantum::frontend::qasm3
