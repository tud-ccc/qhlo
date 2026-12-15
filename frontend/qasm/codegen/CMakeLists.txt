add_mlir_library(QuantumQASMMLIRGen
    MLIRGen.cpp
    NativeQuantumGate.cpp

    EXCLUDE_FROM_LIBMLIR

    LINK_LIBS
    PRIVATE
        QuantumQASMAST
        MLIRIR
        MLIRSupport
)
