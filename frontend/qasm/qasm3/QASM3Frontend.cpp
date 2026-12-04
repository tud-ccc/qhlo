//===---- QASM3Frontend.cpp -  OpenQASM 3 Frontend ----------------------===//
//
// @author  Lars Schütze (lars.schuetze@tu-dresden.de)
//===----------------------------------------------------------------------===//

#include "QASM3Frontend.h"

#include <llvm/Support/MemoryBuffer.h>

namespace quantum::frontend::qasm3 {

ast::CompilationUnit* parseQASM3(
    llvm::StringRef source,
    llvm::StringRef filename,
    ast::ASTContext &context)
{
    // The parser visitor will fill the declared version and statements.
    return context.addUnit(
        ast::Language::QASM3,
        {},
        llvm::MemoryBuffer::getMemBufferCopy(source, filename));
}

} // namespace quantum::frontend::qasm3
