# QHLO

QHLO is an MLIR-based compiler infrastructure for hybrid quantum-classical
programs. It provides the Quantum, QILLR and QPU dialects, quantum analyses and
optimizations, OpenQASM frontends and export, and lowering to LLVM IR and
[QIR](https://github.com/qir-alliance/qir-spec). Python bindings and execution
through [QIR Runner](https://github.com/qir-alliance/qir-runner) are optional.

The project is under active development; dialects and APIs may change.

## Build

Requires LLVM/MLIR **23.1.1**, a C++20 compiler, CMake 3.23+, Ninja, a Java runtime
for ANTLR, and [doctest](https://github.com/doctest/doctest) for C++ unit tests.
Configuration downloads ANTLR 4.12.0. See the [build guide](docs/building.md) for
building LLVM/MLIR, Python bindings, QIR Runner and local presets.

From the repository root, with `LLVM_BUILD` pointing to your LLVM build directory:

```sh
cmake -S . -B build/llvm-23.1.1 -G Ninja \
  -DCMAKE_BUILD_TYPE=Debug \
  -DLLVM_DIR="$LLVM_BUILD/lib/cmake/llvm" \
  -DMLIR_DIR="$LLVM_BUILD/lib/cmake/mlir" \
  -DFRONTEND_QASM=ON \
  -DBACKEND_QIR=OFF \
  -DMLIR_ENABLE_BINDINGS_PYTHON=OFF \
  -DBUILD_TESTING=ON
cmake --build build/llvm-23.1.1 --parallel
```

This builds the compiler and native OpenQASM frontends. The tools are in
`build/llvm-23.1.1/bin`: `quantum-opt`, `quantum-qasm` and `quantum-translate`.
Use a separate build directory for each LLVM version.

## Test and develop

```sh
cmake --build build/llvm-23.1.1 --target check-quantum-mlir-all
```

For focused checks, use `check-quantum-mlir-compiler`, `-frontend`, `-backend`,
`-integration` or `-unit`. Tests requiring disabled components are skipped.

Install development tools in a Python 3.12+ environment:

```sh
uv venv .venv --seed -p 3.12
source .venv/bin/activate
uv pip install -r requirements.txt
pre-commit install
pre-commit run --all-files
```

Compiler sources are in `include/` and `lib/`, frontends in `frontend/`,
command-line tools in `tools/`, and tests in `test/` and `unittest/`.
See [CONTRIBUTING.md](CONTRIBUTING.md) for issue reporting, triage and contribution
guidelines.

## License

[BSD 3-Clause Clear](LICENSE.txt).
