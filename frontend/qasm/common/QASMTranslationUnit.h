//===---- QASMTranslationUnit.h -  OpenQASM Translation Unit -----------===//
//
// @author  Lars Schütze (lars.schuetze@tu-dresden.de)
//===----------------------------------------------------------------------===//

#ifndef QUANTUM_MLIR_FRONTEND_QASM_COMMON_QASMTRANSLATIONUNIT_H
#define QUANTUM_MLIR_FRONTEND_QASM_COMMON_QASMTRANSLATIONUNIT_H

#include <antlr4-runtime.h>
#include <llvm/ADT/StringRef.h>
#include <llvm/Support/SourceMgr.h>
#include <string>

namespace quantum::frontend {

inline llvm::SMLoc getSourceLocation(
    llvm::SourceMgr &sources,
    unsigned sourceBuffer,
    size_t line,
    size_t column)
{
    const auto* buffer = sources.getMemoryBuffer(sourceBuffer);
    auto start = sources.FindLocForLineAndColumn(sourceBuffer, line, 1);
    const char* position =
        start.isValid() ? start.getPointer() : buffer->getBufferEnd();
    // ANTLR columns count Unicode code points; SourceMgr uses byte offsets.
    for (size_t i = 0; i < column && position < buffer->getBufferEnd()
                       && *position != '\n' && *position != '\r';
         ++i) {
        ++position;
        while (position < buffer->getBufferEnd()
               && (static_cast<unsigned char>(*position) & 0xC0) == 0x80)
            ++position;
    }
    return llvm::SMLoc::getFromPointer(position);
}

inline llvm::SMRange getSourceRange(
    llvm::SourceMgr &sources,
    unsigned sourceBuffer,
    antlr4::Token* token)
{
    auto start = getSourceLocation(
        sources,
        sourceBuffer,
        token->getLine(),
        token->getCharPositionInLine());
    return {
        start,
        llvm::SMLoc::getFromPointer(
            start.getPointer() + token->getText().size())};
}

inline llvm::SMRange getSourceRange(
    llvm::SourceMgr &sources,
    unsigned sourceBuffer,
    antlr4::ParserRuleContext* ctx)
{
    auto* start = ctx->getStart();
    auto* stop = ctx->getStop();
    auto end = getSourceLocation(
        sources,
        sourceBuffer,
        stop->getLine(),
        stop->getCharPositionInLine());
    return {
        getSourceLocation(
            sources,
            sourceBuffer,
            start->getLine(),
            start->getCharPositionInLine()),
        llvm::SMLoc::getFromPointer(end.getPointer() + stop->getText().size())};
}

class QASMErrorListener final : public antlr4::BaseErrorListener {
public:
    QASMErrorListener(llvm::SourceMgr &sources, unsigned sourceBuffer)
            : sources(sources),
              sourceBuffer(sourceBuffer)
    {}

    void syntaxError(
        antlr4::Recognizer*,
        antlr4::Token*,
        size_t line,
        size_t charPositionInLine,
        const std::string &message,
        std::exception_ptr) override
    {
        hadError = true;
        sources.PrintMessage(
            getSourceLocation(sources, sourceBuffer, line, charPositionInLine),
            llvm::SourceMgr::DK_Error,
            message);
    }

    bool failed() const { return hadError; }

private:
    llvm::SourceMgr &sources;
    unsigned sourceBuffer;
    bool hadError = false;
};

template<typename LexerT, typename ParserT>
class ParsedQASMSource {
public:
    ParsedQASMSource(llvm::SourceMgr &sources, unsigned sourceBuffer)
            : errorListener(sources, sourceBuffer),
              source(sources.getMemoryBuffer(sourceBuffer)->getBuffer().str()),
              filename(sources.getMemoryBuffer(sourceBuffer)
                           ->getBufferIdentifier()
                           .str()),
              input(this->source),
              lexer(&input),
              tokens(&lexer),
              parser(&tokens)
    {
        lexer.removeErrorListeners();
        lexer.addErrorListener(&errorListener);

        parser.removeErrorListeners();
        parser.addErrorListener(&errorListener);

        tokens.fill();
    }

    // ANTLR objects retain pointers to other members of this source.
    ParsedQASMSource(const ParsedQASMSource &) = delete;
    ParsedQASMSource &operator=(const ParsedQASMSource &) = delete;
    ParsedQASMSource(ParsedQASMSource &&) = delete;
    ParsedQASMSource &operator=(ParsedQASMSource &&) = delete;

    llvm::StringRef getFilename() const { return filename; }

    bool failed() const { return errorListener.failed(); }

protected:
    ParserT &getParser() { return parser; }

private:
    QASMErrorListener errorListener;
    // Declaration order matters because later objects reference earlier
    // ones.
    std::string source;
    std::string filename;

    antlr4::ANTLRInputStream input;
    LexerT lexer;
    antlr4::CommonTokenStream tokens;
    ParserT parser;
};

} // namespace quantum::frontend

#endif // QUANTUM_MLIR_FRONTEND_QASM_COMMON_QASMTRANSLATIONUNIT_H
