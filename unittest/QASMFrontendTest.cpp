#include "qasm/qasm2/QASM2Frontend.h"
#include "qasm/qasm3/QASM3Frontend.h"

#include <doctest/doctest.h>
#include <string>

TEST_CASE("QASM frontends retain the declared version in the compilation unit")
{
    for (const std::string version : {"2.0", "3", "3.0", "3.1"}) {
        quantum::frontend::ast::ASTContext context;
        unsigned diagnostics = 0;
        context.sources.setDiagHandler(
            [](const llvm::SMDiagnostic &, void* data) {
                ++*static_cast<unsigned*>(data);
            },
            &diagnostics);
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
        CHECK(diagnostics == 0);
    }
}
