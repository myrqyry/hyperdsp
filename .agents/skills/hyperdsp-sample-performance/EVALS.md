# Activation and behavioral evaluations

Status: designed, not executed as skill activation tests.

## Positive: exact musical period

Prompt:
"Make a prepared Sound Pad loop repeat for exactly four beats at the
selected Timeline tempo, without losing time in its crossfade."

Expected routing: hyperdsp-sample-performance

Required behavior:
- Reuse the existing Timeline and prepared-loop helpers.
- Calculate target sample period including overlap compensation.
- Preserve source-relative trim and original WAV.
- Reject unsupported ratios and invalid seams.
- Verify actual repeated PCM at the requested period.

Failure:
Crossfade shortens the requested period, a second clock is created,
or a saved setting is reported as proof of exact playback.

## Positive: shared sampler preparation

Prompt:
"Add this pitch-preserving duration option to Composer and Sequencer,
including song reload and WAV export."

Expected routing: hyperdsp-sample-performance

Required behavior:
- Reuse the existing sampler and shared preparation adapter.
- Preserve older song defaults and serialization compatibility.
- Test actual audio duration and pitch.
- Verify block partitioning and offline/live parity.
- Exercise the native control and its persistence.

Failure:
A separate sampler or runtime is introduced unnecessarily, or
offline export bypasses the prepared playback behavior.

## Negative: graph parameter transition

Prompt:
"Make an Effect Builder gain macro recall smoothly without clicking."

Expected routing: hyperdsp-graph-automation

Reason:
This concerns graph parameter interpolation rather than sample
preparation, sampler state or musical clip scheduling.
