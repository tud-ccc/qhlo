add_mlir_conversion_library(QILLRToQuantum
    CallableBindingAnalysis.cpp
    GateStatePromotionModels.cpp
    QuantumStatePromotionPolicy.cpp
    QILLRToQuantum.cpp
    StatePromotionModels.cpp
    SCFStatePromotionModels.cpp
    StatePromotionUtils.cpp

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
