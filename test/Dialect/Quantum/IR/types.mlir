// RUN: quantum-opt %s --split-input-file --verify-diagnostics | FileCheck %s

// CHECK-LABEL: func.func private @measurements(
// CHECK-SAME: !quantum.measurement<1>, !quantum.measurement<4>)
func.func private @measurements(!quantum.measurement<1>, !quantum.measurement<4>)

// -----

// expected-error @+1 {{expected a positive measurement size}}
func.func private @zero_measurement_size(!quantum.measurement<0>)

// -----

// expected-error @+1 {{expected a positive measurement size}}
func.func private @negative_measurement_size(!quantum.measurement<-1>)
