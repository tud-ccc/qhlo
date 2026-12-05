################################################################################
# qasm2_frontend
#
# The QASM 2.0 to quantum-mlir frontend project.
################################################################################

set(QASM2_GENERATED_DIR
    "${CMAKE_CURRENT_BINARY_DIR}/generated"
)

antlr_target(
    QASM2Lexer
    "${CMAKE_CURRENT_SOURCE_DIR}/qasm2Lexer.g4"

    LEXER

    PACKAGE
        quantum::frontend::qasm2

    OUTPUT_DIRECTORY
        "${QASM2_GENERATED_DIR}"
)

antlr_target(
    QASM2Parser
    "${CMAKE_CURRENT_SOURCE_DIR}/qasm2Parser.g4"

    PARSER
    VISITOR

    PACKAGE
        quantum::frontend::qasm2

    OUTPUT_DIRECTORY
        "${QASM2_GENERATED_DIR}"

    DEPENDS_ANTLR
        QASM2Lexer

    COMPILE_FLAGS
        -lib "${ANTLR_QASM2Lexer_OUTPUT_DIR}"
)

################################################################################
# Generated ANTLR Parser
################################################################################

add_library(QuantumQASM2Parser
    ${ANTLR_QASM2Lexer_CXX_OUTPUTS}
    ${ANTLR_QASM2Parser_CXX_OUTPUTS}
)

target_include_directories(QuantumQASM2Parser
    PUBLIC
        "${ANTLR_QASM2Lexer_OUTPUT_DIR}"
        "${ANTLR_QASM2Parser_OUTPUT_DIR}"
)

target_link_libraries(QuantumQASM2Parser
    PUBLIC
        antlr4_static
)

################################################################################
# Embedded qelib1.inc
################################################################################

file(
    READ
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/qelib1.inc"
    QELIB1_SOURCE
)

set(QASM2_GENERATED_RESOURCE_DIR
    "${CMAKE_CURRENT_BINARY_DIR}/resources"
)

file(MAKE_DIRECTORY
    "${QASM2_GENERATED_RESOURCE_DIR}"
)

configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/QELib1.h.in"
    "${QASM2_GENERATED_RESOURCE_DIR}/QELib1.h"
    @ONLY
)

################################################################################
# The QASM 2.0 frontend
################################################################################

set(LLVM_REQUIRES_RTTI ON)
set(LLVM_REQUIRES_EH ON)

add_library(QuantumQASM2Frontend
    QASM2Frontend.cpp
    QASM2ASTBuilder.cpp
)

llvm_update_compile_flags(QuantumQASM2Frontend)

target_link_libraries(QuantumQASM2Frontend
    PRIVATE
        QuantumQASM2Parser
    PUBLIC
        QuantumQASMAST
        QuantumQASMParsing
)

target_include_directories(QuantumQASM2Frontend
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}/../..>
)
