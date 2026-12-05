//===---- QASM3Parser.h - OpenQASM 3 Parser --------===//
//
// @author  Lars Schütze (lars.schuetze@tu-dresden.de)
//===----------------------------------------------------------------------===//

#ifndef QUANTUM_MLIR_FRONTEND_QASM_QASM3_QASM3PARSER_H
#define QUANTUM_MLIR_FRONTEND_QASM_QASM3_QASM3PARSER_H

#include "qasm/parsing/QASMParserSupport.h"
#include "qasm/qasm3/generated/qasm3Lexer.h"
#include "qasm/qasm3/generated/qasm3Parser.h"

namespace quantum::frontend::qasm3 {

class QASM3Parser final : public QASMParserBase<qasm3Lexer, qasm3Parser> {
public:
    using QASMParserBase::QASMParserBase;

    qasm3Parser::ProgramContext* parseInclude()
    { return getParser().program(); }

    qasm3Parser::ProgramContext* parseProgram()
    { return getParser().program(); }
};

} // namespace quantum::frontend::qasm3

#endif // QUANTUM_MLIR_FRONTEND_QASM_QASM3_QASM3PARSER_H
