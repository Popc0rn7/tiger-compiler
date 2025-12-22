#!/bin/bash

# 运行单个测试用例的脚本
# 用法: ./test_bsearch.sh <test_name>
# 例如: ./test_bsearch.sh bsearch

if [[ $# -lt 1 ]]; then
  echo "Usage: $0 <test_name>"
  echo "Example: $0 bsearch"
  exit 1
fi

TEST_NAME="$1"
WORKDIR=$(dirname "$(readlink -f "$0")")
cd "$WORKDIR" || exit 1

# 构建必要的目标
echo "Building test_translate and TigerInstSelectPass..."
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug >/dev/null && cd build && cmake --build . --target test_translate TigerInstSelectPass -j >/dev/null
if [[ $? != 0 ]]; then
  echo "Error: fail to build!"
  exit 1
fi
cd "$WORKDIR" || exit 1

# 进入 build 目录（因为 test_translate 和 libTigerInstSelectPass.so 在 build 目录）
cd build || exit 1

# 设置路径
export PATH="$WORKDIR/build:$PATH"
export LD_LIBRARY_PATH="$WORKDIR/build:$LD_LIBRARY_PATH"

# 测试用例路径
testcase="$WORKDIR/testdata/lab5or6/testcases/${TEST_NAME}.tig"
ref="$WORKDIR/testdata/lab5or6/refs/${TEST_NAME}.out"

if [[ ! -f "$testcase" ]]; then
  echo "Error: testcase not found: $testcase"
  exit 1
fi

echo "Testing ${TEST_NAME}..."
echo "=================="

# 创建输出目录
mkdir -p build_tig

# 1. 生成 LLVM IR
echo "Step 1: Generating LLVM IR..."
./test_translate "$testcase" > build_tig/output.1.ll
if [[ $? != 0 ]]; then
  echo "Error: Failed to generate LLVM IR"
  exit 1
fi

# 2. 运行 output pass
echo "Step 2: Running output pass..."
opt -load-pass-plugin=./libTigerInstSelectPass.so \
    -passes=tiger-pass build_tig/output.1.ll -S -o build_tig/output.2.ll
if [[ $? != 0 ]]; then
  echo "Error: Failed to run opt pass"
  echo "Check build_tig/output.1.ll for errors"
  exit 1
fi

# 3. 生成汇编
echo "Step 3: Generating assembly..."
llc --frame-pointer=all build_tig/output.2.ll -o build_tig/output.s
if [[ $? != 0 ]]; then
  echo "Error: Failed to generate assembly"
  exit 1
fi

# 4. 编译并链接
echo "Step 4: Compiling and linking..."
clang -g -O0 -fPIC -fno-PIE -no-pie build_tig/output.s "$WORKDIR/src/tiger/runtime/runtime_llvm.c" -o build_tig/output
if [[ $? != 0 ]]; then
  echo "Error: Failed to compile and link"
  exit 1
fi

# 5. 运行程序
echo "Step 5: Running program..."
./build_tig/output > /tmp/${TEST_NAME}_output.txt
run_result=$?

if [[ $run_result != 0 ]]; then
  echo "Error: Program crashed or exited with code $run_result"
  exit 1
fi

# 6. 比较输出
if [[ -f "$ref" ]]; then
  echo "Step 6: Comparing output with reference..."
  if diff -w /tmp/${TEST_NAME}_output.txt "$ref" > /dev/null; then
    echo "✓ PASS: Output matches reference"
    cat /tmp/${TEST_NAME}_output.txt
  else
    echo "✗ FAIL: Output mismatch"
    echo ""
    echo "Expected:"
    cat "$ref"
    echo ""
    echo "Got:"
    cat /tmp/${TEST_NAME}_output.txt
    exit 1
  fi
else
  echo "Warning: Reference file not found: $ref"
  echo "Output:"
  cat /tmp/${TEST_NAME}_output.txt
fi

echo ""
echo "Test completed successfully!"
