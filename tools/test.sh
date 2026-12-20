#!/bin/bash
# tools/test.sh : テストだけをビルドして実行する
# 使い方: tools/test.sh [Debug|Release] [-v]
# 実物のサンプル（.o、.ex）を使うテストは、環境変数 C62DEV_SAMPLES にフォルダーを入れると動く（なければ飛ばす）
set -e
cd "$(dirname "$0")/.."
TYPE=Debug
VERBOSE=
for arg in "$@"; do
	case "$arg" in
	-v)	VERBOSE=--verbose ;;
	*)	TYPE=$arg ;;
	esac
done
mkdir -p build/test
cd build/test
cmake -G Ninja -DCMAKE_BUILD_TYPE=$TYPE -DC62DEV_BUILD_TESTS=ON ../..
cmake --build . --target c62dev_tests $VERBOSE
ctest --output-on-failure
