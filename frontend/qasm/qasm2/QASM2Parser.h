//===---- QASM2Parser.h - OpenQASM 2 Parser --------===//
//
// @author  Lars Schütze (lars.schuetze@tu-dresden.de)
//===----------------------------------------------------------------------===//

#ifndef QUANTUM_MLIR_FRONTEND_QASM_QASM2_QASM2PARSER_H
#define QUANTUM_MLIR_FRONTEND_QASM_QASM2_QASM2PARSER_H

#include "qasm/parsing/QASMParserSupport.h"
#include "qasm/qasm2/generated/qasm2Lexer.h"
#include "qasm/qasm2/generated/qasm2Parser.h"

namespace quantum::frontend::qasm2 {

class QASM2Parser final : public QASMParserBase<qasm2Lexer, qasm2Parser> {
public:
    using QASMParserBase::QASMParserBase;

    qasm2Parser::IncludeFileContext* parseInclude()
    { return getParser().includeFile(); }

    qasm2Parser::ProgramContext* parseProgram()
    { return getParser().program(); }
};

} // namespace quantum::frontend::qasm2

#endif // QUANTUM_MLIR_FRONTEND_QASM_QASM2_QASM2PARSER_H
