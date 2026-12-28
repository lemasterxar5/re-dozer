#!/bin/bash
# bench.sh: the PC test bench, build/bench/bench.exe. Needs clang with a MinGW target (llvm-mingw).
set -e
cd "$(dirname "$0")/.."; . tools/env.sh
(cd rs && CARGO_TARGET_DIR="$ROOT/build/rs-tool" cargo build --profile tool -p dozer-core)
"$CMAKE_W" -G Ninja -DCMAKE_MAKE_PROGRAM="$NINJA_W" -DCMAKE_BUILD_TYPE=None -DCMAKE_C_COMPILER="${CC:-clang}" -DCMAKE_CXX_COMPILER="${CXX:-clang++}" \
    -S bench -B build/bench -DDOZER_CORE="$ROOT/build/rs-tool/tool/libdozer_core.a"
"$NINJA_W" -C build/bench
