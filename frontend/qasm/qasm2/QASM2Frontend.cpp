//===---- QASM2Frontend.h -  OpenQASM 2.0 Quantum Frontend ----------------===//
//
// @author  Lars Schütze (lars.schuetze@tu-dresden.de)
//===----------------------------------------------------------------------===//

#include "QASM2Frontend.h"

#include <llvm/Support/MemoryBuffer.h>

namespace quantum::frontend::qasm2 {

ast::CompilationUnit* parseQASM2(
    llvm::StringRef source,
    llvm::StringRef filename,
    ast::ASTContext &context)
{
    // The parser visitor will fill the declared version and statements.
    return context.addUnit(
        ast::Language::QASM2,
        {},
        llvm::MemoryBuffer::getMemBufferCopy(source, filename));
}

} // namespace quantum::frontend::qasm2
