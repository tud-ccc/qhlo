// RUN: quantum-opt %s | FileCheck %s

// A large selection stays compact and does not materialize an index array.
// Stop is a bound; 1000 is not selected by this progression.
func.func @large(%q: !qillr.qreg<1000>) {
  // CHECK-LABEL: @large
  // CHECK: inputAccesses = [#qillr.range<start = 1, stop = 1000, stride = 2>]
  "qillr.H"(%q) <{inputAccesses = [#qillr.range<start = 1, stop = 1000, stride = 2>]}>
    : (!qillr.qreg<1000>) -> ()
  return
}

// Bounding intervals overlap, but the selected storage locations do not.
// Duplicate checking must reason about strides rather than interval hulls.
func.func @interleaved(%q: !qillr.qreg<8>) {
  // CHECK-LABEL: @interleaved
  // CHECK: inputAccesses = [#qillr.range<start = 0, stop = 6, stride = 2>, #qillr.range<start = 1, stop = 7, stride = 2>]
  "qillr.H"(%q, %q) <{inputAccesses = [
    #qillr.range<start = 0, stop = 6, stride = 2>,
    #qillr.range<start = 1, stop = 7, stride = 2>
  ]}> : (!qillr.qreg<8>, !qillr.qreg<8>) -> ()
  return
}

// The stride magnitude must not cause signed overflow during resolution.
func.func @extreme_stride(%q: !qillr.qreg<1>) {
  // CHECK-LABEL: @extreme_stride
  "qillr.H"(%q) <{inputAccesses = [#qillr.range<start = 0, stop = 0, stride = -9223372036854775808>]}>
    : (!qillr.qreg<1>) -> ()
  return
}
