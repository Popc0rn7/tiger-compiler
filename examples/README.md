# Examples

This directory collects implementation notes and Tiger source snippets used
while developing the compiler pipeline.

## Directory Layout

- `docs/`: design notes and implementation explanations for semantic
  translation, frame layout, `Level`/`Access`, and function translation.
- `programs/`: larger Tiger examples that demonstrate language or compiler
  concepts and are suitable for manual experiments.
- `scratch/`: small ad hoc Tiger programs used during debugging. These are kept
  for reference, but they are not part of the official grader suite.

## Running a Tiger Example

Use the normal Lab 5 pipeline after building the project:

```sh
make build
cd build
./test_translate ../examples/programs/type_examples.tig
```

For executable output, follow the full pipeline documented in the repository
`README.md`: emit LLVM IR with `test_translate`, lower it with
`TigerInstSelectPass`, assemble with `llc`, and link with
`src/tiger/runtime/runtime_llvm.c`.

## Notes

Prefer adding durable examples to `programs/`. Put temporary reproduction cases
in `scratch/`, and move them into `testdata/` only when they become stable
regression tests with expected outputs.
