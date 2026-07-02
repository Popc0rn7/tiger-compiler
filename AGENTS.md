# Repository Guidelines

## Project Structure & Module Organization

This repository is a C++17 Tiger compiler lab. Lab 1 straight-line program
code lives in `src/straightline/`; the main compiler is organized under
`src/tiger/` by phase and support library, including `absyn`, `escape`,
`semant`, `translate`, `frame`, `codegen`, `llvm-pass`, and `main`. Runtime C
support is in `src/tiger/runtime/`. Test inputs and expected outputs are in
`testdata/lab*/`, with Lab 5/6 cases grouped under `testdata/lab5or6/`.
Documentation and implementation notes belong in `doc/` or `examples/`.

## Build, Test, and Development Commands

- `make build`: configure a Release build in `build/` and compile all targets.
- `make build-debug`: configure a Debug build with optimizations disabled.
- `make clean`: remove the generated `build/` directory.
- `make format`: run `clang-format` on all `.h` and `.cc` files.
- `make gradelab5-1` / `make gradelab5-2`: run the current lab graders.
- `make gradeall`: run all available lab grading scripts.
- `make docker-run`: enter the course Docker environment with this repo mounted.

For targeted work, CMake targets such as `test_semant`, `test_translate`, and
`TigerInstSelectPass` are built through `scripts/grade.sh` or from `build/`.

## Coding Style & Naming Conventions

Use the repository `.clang-format`: LLVM-based, 2-space indentation, 80-column
limit, attached braces, no tabs, and right-aligned pointers. Keep C++ sources as
`.cc` and headers as `.h`. Follow the existing namespace and class naming in
each compiler phase; prefer descriptive phase-specific names over abbreviations.

## Testing Guidelines

Graders in `scripts/grade.sh` compare compiler output with references in
`testdata/`. Add new Tiger cases as `.tig` files under the matching
`testdata/lab*/testcases/` directory and add expected output under `refs/`.
Before submitting compiler changes, run the relevant `make gradelab*` target and
`make gradeall` when touching shared frontend, semantic, translation, or frame
logic.

## Commit & Pull Request Guidelines

Recent history uses short imperative or conventional-style subjects, for
example `fix: stack`, `refactor: nice frame`, and `feat: doc`. Keep commits
focused on one behavior change. Pull requests should describe the compiler phase
changed, list grader commands run, and mention any new or updated test cases.
Include screenshots only for documentation or visual artifacts.

## Agent-Specific Instructions

Do not overwrite generated build output in `build/` manually. Preserve course
scripts and reference files unless the task explicitly changes expected
behavior. Prefer small, phase-local edits and verify with the nearest grader.
