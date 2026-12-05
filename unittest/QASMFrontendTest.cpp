#include "qasm/qasm2/QASM2Frontend.h"
#include "qasm/qasm3/QASM3Frontend.h"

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
            == (qasm2 ? "AST construction for "
                        "visitOldStyleDeclarationStatement is not implemented"
                      : "AST construction for visitStatement is not "
                        "implemented"));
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

TEST_CASE("QASM3 accepts an empty program without a version")
{
    quantum::frontend::ast::ASTContext context;
    auto* unit =
        quantum::frontend::qasm3::parseQASM3("", "empty.qasm", context);
    REQUIRE(unit != nullptr);
    CHECK(unit->statements.empty());
}

TEST_CASE("QASM3 program traversal stops at the first pending statement")
{
    quantum::frontend::ast::ASTContext context;
    std::vector<Diagnostic> diagnostics;
    context.sources.setDiagHandler(collectDiagnostic, &diagnostics);
    CHECK(
        quantum::frontend::qasm3::parseQASM3(
            "qubit q; reset q;",
            "test.qasm",
            context)
        == nullptr);
    REQUIRE(diagnostics.size() == 1);
    CHECK(
        diagnostics[0].message
        == "AST construction for visitStatement is not implemented");
}

TEST_CASE("QASM frontends retain the declared version in the compilation unit")
{
    for (const std::string version : {"2.0", "3", "3.0", "3.1"}) {
        quantum::frontend::ast::ASTContext context;
        std::vector<Diagnostic> diagnostics;
        context.sources.setDiagHandler(collectDiagnostic, &diagnostics);
        std::string source = "OPENQASM " + version + ";";
        bool qasm2 = version == "2.0";
        auto* unit = qasm2 ? quantum::frontend::qasm2::parseQASM2(
                                 source,
                                 "version.qasm",
                                 context)
                           : quantum::frontend::qasm3::parseQASM3(
                                 source,
                                 "version.qasm",
                                 context);
        REQUIRE(unit != nullptr);
        source.clear();
        CHECK(unit->version == version);
        CHECK(
            unit->language
            == (qasm2 ? quantum::frontend::ast::Language::QASM2
                      : quantum::frontend::ast::Language::QASM3));
        CHECK(unit->statements.empty());
        CHECK(diagnostics.empty());
    }
}
