add_mlir_library(QuantumAnalysis
    affine/AffineExpr.cpp
    affine/GF2AffineRelation.cpp
    affine/GF2Backend.cpp
    RegisterRangesAnalysis.cpp
    PhasePolynomialAnalysis.cpp
    LinearUseAnalysis.cpp

    ENABLE_AGGREGATION
    DEPENDS
        QuantumIncGen

    LINK_LIBS PUBLIC
        LLVMSupport
)
