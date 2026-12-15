// RUN: quantum-opt %s --split-input-file --verify-diagnostics | FileCheck %s

// CHECK-LABEL: func.func private @measurements(
// CHECK-SAME: !qpu.measurement<1>, !qpu.measurement<4>)
func.func private @measurements(!qpu.measurement<1>, !qpu.measurement<4>)

// -----

// expected-error @+1 {{expected a positive measurement size}}
func.func private @zero_measurement_size(!qpu.measurement<0>)

// -----

// expected-error @+1 {{expected a positive measurement size}}
func.func private @negative_measurement_size(!qpu.measurement<-1>)
