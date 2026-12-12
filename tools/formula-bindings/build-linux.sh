#!/usr/bin/env bash
# Standalone pilot; no OBS SDK, npm install, or system-wide package changes.
set -euo pipefail
if [ "$#" != 2 ];then echo "usage: $0 EXTRACTED_WASI_USR NEW_OUTPUT_DIR" >&2;exit 2;fi
sdk=$(realpath "$1")
mkdir "$2"
out=$(realpath "$2")
cd "$(dirname "$0")/../.."
node_include="${NODE_INCLUDE_DIR:-$(dirname "$(dirname "$(command -v node)")")/include/node}"
dir=tools/formula-bindings
cc -O2 -fPIC -fvisibility=hidden -Ithird_party/tinyexpr -c third_party/tinyexpr/tinyexpr.c -o "$out/tinyexpr-native.o"
c++ -std=c++20 -O2 -fPIC -fvisibility=hidden -shared -DNAPI_VERSION=8 -I"$node_include" -Isrc -Ithird_party/tinyexpr "$dir/native.cpp" src/formula-curve.cpp "$out/tinyexpr-native.o" -o "$out/formula.node"
clang-18 --target=wasm32-wasi --sysroot="$sdk" -O2 -Ithird_party/tinyexpr -c third_party/tinyexpr/tinyexpr.c -o "$out/tinyexpr-wasm.o"
clang++-18 --target=wasm32-wasi --sysroot="$sdk" -resource-dir "$sdk/lib/llvm-18/lib/clang/18" \
  -std=c++20 -O2 -fno-exceptions -nostdinc++ \
  -isystem "$sdk/lib/llvm-18/include/wasm32-wasi/c++/v1" -isystem "$(clang-18 -print-resource-dir)/include" \
  -I src -I third_party/tinyexpr -mexec-model=reactor -fuse-ld="$sdk/lib/llvm-18/bin/wasm-ld" \
  -L"$sdk/lib/llvm-18/lib/wasm32-wasi" -Wl,--export=formula_input,--export=formula_output,--export=formula_compile,--strip-all,--max-memory=8388608 \
  "$dir/wasm.cpp" src/formula-curve.cpp "$out/tinyexpr-wasm.o" -o "$out/formula.wasm"
node "$dir/verify.mjs" "$out/formula.node" "$out/formula.wasm"
