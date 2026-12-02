add_mlir_dialect_library(QuantumTransforms
        AffinePhaseMerge.cpp
        Hermitian.cpp
        EliminatePhaseBeforeMeasurement.cpp
        PhasePolynomialMerge.cpp
        VerifyLinearity.cpp
        DecomposeGates.cpp

    ENABLE_AGGREGATION

    DEPENDS
        QuantumPassesIncGen

    LINK_LIBS PUBLIC
        MLIRPass
        MLIRTransforms
        MLIRTransformUtils
        QuantumAnalysis
        QuantumInterfaces
)
