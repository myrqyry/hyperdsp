#!/usr/bin/env bash
set -euo pipefail
repo="$(cd "$(dirname "$0")/.." && pwd)"
shader="$(realpath "$1")"
timeline="$(realpath "$2")"
timelineData="$(realpath "$3")"
shaderData="$(realpath "$4")"
root=$(mktemp -d /tmp/hdsp-audience.XXXXXX)
echo "Evidence: $root"
cfg="$root/home/.config/obs-studio"
mkdir -p "$cfg/plugins/"{timeline,hyperdsp,audience-probe}"/bin/64bit" "$cfg/plugins/"{timeline,hyperdsp}"/data"
cp "$shader" "$cfg/plugins/hyperdsp/bin/64bit/hyperdsp.so"
cp "$timeline" "$cfg/plugins/timeline/bin/64bit/timeline.so"
cp -a "$shaderData/." "$cfg/plugins/hyperdsp/data/"
cp -a "$timelineData/." "$cfg/plugins/timeline/data/"
g++ -std=c++20 -fPIC -shared -I"$repo/src" -I/usr/include/obs "$repo/tests/verify-audience-obs.cpp" -o "$cfg/plugins/audience-probe/bin/64bit/audience-probe.so" $(pkg-config --cflags --libs Qt6Widgets Qt6Test) -lobs -lobs-frontend-api
mkdir -p "$cfg/plugin_config/timeline"
python3 - "$cfg/plugin_config/timeline/macro_buttons.json" <<'PYJSON'
import json,sys
a="aaaaaaaa-aaaa-aaaa-aaaa-aaaaaaaaaaaa"
b="bbbbbbbb-bbbb-bbbb-bbbb-bbbbbbbbbbbb"
def binding(uuid,key):return dict(sourceUuid=uuid,key=key,type="int")
record=dict(id="instrument",label="Instrument",type=-1,control="linked-knob",binding=binding(a,"width"),links=[dict(binding=binding(b,"width"),**{"from":0,"to":100,"curve":"linear"})])
with open(sys.argv[1],"w") as f:json.dump(dict(version=1,buttons=[record]),f)
PYJSON
printf '[General]\nFirstRun=true\nConfirmOnExit=false\n' >"$cfg/user.ini"
set +e
timeout 45s nice -n 10 xvfb-run -a -s '-screen 0 1600x1000x24' env HOME="$root/home" XDG_CONFIG_HOME="$root/home/.config" XDG_CACHE_HOME="$root/home/.cache" XDG_DATA_HOME="$root/home/.local/share" LIBGL_ALWAYS_SOFTWARE=1 LP_NUM_THREADS=2 obs --multi --disable-shutdown-check --no-updater >"$root/obs.log" 2>&1
rc=$?
set -e
echo "OBS_EXIT=$rc"
grep -E 'DSPCROWD' "$root/obs.log" || true
[[ "$rc" == 0 ]]
[[ $(grep -c 'DSPCROWD .*=1$' "$root/obs.log") == 9 ]]
grep -q 'DSPCROWD failures=0$' "$root/obs.log"
! grep 'DSPCROWD .*=0$' "$root/obs.log" | grep -v 'DSPCROWD failures=0$'
