add_library(QuantumQASMAST INTERFACE)

target_include_directories(QuantumQASMAST
    INTERFACE
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/../..>
)

target_link_libraries(QuantumQASMAST INTERFACE LLVMSupport)
