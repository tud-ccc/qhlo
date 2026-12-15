//===---- IncludeResolver.h -  OpenQASM Include Resolution ----------===//
//
// @author  Lars Schütze (lars.schuetze@tu-dresden.de)
//===----------------------------------------------------------------------===//

#ifndef QUANTUM_MLIR_FRONTEND_QASM_PARSING_INCLUDERESOLVER_H
#define QUANTUM_MLIR_FRONTEND_QASM_PARSING_INCLUDERESOLVER_H

#include "llvm/ADT/SmallVector.h"
#include "llvm/ADT/StringMap.h"
#include "llvm/ADT/StringRef.h"
#include "llvm/Support/Error.h"

#include <string>

namespace quantum::frontend {

struct ResolvedInclude {
    std::string filename;
    std::string source;
};

class IncludeResolver {
public:
    /// Register a source used when no filesystem include is found.
    void addFallback(
        llvm::StringRef name,
        llvm::StringRef source,
        llvm::StringRef logicalFilename);

    void addSearchPath(llvm::StringRef path);

    [[nodiscard]]
    llvm::Expected<ResolvedInclude>
    resolve(llvm::StringRef includeName, llvm::StringRef includingFile) const;

    // Only the active chain participates in cycle detection; repeated includes
    // create separate compilation units.
    bool isSourceActive(llvm::StringRef filename) const;
    void enterSource(llvm::StringRef filename);
    void leaveSource();

private:
    llvm::SmallVector<std::string> activeSources;
    llvm::StringMap<ResolvedInclude> fallbacks;
    llvm::SmallVector<std::string> searchPaths;
};

} // namespace quantum::frontend

#endif // QUANTUM_MLIR_FRONTEND_QASM_PARSING_INCLUDERESOLVER_H
