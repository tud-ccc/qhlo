#include "QASM2Frontend.h"
#include "QASM3Frontend.h"

#include <doctest/doctest.h>
#include <string>
#include <vector>

namespace {
struct Diagnostic {
    std::string message;
    llvm::SMLoc location;
};

void collectDiagnostic(const llvm::SMDiagnostic &diagnostic, void* data)
{
    static_cast<std::vector<Diagnostic>*>(data)->push_back(
        {diagnostic.getMessage().str(), diagnostic.getLoc()});
}
} // namespace

TEST_CASE("QASM frontends invoke AST visitors and propagate pending failures")
{
    for (bool qasm2 : {true, false}) {
        quantum::frontend::ast::ASTContext context;
        std::vector<Diagnostic> diagnostics;
        context.sources.setDiagHandler(collectDiagnostic, &diagnostics);
        std::string source =
            qasm2 ? "OPENQASM 2.0; qreg q[1];" : "OPENQASM 3.0; qubit q;";
        auto* unit = qasm2 ? quantum::frontend::qasm2::parseQASM2(
                                 source,
                                 "test.qasm",
                                 context)
                           : quantum::frontend::qasm3::parseQASM3(
                                 source,
                                 "test.qasm",
                                 context);
        CHECK(unit == nullptr);
        REQUIRE(diagnostics.size() == 1);
        CHECK(
            diagnostics[0].message
            == "AST construction for visitProgram is not implemented");
        source.clear();
        CHECK(
            context.sources.getMemoryBuffer(1)->getBufferIdentifier()
            == "test.qasm");
        CHECK_FALSE(context.sources.getMemoryBuffer(1)->getBuffer().empty());
    }
}

TEST_CASE("QASM frontends stop before visiting malformed syntax")
{
    for (bool qasm2 : {true, false}) {
        quantum::frontend::ast::ASTContext context;
        std::vector<Diagnostic> diagnostics;
        context.sources.setDiagHandler(collectDiagnostic, &diagnostics);
        auto* unit = qasm2 ? quantum::frontend::qasm2::parseQASM2(
                                 "OPENQASM 2.0; qreg q[;",
                                 "bad.qasm",
                                 context)
                           : quantum::frontend::qasm3::parseQASM3(
                                 "OPENQASM 3.0; qubit[;",
                                 "bad.qasm",
                                 context);
        CHECK(unit == nullptr);
        REQUIRE_FALSE(diagnostics.empty());
        for (const auto &diagnostic : diagnostics)
            CHECK(
                diagnostic.message.find("AST construction")
                == std::string::npos);
    }
}

TEST_CASE("QASM lexer diagnostics retain UTF-8 byte locations")
{
    quantum::frontend::ast::ASTContext context;
    std::vector<Diagnostic> diagnostics;
    context.sources.setDiagHandler(collectDiagnostic, &diagnostics);
    const std::string source = "OPENQASM 3.0;\nqubit π; `\n";
    CHECK(
        quantum::frontend::qasm3::parseQASM3(source, "unicode.qasm", context)
        == nullptr);
    REQUIRE(diagnostics.size() == 1);
    const auto* buffer = context.sources.getMemoryBuffer(1);
    CHECK(
        diagnostics[0].location.getPointer() - buffer->getBufferStart()
        == static_cast<ptrdiff_t>(source.find('`')));
}
