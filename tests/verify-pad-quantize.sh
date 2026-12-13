#!/usr/bin/env bash
# Exercise quantized Sound Pad PCM and native controls with a real Timeline module.
set -euo pipefail
repo="$(cd "$(dirname "$0")/.." && pwd)"
timeline="$(realpath "${1:?Timeline module}")"
dsp="$(realpath "${2:?Path to HyperDSP module}")"
evidence="$(realpath "${3:?Existing evidence directory}")"
data="$(realpath "${4:?Timeline data directory}")"
work="$(mktemp -d /tmp/hd-pad-grid.XXXXXX)"
trap 'cp -a "$work"/host.log "$work"/receipt "$work"/loop-preview.png "$work"/region-preview.png "$work"/beat-preview.png "$evidence/" 2>/dev/null || true; rm -rf -- "$work"' EXIT
mkdir -p "$work/modules" "$work/resources/timeline" "$work/resources/hyperdsp" "$work/resources/pad-grid-probe" "$work/bundled" "$work/empty" "$work/home/config/obs-studio" "$work/home/runtime"
chmod 700 "$work/home/runtime"
cp "$timeline" "$work/modules/timeline.so";cp -a "$data/." "$work/resources/timeline/";cp "$dsp" "$work/modules/hyperdsp.so"
g++ -std=c++20 -fPIC -shared -I/usr/include/obs "$repo/tests/verify-pad-quantize-obs.cpp" $(pkg-config --cflags --libs Qt6Widgets Qt6Test) -lobs -lobs-frontend-api -o "$work/modules/pad-grid-probe.so"
python3 - "$work/fixture.wav" "$work/seam.wav" <<'PY'
import sys,wave,struct,math
with wave.open(sys.argv[1],"wb") as f:
    f.setparams((1,2,48000,0,"NONE",""))
    f.writeframes(struct.pack("<h",8192)*4800)
with wave.open(sys.argv[2],"wb") as f:
    f.setparams((1,2,48000,0,"NONE",""))
    f.writeframes(b"".join(struct.pack("<h",int(10000*math.sin(2*math.pi*440*i/48000+.7))) for i in range(48144)))
PY
bundled=/usr/lib/x86_64-linux-gnu/obs-plugins
for m in obs-ffmpeg obs-x264 obs-outputs rtmp-services obs-transitions image-source obs-filters text-freetype2; do cp "$bundled/$m.so" "$work/bundled/"; done
printf '[General]\nFirstRun=true\nConfirmOnExit=false\n' > "$work/home/config/obs-studio/user.ini"
env -i PATH=/usr/bin:/bin LANG=C.UTF-8 TMPDIR="$work" HOME="$work/home" \
  XDG_CONFIG_HOME="$work/home/config" XDG_DATA_HOME="$work/home/data" XDG_CACHE_HOME="$work/home/cache" XDG_RUNTIME_DIR="$work/home/runtime" \
  OBS_PLUGINS_PATH="$work/modules" OBS_PLUGINS_DATA_PATH="$work/resources" SOURCE_PANEL_EVIDENCE="$work" \
  QT_QPA_PLATFORM=xcb LIBGL_ALWAYS_SOFTWARE=1 MESA_SHADER_CACHE_DISABLE=true LP_NUM_THREADS=2 \
  DBUS_SESSION_BUS_ADDRESS="unix:path=$work/home/runtime/nonexistent" DBUS_SYSTEM_BUS_ADDRESS="unix:path=$work/home/runtime/nonexistent" \
  PULSE_SERVER="unix:$work/home/runtime/nonexistent-pulse" CUDA_VISIBLE_DEVICES="" \
  xvfb-run -a -s '-screen 0 1280x900x24' timeout --kill-after=5 55 \
  bwrap --unshare-net --die-with-parent --ro-bind / / --bind "$work" "$work" --tmpfs /home --tmpfs /run/user --dev /dev --proc /proc \
  --ro-bind "$work/bundled" "$bundled" --ro-bind "$work/empty" /usr/local/lib/obs-plugins --chdir "$work" /usr/bin/obs --multi --disable-missing-files-check > "$work/host.log" 2>&1 || { tail -80 "$work/host.log"; exit 1; }
grep PAD_GRID "$work/host.log"
grep -qx PASS "$work/receipt"
