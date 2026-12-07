#!/usr/bin/env bash
set -euo pipefail
repo="$(cd "$(dirname "$0")/.." && pwd)"
shader="$(realpath "$1")"
timeline="$(realpath "$2")"
timelineData="$(realpath "$3")"
shaderData="$(realpath "$4")"
root=$(mktemp -d /tmp/hdsp-music-intent.XXXXXX)
echo "Evidence: $root"
cfg="$root/home/.config/obs-studio"
mkdir -p "$cfg/plugins/"{timeline,hyperdsp,music-intent-probe}"/bin/64bit" "$cfg/plugins/"{timeline,hyperdsp}"/data"
cp "$shader" "$cfg/plugins/hyperdsp/bin/64bit/hyperdsp.so"
cp "$timeline" "$cfg/plugins/timeline/bin/64bit/timeline.so"
cp -a "$shaderData/." "$cfg/plugins/hyperdsp/data/"
cp -a "$timelineData/." "$cfg/plugins/timeline/data/"
g++ -std=c++20 -fPIC -shared -I"$repo/src" -I/usr/include/obs "$repo/tests/verify-music-intent-obs.cpp" -o "$cfg/plugins/music-intent-probe/bin/64bit/music-intent-probe.so" $(pkg-config --cflags --libs Qt6Widgets Qt6Test) -lobs -lobs-frontend-api
printf '[General]\nFirstRun=true\nConfirmOnExit=false\n' >"$cfg/user.ini"
set +e
timeout 45s nice -n 10 xvfb-run -a -s '-screen 0 1600x1000x24' env HOME="$root/home" XDG_CONFIG_HOME="$root/home/.config" XDG_CACHE_HOME="$root/home/.cache" XDG_DATA_HOME="$root/home/.local/share" LIBGL_ALWAYS_SOFTWARE=1 LP_NUM_THREADS=2 obs --multi --disable-shutdown-check --no-updater >"$root/obs.log" 2>&1
rc=$?
set -e
echo "OBS_EXIT=$rc"
grep -E 'DSPMUSIC' "$root/obs.log" || true
[[ "$rc" == 0 ]]
[[ $(grep -c 'DSPMUSIC .*=1$' "$root/obs.log") == 11 ]]
grep -q 'DSPMUSIC failures=0$' "$root/obs.log"
! grep 'DSPMUSIC .*=0$' "$root/obs.log" | grep -v 'DSPMUSIC failures=0$'
