#!/usr/bin/env bash
# Build a pinned local helper (Linux/macOS); no OBS build dependency.
set -euo pipefail
revision=f8c8fe2646180d3565245fbf07ddc3932560b23e
if [[ $# != 1 || "$1" != /* ]]; then
    echo "Usage: $0 /absolute/path/to/obs-studio/plugin_config/hyperdsp" >&2
    exit 2
fi
config="$1"
scratch=$(mktemp -d "${TMPDIR:-/tmp}/hyperdsp-songsee.XXXXXX")
trap 'rm -rf -- "$scratch"' EXIT
git init -q "$scratch/src"
git -C "$scratch/src" fetch --depth 1 https://github.com/openclaw/songsee.git "$revision"
git -C "$scratch/src" checkout -q --detach FETCH_HEAD
test "$(git -C "$scratch/src" rev-parse HEAD)" = "$revision"
export GOTOOLCHAIN=local CGO_ENABLED=0 GOCACHE="$scratch/cache" GOMODCACHE="$scratch/modules"
(cd "$scratch/src"; go build -trimpath -o "$scratch/songsee" ./cmd/songsee)
"$scratch/songsee" --version
mkdir -p "$config/tools/licenses/songsee"
licenses="$config/tools/licenses/songsee"
install -m 644 "$scratch/src/LICENSE" "$licenses/songsee-MIT.txt"
install -m 644 "$scratch/modules/github.com/alecthomas/kong@v1.16.1/COPYING" "$licenses/kong-COPYING.txt"
install -m 644 "$scratch/modules/github.com/hajimehoshi/go-mp3@v0.3.4/LICENSE" "$licenses/go-mp3-LICENSE.txt"
install -m 644 "$(go env GOROOT)/LICENSE" "$licenses/go-LICENSE.txt"
printf 'https://github.com/openclaw/songsee\nrevision %s\n%s\n' "$revision" "$(go version)" > "$licenses/provenance.txt"
staged=$(mktemp "$config/tools/.songsee.XXXXXX")
install -m 755 "$scratch/songsee" "$staged"
mv -f "$staged" "$config/tools/songsee"
echo "Installed pinned Songsee: $config/tools/songsee"
