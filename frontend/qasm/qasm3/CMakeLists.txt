################################################################################
# qasm3_frontend
#
# The QASM 3.x to quantum-mlir frontend project.
################################################################################

set(QASM3_GENERATED_DIR
    "${CMAKE_CURRENT_BINARY_DIR}/generated"
)

antlr_target(
    QASM3Lexer
    "${CMAKE_CURRENT_SOURCE_DIR}/qasm3Lexer.g4"

    LEXER

    PACKAGE
        quantum::frontend::qasm3

    OUTPUT_DIRECTORY
        "${QASM3_GENERATED_DIR}"
)

antlr_target(
    QASM3Parser
    "${CMAKE_CURRENT_SOURCE_DIR}/qasm3Parser.g4"

    PARSER
    VISITOR

    PACKAGE
        quantum::frontend::qasm3

    OUTPUT_DIRECTORY
        "${QASM3_GENERATED_DIR}"

    DEPENDS_ANTLR
        QASM3Lexer

    COMPILE_FLAGS
        -lib "${ANTLR_QASM3Lexer_OUTPUT_DIR}"
)

################################################################################
# Generated ANTLR Parser
################################################################################

add_library(QuantumQASM3Parser
    ${ANTLR_QASM3Lexer_CXX_OUTPUTS}
    ${ANTLR_QASM3Parser_CXX_OUTPUTS}
)

target_include_directories(QuantumQASM3Parser
    PUBLIC
        "${ANTLR_QASM3Lexer_OUTPUT_DIR}"
        "${ANTLR_QASM3Parser_OUTPUT_DIR}"
)

target_link_libraries(QuantumQASM3Parser
    PUBLIC
        antlr4_static
)

################################################################################
# Embedded stdgates.inc
################################################################################

set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/stdgates.inc"
)

file(READ
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/stdgates.inc"
    STDGATES_SOURCE
)

set(QASM3_GENERATED_RESOURCE_DIR
    "${CMAKE_CURRENT_BINARY_DIR}/resources"
)

file(MAKE_DIRECTORY
    "${QASM3_GENERATED_RESOURCE_DIR}"
)

configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/StdGates.h.in"
    "${QASM3_GENERATED_RESOURCE_DIR}/StdGates.h"
    @ONLY
)

################################################################################
# The QASM 3.x frontend
################################################################################

set(LLVM_REQUIRES_RTTI ON)
set(LLVM_REQUIRES_EH ON)

add_library(QuantumQASM3Frontend
    QASM3Frontend.cpp
    QASM3ASTBuilder.cpp
)

llvm_update_compile_flags(QuantumQASM3Frontend)

target_link_libraries(QuantumQASM3Frontend
    PRIVATE
        QuantumQASM3Parser
    PUBLIC
        QuantumQASMAST
        QuantumQASMParsing
)

target_include_directories(QuantumQASM3Frontend
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}/../..>
)
