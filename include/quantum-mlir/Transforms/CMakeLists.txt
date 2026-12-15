set(LLVM_TARGET_DEFINITIONS StatePromotionInterfaces.td)
mlir_tablegen(StatePromotionInterfaces.h.inc -gen-op-interface-decls)
mlir_tablegen(StatePromotionInterfaces.cpp.inc -gen-op-interface-defs)
add_public_tablegen_target(StatePromotionInterfacesIncGen)
