# Building QHLO dependencies and optional components

The [README](../README.md) contains the basic QHLO build and test commands.
The commands below assume a Unix shell and a checkout of QHLO. Replace example
paths with your own.

## LLVM / MLIR

QHLO requires LLVM/MLIR 23.1.1. To build it from source:

```sh
export LLVM_SRC="$HOME/src/llvm-project"
export LLVM_BUILD="$LLVM_SRC/build"

git clone --depth 1 --branch llvmorg-23.1.1 \
  https://github.com/llvm/llvm-project.git "$LLVM_SRC"

cmake -S "$LLVM_SRC/llvm" -B "$LLVM_BUILD" -G Ninja \
  -DCMAKE_BUILD_TYPE=Debug \
  -DLLVM_ENABLE_PROJECTS=mlir \
  -DLLVM_TARGETS_TO_BUILD=host \
  -DLLVM_ENABLE_ASSERTIONS=ON \
  -DLLVM_BUILD_TOOLS=ON \
  -DLLVM_OPTIMIZED_TABLEGEN=ON \
  -DBUILD_SHARED_LIBS=ON \
  -DMLIR_ENABLE_EXECUTION_ENGINE=ON
cmake --build "$LLVM_BUILD" --parallel
```

The package directories used by QHLO are `$LLVM_BUILD/lib/cmake/llvm` and
`$LLVM_BUILD/lib/cmake/mlir`. Check the selected build with
`"$LLVM_BUILD/bin/mlir-opt" --version`.

Leave symbol visibility to LLVM's build system. No explicit
`CMAKE_C_VISIBILITY_PRESET`, `CMAKE_CXX_VISIBILITY_PRESET` or
`CMAKE_VISIBILITY_INLINES_HIDDEN` overrides are required by QHLO.

## Python bindings

Python bindings require Python 3.12+ and a Python-enabled LLVM/MLIR build.
From the QHLO repository root, create the environment and install dependencies:

```sh
uv venv .venv --seed -p 3.12
source .venv/bin/activate
uv pip install -r requirements.txt
uv pip install -r "$LLVM_SRC/mlir/python/requirements.txt"
```

Add Python support to the LLVM configuration above, using the same interpreter
that will be used with QHLO:

```sh
cmake -S "$LLVM_SRC/llvm" -B "$LLVM_BUILD" \
  -DMLIR_ENABLE_BINDINGS_PYTHON=ON \
  -DMLIR_BUILD_MLIR_C_DYLIB=ON \
  -DPython3_EXECUTABLE="$VIRTUAL_ENV/bin/python3"
cmake --build "$LLVM_BUILD" --parallel
```

Then enable QHLO's bindings in the build configured by the README:

```sh
cmake -S . -B build/llvm-23.1.1 \
  -DMLIR_ENABLE_BINDINGS_PYTHON=ON \
  -DPython3_EXECUTABLE="$VIRTUAL_ENV/bin/python3"
cmake --build build/llvm-23.1.1 --parallel
export PYTHONPATH="$PWD/build/llvm-23.1.1/python_packages/quantum${PYTHONPATH:+:$PYTHONPATH}"
python3 -c 'from mlir_quantum.dialects import quantum, qillr, qpu'
```

The native OpenQASM frontends do not require these Python bindings.
If imports fail, check that LLVM and QHLO use the same Python environment and
that the generated package directory is on `PYTHONPATH`.

## QIR Runner

The tested QIR Runner setup uses version 0.7.6 with local patches. This guide
does not yet provide a published patch set, so the runtime setup below assumes
you already have a compatible patched checkout. Keep `BACKEND_QIR=OFF` otherwise.
Build the patched checkout with Rust/Cargo:

```sh
export QIR_SRC="$HOME/src/qir-runner"
cargo build --manifest-path "$QIR_SRC/Cargo.toml" --release
```

Enable runtime integration in QHLO:

```sh
cmake -S . -B build/llvm-23.1.1 \
  -DBACKEND_QIR=ON \
  -DQIR_DIR="$QIR_SRC/target/release/deps"
cmake --build build/llvm-23.1.1 --parallel
cmake --build build/llvm-23.1.1 --target check-quantum-mlir-integration
```

`QIR_DIR` must contain the built `qir_backend` and `qir_stdlib` shared libraries.
Use `-DBACKEND_QIR=OFF` when runtime integration is not needed.

## Local CMake presets

The repository does not ship a `CMakePresets.json`. You can define a standalone,
uncommitted `CMakeUserPresets.json` in the repository root. For example:

```json
{
  "version": 3,
  "configurePresets": [
    {
      "name": "local-llvm-23.1.1",
      "generator": "Ninja",
      "binaryDir": "${sourceDir}/build/llvm-23.1.1",
      "cacheVariables": {
        "CMAKE_BUILD_TYPE": "Debug",
        "LLVM_DIR": "/absolute/path/to/llvm/build/lib/cmake/llvm",
        "MLIR_DIR": "/absolute/path/to/llvm/build/lib/cmake/mlir",
        "FRONTEND_QASM": "ON",
        "BACKEND_QIR": "OFF",
        "MLIR_ENABLE_BINDINGS_PYTHON": "OFF",
        "BUILD_TESTING": "ON"
      }
    }
  ],
  "buildPresets": [
    {
      "name": "local-llvm-23.1.1",
      "configurePreset": "local-llvm-23.1.1"
    }
  ]
}
```

Configure and build with:

```sh
cmake --preset local-llvm-23.1.1
cmake --build --preset local-llvm-23.1.1
```

## Configuration reference

| Option | Purpose |
| --- | --- |
| `LLVM_DIR`, `MLIR_DIR` | CMake packages from the same LLVM/MLIR build. |
| `FRONTEND_QASM` | Build native OpenQASM frontends; defaults to `ON`. |
| `BACKEND_QIR` | Enable QIR Runner integration; defaults to `ON`. Set `QIR_DIR` or disable it explicitly. |
| `MLIR_ENABLE_BINDINGS_PYTHON` | Enable QHLO's Python bindings; requires Python-enabled MLIR. |
| `Python3_EXECUTABLE` | Interpreter for the Python bindings. |
| `BUILD_TESTING` | Build C++ unit tests; requires doctest. |
| `CMAKE_EXPORT_COMPILE_COMMANDS` | Generate a compilation database for tools such as clangd. |

Use a new build directory when changing LLVM versions. Inspect `LLVM_DIR` and
`MLIR_DIR` in that directory's `CMakeCache.txt` if CMake selects an unexpected
installation. Even with `FRONTEND_QASM=OFF`, the current configuration still
sets up ANTLR and requires Java.
