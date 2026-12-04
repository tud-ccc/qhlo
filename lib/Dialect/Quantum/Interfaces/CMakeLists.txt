add_mlir_library(QuantumInterfaces
    InferAffineSupportInterface.cpp
    InferRegisterMappingInterface.cpp
    InferPhasePolynomialInterface.cpp
    NativePhaseOpInterface.cpp

    ENABLE_AGGREGATION
    DEPENDS
        QuantumIncGen

    LINK_LIBS PUBLIC
        QuantumAnalysis
)
