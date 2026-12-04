/// Implements the QILLR dialect attributes.
///
/// @file
/// @author     Lars Schütze (lars.schuetze@tu-dresden.de)

#include "quantum-mlir/Dialect/QILLR/IR/QILLRAttributes.h"

#include "mlir/IR/Builders.h"
#include "mlir/IR/DialectImplementation.h"
#include "quantum-mlir/Dialect/QILLR/IR/QILLR.h"

#include "llvm/ADT/TypeSwitch.h"

using namespace mlir;
using namespace mlir::qillr;

//===- Generated implementation -------------------------------------------===//

#define GET_ATTRDEF_CLASSES
#include "quantum-mlir/Dialect/QILLR/IR/QILLRAttributes.cpp.inc"

//===----------------------------------------------------------------------===//

//===----------------------------------------------------------------------===//
// QILLRDialect
//===----------------------------------------------------------------------===//

LogicalResult RangeAttr::verify(
    llvm::function_ref<InFlightDiagnostic()> emitError,
    int64_t start,
    int64_t stop,
    int64_t stride)
{
    if (start < 0 || stop < 0)
        return emitError() << "range bounds must be nonnegative";
    if (stride == 0) return emitError() << "range stride must be nonzero";
    if ((stride > 0 && start > stop) || (stride < 0 && start < stop))
        return emitError() << "range must select at least one element";
    return success();
}

uint64_t RangeAttr::getNumElements() const
{
    uint64_t distance = getStart() <= getStop()
                            ? static_cast<uint64_t>(getStop() - getStart())
                            : static_cast<uint64_t>(getStart() - getStop());
    // Unsigned negation also handles INT64_MIN without signed overflow.
    uint64_t step = getStride() > 0
                        ? static_cast<uint64_t>(getStride())
                        : uint64_t(0) - static_cast<uint64_t>(getStride());
    return distance / step + 1;
}

void QILLRDialect::registerAttributes()
{
    addAttributes<
#define GET_ATTRDEF_LIST
#include "quantum-mlir/Dialect/QILLR/IR/QILLRAttributes.cpp.inc"
        >();
}
