add_mlir_library(QuantumAnalysis
    AffinePhaseAnalysis.cpp
    AffinePhaseAnalysisState.cpp
    AffinePhaseRegionInterfaces.cpp
    AffinePhaseAnalysisPrinter.cpp
    AffinePhaseCandidates.cpp
    AffinePhaseAnalysisStorage.cpp
    affine/AffineExpr.cpp
    affine/GF2AffineRelation.cpp
    affine/GF2Backend.cpp
    RegisterRangesAnalysis.cpp
    PhasePolynomialAnalysis.cpp
    LinearUseAnalysis.cpp

    ENABLE_AGGREGATION
    DEPENDS
        QuantumIncGen
        QPUIncGen

    LINK_LIBS PUBLIC
        LLVMSupport
        MLIRAnalysis
        MLIRIR
        MLIRCallInterfaces
        MLIRControlFlowInterfaces
        MLIRSideEffectInterfaces
        MLIRSCFDialect
        MLIRTransformUtils
)

# As with PhasePolynomialAnalysis, dialect implementations are supplied by
# consuming tools. QuantumIR links QuantumTransforms -> QuantumAnalysis, so
# linking it here would create an object-library dependency cycle.
