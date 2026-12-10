#!/usr/bin/env bash
set -euo pipefail
root="$(cd "$(dirname "$0")/../.." && pwd)"
[[ "$MODULE" == hyperdsp && "$PUBLIC_NAME" == hyperdsp ]]
engine="${OBS_CI_ENGINE_ROOT:?Missing verified shared engine}"
[[ "$(git -C "$engine" rev-parse HEAD)" == "${ENGINE_REVISION:?Missing engine revision}" ]]
OBS_CI_SCRIPTS="$engine/scripts" python "$root/tests/test-release-source.py"
OBS_CI_SCRIPTS="$engine/scripts" python "$root/tests/test-ci-inventory.py"
if [[ "$TARGET" == linux-x86_64 ]]; then
    if [[ "${GITHUB_ACTIONS:-}" == true ]]; then
        sudo apt-get install -y --no-install-recommends ladspa-sdk libsamplerate0-dev liblilv-0-0
    fi
    exec python "$engine/scripts/standard_linux.py" "$root"
fi
exec python "$engine/scripts/native_caller.py" "$root"
