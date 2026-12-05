add_mlir_library(QuantumQASMMLIRGen
    QASMMLIRGen.cpp
    NativeQuantumGate.cpp

    EXCLUDE_FROM_LIBMLIR

    LINK_LIBS
    PRIVATE
        QuantumQASMAST
        MLIRIR
        MLIRSupport
)
