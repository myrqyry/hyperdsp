#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../.."
# Only generated executables and a scoped glibc audit shim in disposable RAM.
scratch=$(mktemp -d /dev/shm/hyperdsp-confidence.XXXXXXXX)
trap 'rm -rf -- "$scratch"' EXIT
cxx=${CXX:-c++}
flags=(-std=c++20 -O2 -Isrc)
if [[ "${SANITIZE:-0}" == 1 ]]; then
    flags+=(-fsanitize=undefined -fno-sanitize-recover=all)
fi
"$cxx" "${flags[@]}" tests/verify-modulation-matrix.cpp -o "$scratch/legacy"
"$scratch/legacy"
"$cxx" -std=c++20 -O2 -fPIC -shared -ftls-model=initial-exec tests/benchmark-allocations.cpp -o "$scratch/alloc.so"
"$cxx" "${flags[@]}" experiments/confidence-authority/verify.cpp -ldl -o "$scratch/verify"
LD_PRELOAD="$scratch/alloc.so" "$scratch/verify"
