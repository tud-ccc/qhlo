add_mlir_dialect_library(QILLRTransforms
        ExpandRegisterAccesses.cpp
        DecomposeUGates.cpp
        ReplaceRepeatedMeasurementReads.cpp

    ENABLE_AGGREGATION

    DEPENDS
        QILLRPassesIncGen

    LINK_LIBS PUBLIC
        QPUIR
        MLIRPass
        MLIRTransforms
        MLIRTransformUtils
)
