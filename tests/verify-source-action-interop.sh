#!/usr/bin/env bash
set -euo pipefail
repo="$(cd "$(dirname "$0")/.." && pwd)"
module="$(realpath "$1")"
data="$(realpath "$2")"
timeline="$(realpath "${3:-$repo/../timeline}")"
aftermarket="$(realpath "${4:-$repo/../obs-ui-augment}")"
work="$(mktemp -d /tmp/hyperdsp-action-interop.XXXXXX)"
echo "Evidence: $work"
# Optional local test, not a new dependency for ordinary HyperDSP builds.
obs_include="${OBS_INCLUDE_DIR:-/usr/local/include/obs}"
[[ -f "$obs_include/obs.h" ]] || obs_include=/usr/include/obs
c++ -std=c++20 -O2 -fPIC "$repo/tests/verify-source-action-interop.cpp" "$aftermarket/src/source-actions.cpp" \
    -I"$timeline/src" -I"$aftermarket/src" -I"$obs_include" $(pkg-config --cflags --libs Qt6Widgets) -lobs -pthread -o "$work/verify"
mkdir -p "$work/home"
HOME="$work/home" XDG_CONFIG_HOME="$work/home/config" XDG_DATA_HOME="$work/home/data" QT_QPA_PLATFORM=offscreen \
    timeout 30 "$work/verify" "$module" "$data" >"$work/interop.log" 2>&1 || { tail -30 "$work/interop.log"; exit 1; }
grep GRAPH_ACTION_INTEROP "$work/interop.log"
