add_library(QuantumQASMParsing
    QASMIncludeResolver.cpp
)

llvm_update_compile_flags(QuantumQASMParsing)

target_include_directories(QuantumQASMParsing
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/../..>
)

target_link_libraries(QuantumQASMParsing
    PUBLIC
        LLVMSupport
        antlr4_static
)
