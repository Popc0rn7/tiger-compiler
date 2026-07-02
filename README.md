# Tiger Compiler

This repository contains a C++17 implementation of the Tiger compiler lab,
organized as a complete compiler pipeline on the `main` branch. It includes
lexing, parsing, semantic analysis, escape analysis, LLVM IR translation, a
small LLVM pass for stack-frame lowering, and runtime support for executable
Tiger programs.

Course reference: [Lab 5: Translate](https://ipads.se.sjtu.edu.cn/courses/compilers/labs/Translate.html).

## Repository Layout

- `src/straightline/`: Lab 1 straight-line program interpreter.
- `src/tiger/frontend/`: Flex scanner and Bison parser.
- `src/tiger/absyn/`, `semant/`, `escape/`: AST, type checking, and escape analysis.
- `src/tiger/translate/`, `frame/`, `llvm-pass/`: LLVM IR generation and stack-frame lowering.
- `src/tiger/runtime/`: C runtime functions linked into generated programs.
- `testdata/`: Tiger test programs and expected outputs for lab graders.
- `scripts/grade.sh`: Build-and-run grading entry point.

## Environment

The project expects Linux, CMake, Flex, Bison, Clang, LLVM development files,
and standard C++ build tools. The recommended setup is the prebuilt GHCR image:

```sh
docker pull ghcr.io/popc0rn7/tiger-compiler-env:2025
docker run --rm -it \
  -v "$PWD":/tiger-compiler \
  -w /tiger-compiler \
  ghcr.io/popc0rn7/tiger-compiler-env:2025
```

Inside the container, run the normal project commands such as `make build`,
`make gradelab5-2`, or `make gradeall`.

If you need to rebuild the environment image from this repository instead:

```sh
make docker-build
```

The original course image can also be started locally:

```sh
make docker-run
```

## Build

```sh
make build        # Release build in build/
make build-debug  # Debug build in build/
make clean        # Remove build/
make format       # Run clang-format on .h and .cc files
```

The main compiler executable used by Lab 5 is `build/test_translate`; the LLVM
lowering plugin is `build/libTigerInstSelectPass.so`.

## Usage Example

Compile and run the factorial example:

```sh
make build
cd build
mkdir -p build_tig

./test_translate ../testdata/lab5or6/testcases/tfact.tig > build_tig/tfact.1.ll
opt -load-pass-plugin=./libTigerInstSelectPass.so \
  -passes=tiger-pass build_tig/tfact.1.ll -S -o build_tig/tfact.2.ll
llc --frame-pointer=all build_tig/tfact.2.ll -o build_tig/tfact.s
clang -fPIC -fno-PIE -no-pie build_tig/tfact.s \
  ../src/tiger/runtime/runtime_llvm.c -o build_tig/tfact

./build_tig/tfact
```

Expected output:

```text
3628800
```

Use another Tiger source file by replacing
`../testdata/lab5or6/testcases/tfact.tig` with your own `.tig` path.

## Testing

Run the course graders from the repository root:

```sh
make gradelab1
make gradelab2
make gradelab3
make gradelab4
make gradelab5-1
make gradelab5-2
make gradeall
```

`gradelab5-2` exercises the end-to-end path from Tiger source to native
executable and compares program output with references under `testdata/`.
When using the GHCR image non-interactively:

```sh
docker run --rm \
  -v "$PWD":/tiger-compiler \
  -w /tiger-compiler \
  ghcr.io/popc0rn7/tiger-compiler-env:2025 \
  make gradeall
```
