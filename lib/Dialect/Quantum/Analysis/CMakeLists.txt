add_mlir_library(QuantumAnalysis
    GF2Backend.cpp
    RegisterRangesAnalysis.cpp
    PhasePolynomialAnalysis.cpp
    LinearUseAnalysis.cpp

    ENABLE_AGGREGATION
    DEPENDS
        QuantumIncGen

    LINK_LIBS PUBLIC
        LLVMSupport
)
