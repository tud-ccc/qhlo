add_mlir_conversion_library(QILLRToQuantum
    CallableBindingAnalysis.cpp
    QILLRToQuantum.cpp
    StatePromotionModels.cpp
    SCFStatePromotionModels.cpp

    DEPENDS
        ConversionIncGen
        StatePromotionInterfacesIncGen

    LINK_LIBS PUBLIC
        StatePromotion
        QILLRIR
        QuantumIR
        QPUIR
        MLIRFuncDialect
        MLIRSCFDialect
        MLIRTransformUtils
)
