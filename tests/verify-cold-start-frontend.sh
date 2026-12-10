#!/usr/bin/env bash
# Linux optional qualification; no access to live OBS configuration or display.
set -euo pipefail
repo="$(cd "$(dirname "$0")/.." && pwd)"
module="$(realpath "${1:?Path to built hyperdsp.so}")"
host=/usr/bin/obs
bundled=/usr/lib/x86_64-linux-gnu/obs-plugins
legacy=/usr/local/lib/obs-plugins
work="$(mktemp -d /tmp/hyperdsp-cold-frontend.XXXXXX)"
echo "Evidence: $work"
mkdir -p "$work/modules" "$work/resources/hyperdsp/graphs" "$work/resources/cold-probe" "$work/bundled" "$work/empty" "$work/home/config/obs-studio" "$work/home/runtime"
chmod 700 "$work/home/runtime"
g++ -std=c++20 -fPIC -shared -I/usr/include/obs "$repo/tests/verify-cold-start-frontend.cpp" $(pkg-config --cflags --libs Qt6Widgets) -lobs -lobs-frontend-api -o "$work/modules/cold-probe.so"
cp "$module" "$work/modules/hyperdsp.so"
build="$(dirname "$module")"
mkdir -p "$work/clap-fixture"
cp "$build/hyperdsp-clap-fixture.clap" "$work/clap-fixture/"
cp "$build/hyperdsp-clap-probe" "$work/modules/"
cp "$repo/tools/scan-clap.py" "$work/modules/"
clap_mounts=()
for root in /usr/lib/clap /usr/local/lib/clap; do
    if [[ -d "$root" ]]; then clap_mounts+=(--ro-bind "$work/empty" "$root"); fi
done
cp "$repo"/examples/graphs/*.json "$work/resources/hyperdsp/graphs/"
for m in obs-ffmpeg obs-x264 obs-outputs rtmp-services obs-transitions image-source obs-filters text-freetype2; do cp "$bundled/$m.so" "$work/bundled/"; done
printf '[General]\nFirstRun=true\n' > "$work/home/config/obs-studio/user.ini"
env -i PATH=/usr/bin:/bin LANG=C.UTF-8 TMPDIR="$work" HOME="$work/home" \
    XDG_CONFIG_HOME="$work/home/config" XDG_DATA_HOME="$work/home/data" XDG_CACHE_HOME="$work/home/cache" XDG_RUNTIME_DIR="$work/home/runtime" \
    OBS_PLUGINS_PATH="$work/modules" OBS_PLUGINS_DATA_PATH="$work/resources" HYPERDSP_FRONTEND_EVIDENCE="$work" \
    CLAP_PATH="$work/clap-fixture" HYPERDSP_CLAP_CATALOG="$work/clap-catalog.json" \
    QT_QPA_PLATFORM=xcb LIBGL_ALWAYS_SOFTWARE=1 MESA_SHADER_CACHE_DISABLE=true LP_NUM_THREADS=4 \
    DBUS_SESSION_BUS_ADDRESS="unix:path=$work/home/runtime/nonexistent" DBUS_SYSTEM_BUS_ADDRESS="unix:path=$work/home/runtime/nonexistent" \
    PULSE_SERVER="unix:$work/home/runtime/nonexistent-pulse" CUDA_VISIBLE_DEVICES="" \
    xvfb-run -a -s '-screen 0 1280x900x24' timeout --kill-after=5 45 \
    bwrap --unshare-net --die-with-parent --ro-bind / / --bind "$work" "$work" --tmpfs /home --tmpfs /run/user --dev /dev --proc /proc \
    "${clap_mounts[@]}" --ro-bind "$work/bundled" "$bundled" --ro-bind "$work/empty" "$legacy" --chdir "$work" "$host" --multi --disable-missing-files-check >"$work/host.log" 2>&1 || { tail -60 "$work/host.log"; exit 1; }
grep 'COLD_FRONTEND' "$work/host.log"
grep -qx PASS "$work/receipt"
