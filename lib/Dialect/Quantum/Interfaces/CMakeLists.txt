add_mlir_library(QuantumInterfaces
    InferAffineSupportInterface.cpp
    InferRegisterRangesInterface.cpp
    InferPhasePolynomialInterface.cpp
    NativePhaseOpInterface.cpp

    ENABLE_AGGREGATION
    DEPENDS
        QuantumIncGen

    LINK_LIBS PUBLIC
        QuantumAnalysis
)
