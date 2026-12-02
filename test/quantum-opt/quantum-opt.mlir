// RUN: quantum-opt --show-dialects | FileCheck %s --implicit-check-not=rvsdg
// CHECK: Available Dialects:
// CHECK-DAG: quantum
// CHECK-DAG: qillr
// CHECK-DAG: qpu

// RUN: quantum-opt --help | FileCheck %s --check-prefix=HELP --implicit-check-not=rvsdg
// HELP: convert-quantum-to-qillr
