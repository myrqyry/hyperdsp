# HyperDSP Retro Space (SC-55)

Experimental native OBS filter, using the actual EmuSC v0.7.0 chorus
and reverb algorithms with their Settings dependency replaced by a
ROM-independent parameter provider. No copyrighted Roland ROM is
needed, downloaded or included. This is an effect implementation from
EmuSC, not complete hardware emulation or an independently verified
bit-exact recreation.

## Build

Prepare a local checkout of https://github.com/skjelten/emusc at v0.7.0.
The generator reads the exact Git objects at
f503c9be3368370920055472599af9f2df78f623, not mutable working-tree files.

    cmake -S . -B build -DHYPERDSP_EMUSC_SOURCE_DIR=/absolute/path/to/emusc
    cmake --build build -j
    xvfb-run -a ctest --test-dir build -R '^retro-space' --output-on-failure

Empty HYPERDSP_EMUSC_SOURCE_DIR disables the filter (default). No fetch
or network access occurs during configuration. Python and Git must be
available for the optional generator. Upstream LGPL-2.1-or-later notices
and generated effect sources are installed with opt-in builds under
data/licenses/emusc. The package remains experimental; distribution
and corresponding-source/license obligations need review before release.
The standard CI/package configuration does not include this optional
backend.

## Use

Add HyperDSP Retro Space (SC-55) as an audio filter. Eight reverb
characters: Room 1–3, Hall 1–2, Plate, Delay, Panning Delay. Independent
chorus/reverb input sends, reverb time/feedback/level/pre-LPF, chorus
rate/depth/delay/feedback/level/pre-LPF and chorus-to-reverb send. Native
effect parameter units 0–127 except pre-LPF (0–4). Wet return mix and
input/output trims are independent of the native levels. Defaults
use Hall 2 and 35% wet return; chorus input is initially off.

Mono/stereo only, 8–192 kHz. As in EmuSC, stereo input is folded to a
mono send and the effects generate stereo returns. For mono streams the
wet returns are averaged. Phase-opposed stereo input cancels the wet
send; the delayed dry path retains its stereo channels. Unsupported
channel layouts pass dry. The wet path runs at exactly 32 kHz, updating
native effect registers every 256 ticks (8 ms). No resampling at
32 kHz; otherwise two precomputed Hann-windowed sinc phase tables
(128 input taps, 64 output taps, 1025 phases) run with bounded histories
and integer sample clocks. Dry latency is 64 + ceil(rate/1000) samples
at other rates, aligning the dry return to the resampler center delay;
the reverb/chorus add their own intentional delay. Dry-only is delayed,
not a zero-latency bypass. Input samples are bounded at ±16 after input
trim; wet kernel outputs are finite-checked and bounded at ±128 before
resampling (not an audio limiter). Ordinary controls preserve the effect
state. Reverb character changes clear the reverb buffer on the next
control tick, without the hardware fade/silence sequence. Send/mix/trim
changes are not ramped yet. No graph/Builder/DPF registration yet.

## Evidence — 2026-12-05

Actual upstream kernel parity at 32 kHz for a panning-delay impulse,
sample-for-sample. 1 versus 317 sample host blocks exactly equal at
8, 32, 44.1, 48, 96 and 192 kHz. Mono fold, opposed stereo cancellation,
history preservation under unrelated control edits, and tested maximum
feedback/rate/depth combinations for all eight characters pass. ASan and
UBSan core run passes. This is not exhaustive stability proof.

| Host rate | Dry alignment (samples) | Measured wet peak after alignment (ms) |
|---:|---:|---:|
| 8000 | 72 | 112.500 |
| 32000 | 0 | 112.438 |
| 44100 | 109 | 112.426 |
| 48000 | 112 | 112.438 |
| 96000 | 160 | 112.438 |
| 192000 | 256 | 112.438 |

48 kHz chorus fixture: 21 kHz tone energy relative to 1 kHz tone
2.64601e-7, including transients (not a full frequency-response sweep).
Real libobs stereo capture: dry RMS .282843/.113137; reverb
.194603/.194603; disabled reverb send .00000452 left; chorus
.193271/.193087; muted chorus near zero; restored dry .282843 left.

Allocator-audited Release benchmark on Ryzen 7 7700, actual libobs,
both effects and chorus send active, 2000 callbacks per phase.
Concurrent changes to an unused OBS setting exercise the handoff
without intentionally changing sound.

| Rate / frames | Idle p99 us | Concurrent p99 us |
|---|---:|---:|
| 48000 / 120 | 22.54 | 22.97 |
| 48000 / 480 | 82.53 | 87.29 |
| 96000 / 120 | 17.59 | 18.52 |
| 96000 / 480 | 71.10 | 69.57 |

16000 measured callbacks; zero observed allocation/free calls,
waveform mismatches or CPU/wall deadline overruns. Highest observed
callback 102.47 us. Use the existing benchmark with --case retro_space
and allocator LD_PRELOAD as described in realtime-profiling.md.
No hard real-time guarantee, multi-source contention, 192 kHz timing,
live listening, physical hardware comparison, cross-platform or installed
OBS qualification.

See emusc-integration.md for the separate optional instrument-worker plan.
