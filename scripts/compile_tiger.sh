#!/usr/bin/env bash

set -euo pipefail

usage() {
  cat >&2 <<'USAGE'
Usage: scripts/compile_tiger.sh <input.tig> [output]

Compile a Tiger source file into a native executable.

Arguments:
  input.tig  Tiger source file to compile.
  output     Optional executable path. Defaults to build_tig/<input-name>.
USAGE
}

if [[ $# -lt 1 || $# -gt 2 ]]; then
  usage
  exit 2
fi

WORKDIR=$(dirname "$(dirname "$(readlink -f "$0")")")
INPUT=$1

if [[ ! -f "$INPUT" ]]; then
  echo "error: input file not found: $INPUT" >&2
  exit 1
fi

if [[ $# -eq 2 ]]; then
  OUTPUT=$2
else
  BASENAME=$(basename "$INPUT" .tig)
  OUTPUT="${WORKDIR}/build_tig/${BASENAME}"
fi

OUTPUT_DIR=$(dirname "$OUTPUT")
BASE=$(basename "$OUTPUT")
BUILD_DIR="${WORKDIR}/build"
RUNTIME_SRC="${WORKDIR}/src/tiger/runtime/runtime_llvm.c"
IR1="${OUTPUT_DIR}/${BASE}.1.ll"
IR2="${OUTPUT_DIR}/${BASE}.2.ll"
ASM="${OUTPUT_DIR}/${BASE}.s"

mkdir -p "$OUTPUT_DIR"

cmake -S "$WORKDIR" -B "$BUILD_DIR" >/dev/null
cmake --build "$BUILD_DIR" --target test_translate TigerInstSelectPass -j >/dev/null

"${BUILD_DIR}/test_translate" "$INPUT" > "$IR1"
opt -load-pass-plugin="${BUILD_DIR}/libTigerInstSelectPass.so" \
  -passes=tiger-pass "$IR1" -S -o "$IR2"
llc --frame-pointer=all "$IR2" -o "$ASM"
clang -fPIC -fno-PIE -no-pie "$ASM" "$RUNTIME_SRC" -o "$OUTPUT"

echo "$OUTPUT"
