# Real-time profiling

This opt-in Linux benchmark wraps the exported production filter callbacks in registered libobs filter types, then drives a real synthetic stereo OBS source. It is not a mock DSP engine or a GUI/physical-device benchmark. Timing is scoped to the actual filter callback, excluding host routing, fixture input generation and output checking. Nothing is added to the production module.

## Run

Use the same OBS SDK as the target module. Build a Release configuration; if the local headless OBS setup requires a display, use Xvfb as for the regular tests.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DHYPERDSP_BUILD_BENCHMARKS=ON
cmake --build build --target hyperdsp hyperdsp-benchmark-audio -j4
build/hyperdsp-benchmark-audio "$PWD/build/hyperdsp.so" "$PWD"
```

For glibc only, the optional test-only allocator preload uses initial-exec TLS (required to avoid allocator recursion during loader/thread startup). It counts calls to interposed malloc/calloc/realloc/reallocarray/aligned_alloc/memalign/posix_memalign/free on the audio-calling thread while the filter runs. A self-check must detect an explicit allocation and release. It does not intercept custom allocators, direct mmap, hidden libc calls or other threads, and is not an allocator replacement for normal OBS sessions. Do not preload it into normal OBS.

```sh
cmake --build build --target hyperdsp-benchmark-allocations
LD_PRELOAD="$PWD/build/hyperdsp-benchmark-allocations.so" \
  build/hyperdsp-benchmark-audio "$PWD/build/hyperdsp.so" "$PWD"
```

Each case creates a fresh filter per phase, warms 100 packets, then measures 2,000 packets at 48 kHz. The default is 480 stereo frames (10 ms); select `--frames 120` for a 2.5 ms budget. The second phase runs an unpaced writer repeatedly changing an irrelevant settings key. The output must match the uninterrupted reference within 1e-6 on both channels, have nonzero energy and differ from the input; an inactive or bypassed workload is not valid. Clock Sync instead requires variable packet sizes, contiguous output timestamps (within integer rounding), channel relation, and matching packet lengths, timestamp offsets and samples across phases, with a simulated 400 ppm source-clock drift. Strict mode fails on mismatches, missing samples or observed allocator calls. Wall-time mean, p50/p95/p99/max, count exceeding the selected block budget in wall time and thread CPU time, maximum thread CPU time among wall-time overruns, and measured thread CPU time as a percentage of audio duration are printed. Timings are not hard CI thresholds; CPU-time sampling and instrumentation add overhead.

For comparison with an intentionally known-broken module, use the module and matching data directory as arguments plus `--allow-mismatch`. This permits reporting concurrent-phase errors and observed allocator calls rather than treating them as a benchmark execution failure. It does not certify that build.

## Initial measurements, 2026-11-27

Ryzen 7 7700, Linux Mint, Release, current branch at 0c7d0ea. One unpaced run with the allocator audit enabled; previous installed binary separately measured without the allocator audit (exact source revision unknown). Each workload compared 960,000 stereo sample positions under edits to its own idle reference.

| Active effect | Old installed mismatches | Current mismatches | Current p99 under edits (us) | Current thread CPU budget under edits |
|---|---:|---:|---:|---:|
| Limiter | 301,977 | 0 | 24.25 | 0.163% |
| Color 4x | 314,384 | 0 | 187.13 | 1.393% |
| Spectral gate | 959,520 | 0 | 567.33 | 4.362% |
| Echo | 926,841 | 0 | 21.34 | 0.128% |
| Reverb | 958,552 | 0 | 42.07 | 0.294% |
| Graph: compressor, spectral gate, reverb | 958,078 | 0 | 605.25 | 4.903% |

All 24,000 current measured callbacks had zero observed allocation/free calls, zero output mismatches and zero callbacks exceeding 10 ms. The longest observed wall time was 5.536 ms (idle spectral gate); the longest during concurrent edits was 3.079 ms (spectral gate). An earlier uninstrumented run also passed. A subsequent CMake-built audit run again measured zero allocations and waveform errors, but recorded one spectral-gate callback at 11.955 ms under edits (one 10 ms budget exceedance out of 24,000 callbacks). Thread CPU budget for that phase was 4.55%; scheduler delay is plausible but the specific cause is not established. Do not infer zero deadline overruns from the first run. The old module's deceptively low median under concurrent spectral/graph edits (0.18/0.05 us) reflects contention-induced bypass, not more efficient DSP. These are observations, not proof of universal deadline compliance or precise speedup; old binary provenance and differing concurrent update counts limit comparisons.

The initial coverage above was six selected workloads, warm steady-state, 48 kHz stereo, with telemetry leases inactive.


## Expanded coverage, 2026-11-27

All 15 filter adapters, 16 workloads (both transient modes), including the SDK LADSPA stereo amplifier and medium-quality Clock Sync. The LADSPA case is explicitly skipped unless a fixture is provided; selecting it alone requires the fixture. Select a single workload with `--case name` (see effect names below). Clock Sync must be compiled into the tested module for the full matrix.

```sh
for n in 120 480; do
  LD_PRELOAD="$PWD/build/hyperdsp-benchmark-allocations.so" \
    build/hyperdsp-benchmark-audio "$PWD/build/hyperdsp.so" "$PWD" \
    --frames "$n" --telemetry --ladspa /usr/lib/ladspa/amp.so
done
```

The telemetry option renews the production capture lease before warmup and polls the actual graph V3 and standalone telemetry/status procedures on the calling thread outside the timed region and on a concurrent reader thread. Available reads are counted (not necessarily unique frames). Standalone telemetry may be unavailable while the settings writer continuously invalidates its epoch. This is intentionally an unpaced stress workload, not a model of the normal 20 Hz UI poll. Only the production callback is timed/audited, not the OBS host, producer or control thread. The synthetic inputs, block lengths and active settings are fixed across phases.

Final two strict glibc-audited runs: 64,000 measured callbacks each, **128,000 combined**, zero mismatches, zero observed allocation/free calls, zero wall or thread-CPU budget exceedances in those two runs. Clock Sync produced 240,012 and 960,247 measured samples per phase, respectively, with matching variable packets and timestamp continuity.

| Effect | p99 under edits, 120 frames (us) | p99 under edits, 480 frames (us) | Thread CPU budget, 120 / 480 frames |
|---|---:|---:|---:|
| limiter | 6.44 | 25.65 | 0.163% / 0.160% |
| color_4x | 47.46 | 192.69 | 1.410% / 1.372% |
| spectral_gate | 277.63 | 526.23 | 4.319% / 4.251% |
| echo | 2.90 | 16.89 | 0.108% / 0.106% |
| reverb | 8.81 | 40.66 | 0.242% / 0.274% |
| dynamic_eq | 6.89 | 33.38 | 0.216% / 0.236% |
| multiband | 33.15 | 116.45 | 0.810% / 0.805% |
| transient | 4.11 | 13.34 | 0.160% / 0.088% |
| band_transient | 23.47 | 90.24 | 0.590% / 0.572% |
| native_lowpass | 4.55 | 19.24 | 0.160% / 0.105% |
| formant | 11.12 | 45.56 | 0.281% / 0.278% |
| stereo | 1.83 | 3.61 | 0.069% / 0.034% |
| microphone | 8.01 | 33.04 | 0.235% / 0.221% |
| ladspa_amp | 1.26 | 5.21 | 0.052% / 0.039% |
| clock_sync | 34.89 | 164.33 | 0.835% / 0.911% |
| graph_chain | 298.69 | 644.80 | 4.859% / 4.908% |

An earlier expanded 120-frame run had one graph callback of 2.810 ms wall time with 0.268 ms of thread CPU time (below its 2.5 ms budget). The graph workload also failed the fixture's original arbitrary total-energy threshold (>1); its measured nonzero energy was 0.646, so the threshold was corrected to >1e-6, while retaining the sample equality and changed-output checks. The prior wall-time overrun is still relevant; elapsed minus thread CPU is consistent with scheduling interruption but does not establish its exact cause. Spectral processing is hop-based: 120-frame median was much lower than p99 because only some packets execute the FFT. Do not mistake the median for peak computation cost.

These results are warm steady-state, selected modes, stereo only, no effect topology changes, no physical audio devices and no end-to-end OBS deadline guarantee. Next cover first packets, topology changes, simultaneous sources, layouts/rates, paced playback with realistic UI edits, more representative LADSPA plugins and cross-platform qualification.

## Cold, structural and multichannel coverage, 2026-11-27

Additional options:

- `--cold`: measure from the very first audio callback (no warmup), including initial prepared-engine adoption; retain the no-op concurrent writer.
- `--transitions`: implies cold; alternate two configurations every 250 packets, seven changes per phase. The reference phase applies updates inline between audio submissions; the handoff phase applies the identical schedule from a separate control thread, acknowledged before the next submission. This isolates callback adoption from control preparation time and avoids comparing different coalesced update schedules. It is not a claim that engine replacements are gapless.
- `--rate 48000|96000`, `--channels 1|2|6|8`: choose the OBS mono, stereo, 5.1 or 7.1 layout. Compare every channel against its reference and use distinct signed channel scales. Stereo's documented non-stereo bypass is explicitly required to be dry. For non-stereo layouts the SDK mono LADSPA amplifier is instantiated per channel, rather than treating unsupported stereo LADSPA as an active effect.

Structural changes include mode/bypass transitions, Color 4x/1x oversampling, echo/ping-pong, reverb/allpass, native stages/mode, transient mode, graph replacement, Clock Sync medium/best quality, and stereo-to-mono LADSPA replacement (stereo layout) or per-channel mono gain change. The two phase outputs must agree; the dry segments of applicable effects must also equal the original input. SDK amplifier output is checked independently against the exact expected gain (.25/.5), and every cold or structural Clock Sync start must re-prime, with its first output timestamp anchored to the first input timestamp of that segment. Clock Sync timestamps are continuous **within** each engine epoch, not necessarily across a reset. Other active-to-active changes use deterministic waveform comparison rather than independent mathematical verification of all modes.

```sh
audit="$PWD/build/hyperdsp-benchmark-allocations.so"
# Invoke only the benchmark with the preload, not the normal OBS application.
LD_PRELOAD="$audit" build/hyperdsp-benchmark-audio "$PWD/build/hyperdsp.so" "$PWD" --frames 120 --cold --telemetry --ladspa /usr/lib/ladspa/amp.so
for ch in 1 2 6 8; do
  rate=48000; if [ "$ch" -ge 6 ]; then rate=96000; fi
  LD_PRELOAD="$audit" build/hyperdsp-benchmark-audio "$PWD/build/hyperdsp.so" "$PWD" --frames 120 --rate "$rate" --channels "$ch" --transitions --telemetry --ladspa /usr/lib/ladspa/amp.so
done
```

The final six strict runs used the same Linux Release module (0c7d0ea); each measured 64,000 callbacks. The last run repeated the warm steady-state matrix to preserve compatibility with the previous benchmark. All six passed waveform/timestamp checks and observed zero allocator/free calls, including the first callback and structural adoption boundaries. Four structural runs covered 896 scheduled configuration changes (16 workloads x 2 phases x 7 changes x 4 layouts).

| Workload | Budget (us) | Largest p99 across phases (us) | Largest wall time (us) | Wall overruns | Thread CPU overruns |
|---|---:|---:|---:|---:|---:|
| 48 kHz stereo warm | 2,500 | 273.86 | 2,576.09 | 1 | 0 |
| 48 kHz stereo cold | 2,500 | 269.56 | 842.06 | 0 | 0 |
| 48 kHz mono structural | 2,500 | 137.25 | 3,697.97 | 1 | 0 |
| 48 kHz stereo structural | 2,500 | 269.58 | 1,459.83 | 0 | 0 |
| 96 kHz 5.1 structural | 1,250 | 799.94 | 5,968.34 | 12 | 0 |
| 96 kHz 7.1 structural | 1,250 | 1,077.00 | 2,642.08 | 17 | 0 |

Total: 384,000 callbacks, 31 wall-time budget overruns, zero measured thread-CPU budget overruns. Prior exploratory runs also showed occasional wall overruns. The elapsed/CPU distinction is consistent with scheduling interruptions, but not a trace of their exact cause. Largest initial cold callback in the final stereo cold run: 42.94 us (Color). Largest structural-boundary callback, including initial adoption: 170.23 us (Color, 7.1); zero allocation/free calls across all measured boundaries. On the 7.1 workload, the three-effect graph's p99 reached 86% of its 1.25 ms budget and averaged about 19% of the audio-thread CPU budget while alternating active and dry graph topologies. The spectral FFT hop is the principal measured workload to profile next; the average does not describe peak cost.

Still unqualified: multiple simultaneous audio sources, sustained paced workload, real-time scheduler traces, live rate/layout changes inside one instance (these layouts were separate processes), other LADSPA plugins, and cross-platform/desktop device behavior. This is a test-only change, not an optimization or a claim of end-to-end hard real-time safety.

## FFT optimization, 2026-11-27

The radix-2 FFT now uses stage-contiguous precomputed twiddles and explicit finite-input real/imaginary butterflies, with forward and inverse kernels specialized at compile time. GCC 13 Release optimization reports 16-byte vectorization of the butterfly loop without extra ISA flags or fast-math. The 1024-point FFT table grows by approximately 4 KiB per instance; construction remains on the preparation path, and no allocation occurs during transforms. The 32768-point graph preview's FFT and impulse workspace are heap-owned on the isolated preview worker, not the audio thread. The existing noinline spectral hop boundary from main (bcbb632) is carried forward to preserve packet partition behavior under FMA. No dependency or platform-specific intrinsic was introduced.

Three alternating runs per build/effect, Linux Mint, Ryzen 7 7700, GCC 13.3 Release, 120 frames, 96 kHz, 7.1, warm always-active effect, concurrent no-op settings updates and telemetry where supported. Baseline is the saved production module before this FFT change, at 79bacd3 (runtime source identical to 0c7d0ea), SHA256 e9ce09fa646e19cd1ff81138146cf91e8a5dea02902e4c7c63293bc7d1288c9a. Median of the three concurrent-phase results:

| Workload | Old p99 (us) | New p99 (us) | Old CPU budget | New CPU budget |
|---|---:|---:|---:|---:|
| spectral_gate | 1046.88 | 275.66 | 34.463% | 8.217% |
| graph_chain | 1205.47 | 357.45 | 39.046% | 12.507% |

Both builds measured 24,000 callbacks total (all phases); observed zero allocation/free calls and zero mismatches against each build's own reference, not a bitwise cross-build waveform comparison. Wall-time overruns fell from 156 to 8 across the combined cases and phases (not a guaranteed scheduling improvement). No measured thread-CPU budget overruns in either build. The optimized spectral gate had zero wall overruns under edits; graph had four. CPU and wall timing remain machine/load dependent, and update counts vary because the writer is unpaced.

A separate finite-input microbenchmark pinned to CPU 6 used 30,000 successive 1024-point forward/inverse pairs with initial real=sin(i*.1f), imag=cos(i*.07f), GCC -O3. Baseline median 132.178 us/pair; optimized median 9.783 us/pair (13.5x). To reproduce, compile the following against each revision's src directory with `g++ -std=c++20 -O3 -Isrc bench.cpp -o bench`, then run `taskset -c 6 ./bench` three times:

```cpp
#include "framework/dsp/fft.hpp"
#include <chrono>
#include <cstdio>
int main(){
    hyperdsp::FFT<1024> fft;
    std::array<std::complex<float>,1024> x{};
    for(unsigned i=0;i<x.size();++i)x[i]={std::sin(i*.1f),std::cos(i*.07f)};
    auto start=std::chrono::steady_clock::now();
    for(unsigned i=0;i<30000;++i){fft.transform(x);fft.transform(x,true);}
    auto elapsed=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-start).count();
    std::printf("FFT_PAIR_US=%.3f CHECKSUM=%g\n",elapsed/30000,x[12].real());
}
```

For production-path A/B, save the previous module before rebuilding and alternate invocations for the two modules, using `--frames 120 --rate 96000 --channels 8 --telemetry --case spectral_gate` and `--case graph_chain` with the allocator audit described above.

New independent double-precision direct-DFT test covers forward/inverse/round-trip at 2, 4, 8, 32 and 1024 points, impulse/DC/tone/random/low-level inputs. For the 1024-point case the maximum forward absolute error was 2.13073e-5 and inverse 2.08079e-8 on both implementations with the baseline compiler flags. GCC 13 and GCC 15 x86-64-v3 builds of FFT and spectral core tests pass, including zero observed partition error. Subsequent [native CI qualification](ci.md) passes the numerical suite on all eight targets; these Linux timing measurements do not establish native-platform performance. The isolated preview also passed on a 512 KiB Linux process stack after moving its large workspace off-stack (the pre-change candidate crashed under that limit).

## Paced simultaneous-source qualification, 2026-11-27

The opt-in benchmark now accepts `--sources 2|4|8` with `--case graph_chain` or `--case spectral_gate`. Each source has a separate real OBS source/filter instance, a distinct deterministic input, an independently rendered unpaced reference, and a dedicated producer thread. The paced phase uses fresh OBS sources and filters, aligned absolute release times, 100 warmup packets and 2,000 measured packets per source. One control thread polls available telemetry at 20 Hz and applies a no-op settings update at 10 Hz. All producer-owned buffers and counters are separate; the callback instrumentation uses a thread-local probe. No change to production DSP.

```sh
LD_PRELOAD="$PWD/build/hyperdsp-benchmark-allocations.so" \
  build/hyperdsp-benchmark-audio "$PWD/build/hyperdsp.so" "$PWD" \
  --case graph_chain --sources 8 --channels 8 --rate 96000 --frames 120 --telemetry
```

The callback timing excludes host routing and fixture comparison. Host submission timing includes the full synchronous obs_source_output_audio call and callback instrumentation/comparison. Wake lateness measures actual submission start relative to the absolute packet release; completion lateness measures submission return relative to that release. Deadline misses count completions after the next scheduled release, not observed device underruns. Combined CPU budget is summed measured callback thread CPU divided by nominal audio duration, in percent of one core (can exceed 100%). Producers use ordinary OS scheduling; no realtime priority or affinity changes. This is not a mixer/output-device test: the independent synthetic sources are not routed to a live scene or captured output.

Final runs on Ryzen 7 7700/Linux Mint, Release, glibc allocation audit:

| Build / workload | Sources | Block budget (us) | Combined CPU (%) | Worst source callback p99 (us) | Callback overruns | Host overruns | Submission deadline misses |
|---|---:|---:|---:|---:|---:|---:|---:|
| optimized graph, 48 kHz stereo, 120 | 4 | 2500 | 8.490 | 223.62 | 0 | 0 | 80 |
| optimized graph, 48 kHz stereo, 480 | 8 | 10000 | 15.285 | 1223.00 | 1 | 1 | 18 |
| pre-FFT graph, 96 kHz 7.1, 120 | 8 | 1250 | 325.636 | 4956.08 | 1795 | 2096 | 8671 |
| optimized graph, 96 kHz 7.1, 120 | 8 | 1250 | 115.041 | 969.27 | 78 | 152 | 1860 |
| optimized spectral gate, 96 kHz 7.1, 120 | 8 | 1250 | 74.121 | 1005.92 | 65 | 128 | 2357 |

All five runs passed the strict output and allocation checks; 56,000 paced measured callbacks on the optimized module and 16,000 on the pre-FFT module. The eight-source stereo run covered 20 seconds of measured audio per source, 160 source-seconds. The surround A/B reduced combined callback CPU by approximately 64.7%; scheduling misses remain significant in the deliberately synchronized 1.25 ms case. These are single-run observations, not statistical estimates of underrun probability. The initial exploratory runs reused OBS source timestamp state; the final measurements recreate sources for each phase to avoid host timestamp discontinuities. Actual mixed output capture is verified in the next section. Future work: realistic staggered sources, scheduler tracing where permitted, and native-platform performance measurement. Do not interpret BENCH_PASS as a deadline guarantee.

## Actual mixed-output capture, 2026-11-27

The opt-in Linux `hyperdsp-benchmark-mix` target creates an isolated libobs video canvas (a matching OpenGL module is required) and routes four real stereo sources through spectral unity-reconstruction plus -6 dB gain graphs. The sources carry distinct integer-bin tones at 375, 750, 1125 and 1500 Hz. Track 1 receives all four; tracks 2 and 3 receive alternating pairs. Producers submit 480-frame packets at 48 kHz with 60 ms capture lead, for five seconds. The control thread alternates a graph threshold macro at 10 Hz (range zero means the output should remain unchanged), verifying both actual applied values using the graph V3 monitor on every source. No physical devices, encoder, running OBS scene collection, or live configuration are accessed.

```sh
cmake -S . -B build -DHYPERDSP_BUILD_BENCHMARKS=ON
cmake --build build --target hyperdsp-benchmark-mix
# Use the graphics module from the SAME OBS build as the linked libobs.
xvfb-run -a build/hyperdsp-benchmark-mix "$PWD/build/hyperdsp.so" "$PWD" /path/to/libobs-opengl.so
```

The test captures actual `audio_output_connect` callbacks from OBS's mixer on three tracks, not source-level callbacks. Buffers are reserved before connecting; analysis is performed after disconnecting. It checks timestamps of the 1024-frame mix blocks, presence of all three tracks at each timestamp, expected per-track tone amplitudes, block-to-block phase consistency, residual beyond the expected tones, stereo ratio, and track 1 = track 2 + track 3. The 500 ms start/end regions are excluded for priming and draining. No allocator instrumentation or hard deadline assertion is made in this fixture.

Two strengthened runs passed with 187 contiguous blocks / 191,488 stereo sample frames per track, zero errors, missing or invalid packets, all four controls observed in both states, 51 updates per source, maximum tone amplitude error approximately 4e-9 and residual approximately 3.14e-8. A deliberate wrong-route run (append `--negative-routing`) returns nonzero and reported 374 amplitude violations while the all-track sum still matched. This proves the track-specific assertions catch a misroute even when the combined signal remains correct. Reproducible Linux evidence with an isolated Xvfb display; physical audio-device output, encoded output, actual desktop scene/monitoring behavior, cross-platform graphics support and scheduling at lower capture buffering remain separate qualification tasks. This target is opt-in rather than required CTest because it needs a matching graphics module and display.


## Graph mixing and exact derived-scalar caching, 2026-12-01

Compared with local baseline `f31583d` using the same Release build and actual
libobs callback harness on the Ryzen 7 7700. The graph core now mixes contiguous
channel spans, clears only active samples, and directly copies a single unity
input (sanitizing external nonfinite samples). Fixed branch alignment uses a
preallocated exact integer ring, with 24-sample and existing 1024/1048-sample
latency regression coverage. A new test fails on the old interpolating path
for adjacent opposite-sign finite full-range floats, then passes on the exact
integer path across mono, stereo and 7.1 and varying partitions. Fixed output
padding is unchanged and remains a separate follow-up.

Native Filter and Dynamic EQ cache the exact effective cutoff/Q conversion,
Dynamics caches the effective gain and limiter-ceiling conversion, and Dynamic
EQ also caches its gain scale. A cache miss uses the same floating-point
operation as before, including during ramps, modulation and retargeting; rate-
dependent caches invalidate on reset. No approximate transcendental math, new
allocation or reduced modulation precision.

The optional `--case graph_mixing` benchmark creates a 16-node, 29-edge weighted
gain DAG with a known output of 0.4375 times input on every active channel. It
checks the analytical output as well as the reference under concurrent no-op
edits and is excluded from the original default benchmark matrix.

```sh
# Preserve the baseline module built at f31583d before rebuilding this change.
# Use the same benchmark executable, SDK and data directory for both modules.
for effect in graph_mixing native_lowpass dynamic_eq limiter color_4x graph_chain; do
  LD_PRELOAD="$PWD/build/hyperdsp-benchmark-allocations.so"     build/hyperdsp-benchmark-audio "$PWD/build/hyperdsp.so" "$PWD"     --case "$effect" --frames 120 --rate 96000 --channels 8
done
```

Three alternating before/after repetitions per workload (both idle and edits),
96 kHz/7.1, 120-frame packets, 100 warmup and 2,000 measured packets per phase.
The exploratory candidate including Color caching showed graph routing idle
CPU 3.609% -> 1.860%, p99 76.39 -> 30.40 us; 144,000 callbacks in all, zero
observed allocation/free calls and zero within-build waveform mismatches.
Color 4x did not benefit: six repetitions per version including the additional
confirmation runs gave median idle CPU 8.5175% -> 8.604%, concurrent edits
8.578% -> 8.9355%, so the Color cache was removed. Do not present these
exploratory numbers as the final build's performance.

Final candidate **without Color caching**, same three alternating repetitions:

| Workload | Idle CPU before → after | Edits CPU before → after | Edits p99 before → after (µs) |
|---|---:|---:|---:|
| graph_mixing | 3.397% → 1.981% | 3.396% → 1.927% | 56.23 → 31.44 |
| native_lowpass | 0.419% → 0.377% | 0.443% → 0.398% | 7.64 → 7.06 |
| dynamic_eq | 0.712% → 0.632% | 0.779% → 0.651% | 14.19 → 10.82 |
| limiter | 0.435% → 0.422% | 0.449% → 0.435% | 5.87 → 5.76 |
| color_4x | 8.375% → 8.364% | 8.542% → 8.488% | 132.09 → 117.23 |
| graph_chain | 8.585% → 8.246% | 8.782% → 8.309% | 260.68 → 212.82 |

Final matrix: 144,000 callbacks, zero within-build waveform mismatches, zero observed allocation/free calls, one wall-clock overrun and zero thread-CPU overruns across both builds. The routing workload checks its analytical gain independently; other workloads compare their own idle/edit output, not bitwise cross-build parity. CPU percentages are thread time divided by audio duration, not whole-PC CPU usage. No deadline or platform-wide guarantee. Final Linux Release suite: 63/63, exact CI inventory matched. Native platform and physical audio qualification remain outstanding.

## State-preserving parameter patches, 2026-12-01

Opt-in `--case graph_patch` uses an active spectral node with zero wet mix
and a 1024-sample aligned dry path. The control thread alternates the bin
threshold between -35 and -55 dB via ordinary OBS graph JSON updates. The
harness checks every channel against the analytical delayed input as well
as its uninterrupted reference. This deliberately isolates history reset
from a changed audible processing target. Not included in the original
default matrix; requires warmup and a single source.

```sh
LD_PRELOAD="$PWD/build/hyperdsp-benchmark-allocations.so" \
  build/hyperdsp-benchmark-audio "$PWD/build/hyperdsp.so" "$PWD" \
  --case graph_patch --frames 120 --rate 96000 --channels 8
```

Baseline installed module at `882ff8d` (reported with --allow-mismatch):
2,807 graph updates at 96 kHz/7.1, 120 frames, 239,997 wrong positions out
of 240,000 concurrent-phase sample positions. The low apparent CPU cost
was not a successful processing result. Final candidate:

| Rate / layout / packet | Concurrent writes | Wrong positions | Callback p99 | Thread CPU budget |
|---|---:|---:|---:|---:|
| 96 kHz / 7.1 / 120 | 36,198 | 0 / 240,000 | 181.52 µs | 6.626% |
| 48 kHz / stereo / 480 | 37,081 | 0 / 960,000 | 114.02 µs | 0.842% |

Both strict runs passed: 8,000 measured callbacks (including idle), zero
observed allocation/free calls, zero waveform mismatches, zero observed
wall/CPU budget exceedances. These are unpaced writes, not a measurement of
typical human UI activity or the number of audio-adopted packets. Timing and
allocation coverage are limited to this glibc callback audit and workloads.
Core tests separately compare retained echo/reverb/spectral and LFO phase
history, while actual OBS and Qt tests exercise the live patch procedure.

## Shared interpolated oscillator (2026-12-03)

The AudioNoise investigation motivated an independent shared LFO lookup,
without importing upstream code. The immutable compile-time 1024-interval
float table occupies 4100 bytes including the wrap endpoint. Linear
interpolation uses normalized double phase and periodic indices; no
allocation, lazy initialization, locks, or per-sample trigonometric
library call. Phase accumulation, frequency changes, reset and stereo
offset semantics remain unchanged. Sine/cosine are used by MixModulator,
ReactiveSource, Time (chorus/flanger/vibrato/retro pitch) and Space phaser.
Other oscillators (including vocoder vibrato) and filter coefficient
design are unchanged. The internal functions require finite phase in
[0,1.5]; callers maintain this invariant. The dense analytic test
measured maximum absolute sine and cosine error 4.74727e-6, and checks
quadrant boundaries and rate changes from 8 to 192 kHz.

Five paired runs of the same real engine workloads, GCC -O3 -DNDEBUG,
pinned CPU 0 on Ryzen 7 7700, 2500 blocks of 480 frames each, stereo
48 kHz (matrix benchmark uses four sine routes and no audio input).
Median of per-run mean microseconds per block:

| Workload | Before | After | Time reduction |
|---|---:|---:|---:|
| Chorus | 21.9487 | 14.6803 | 33.1% |
| Flanger | 22.9022 | 12.9423 | 43.5% |
| Retro pitch | 21.3978 | 20.7713 | 2.9% |
| Phaser | 31.7458 | 26.2017 | 17.5% |
| Four LFO routes | 17.5857 | 5.8799 | 66.6% |

Concurrent desktop workloads produced timing outliers; the modest
retro-pitch difference is not strong evidence of improvement for that
mode. These are local core-only measurements, not whole-host deadlines
or cross-platform speed guarantees. Reproduce using the opt-in
`hyperdsp-benchmark-oscillator` target or compile
`tests/benchmark-oscillator.cpp` with `-O3 -DNDEBUG -Isrc`, against
the previous headers at deb4ba6 and the new headers.

Comparison of two-second stereo processed signals (997 and 3721 Hz)
against deb4ba6, at 44.1/48/96 kHz, with live rate/pitch/width changes,
15 combinations across Chorus, Flanger, Vibrato, Retro Pitch and
Phaser. Maximum absolute sample difference 0.0003864; worst relative
RMS error 0.00024947 (high-feedback flanger). No invalid output or
length differences. Numerical approximation is deliberate, not
bit-identical or a listening-quality claim.

Full Linux regression: 75/75 CTest tests passed, including actual OBS
processing and Retro Speech.

## Exact derived scalar caching (2026-12-03)

Color caches the effective post-route drive-to-gain transform; Time's
retro pitch caches its pitch-to-ratio transform. The shared DerivedScalar
helper now permits a double result (pitch), retaining the original float
result type for existing callers. Each distinct ramp or modulation value
is evaluated by the same original math expression; identical successive
inputs reuse the result. Neither cached transform depends on sample rate
or topology. No approximate exponentials, no phase rounding, and no
changes to latency, saved settings, or effect IDs.

Five alternating paired runs on the Ryzen 7 7700 (CPU 0, GCC -O3
-DNDEBUG, 5000 stereo blocks of 480 samples at 48 kHz), median mean
microseconds per block:

| Workload | Before | After | Time reduction |
|---|---:|---:|---:|
| Damped fold steady | 5.9104 | 3.7100 | 37.2% |
| Retro pitch steady | 19.6686 | 15.6093 | 20.6% |
| Tanh saturation steady | 16.2915 | 13.8543 | 15.0% |
| Damped fold continuous ramps | 5.7789 | 5.6174 | 2.8% |
| Retro pitch continuous ramps | 21.8435 | 22.0220 | -0.8% |
| Tanh saturation continuous ramps | 15.5558 | 15.6656 | -0.7% |

The last three differences are small relative to timing variability.
No benefit is claimed for continuously changing controls. Reproduce using
the opt-in hyperdsp-benchmark-derived-scalar target or compile
tests/benchmark-derived-scalar.cpp against 88916d1 and the new headers.

An independent baseline/candidate comparison of rendered stereo float32
audio at 44.1/48/96 kHz, including live pitch changes, saturation,
triangle and damped folding, bitcrusher, 1x/4x oversampling, LFO drive,
and drive edits/disabling the route, produced 9,028,800 bytes in each
render. cmp and SHA-256 matched exactly
(b0a9e7b80b7e7ecca223b89fdd8f6457a3e96c727eaed8dc1d782a499cdf4753).
The double-cache regression checks exact ratio and evaluation count
through repeated values, retargeting, and invalidation.
These are local DSP results, not whole-host or worst-case timing claims.

Full Linux regression: 75/75 CTest tests passed.

## Shared peak scan investigation (2026-12-03; not adopted)

A peak follower can theoretically reuse a linked input scan while keeping
its independent attack/release state. Three implementations were tested:
unconditional sharing when a peak route is present, a separate multi-peak
dispatch path, and a sentinel argument to the existing reactive source.
All preserved exact output in the new mixed-route 96,000-frame regression,
including staggered activation, retargeting, source changes, resets,
different envelopes, stereo/eight-channel inputs and NaNs. Independent
phase, envelope, amount ramps and band history must not be merged.

The optimization was rejected. Seven paired runs of the separate dispatch
variant showed 24% less time for four eight-channel peak routes, but
25.7% more time for one eight-channel peak route and 12.9% more time for
four LFO routes. Eight alternating-order paired runs of the sentinel
variant showed 33.9% less time for four eight-channel peak routes but
48.3% more time for one eight-channel peak route and 23.7% more time for
one LFO route. CPU contention made the estimates noisy; neither variant
provided convincing no-regression evidence on the common paths.
All workload checksums matched across candidates.

The installed production implementation remains at the previous exact
scalar-cache checkpoint. The new route-history regression and opt-in
hyperdsp-benchmark-modulation-routes target remain for future work.
Compile tests/benchmark-modulation-routes.cpp with -O3 -DNDEBUG -Isrc.
Raw logs and the last experimental patch are retained locally under
~/.cache/hyperdsp-opus/shared-peak-study-91a4ae0. Future sharing should
target a prepared, configuration-specific execution path with measured
benefits and no common-path regressions; do not pool stateful LFO or
band-envelope histories solely because their current settings match.

## Convolution partition scheduling — 2026-12-05

Use an isolated Linux Release build with the allocator audit as above.
Generate deterministic synthetic dense decaying four-second PCM16 IRs (not
room recordings or listening presets):

```sh
ir_dir="$(mktemp -d)"
python3 tools/generate-convolution-benchmark-irs.py "$ir_dir"
for rate in 48000 96000; do
  for frames in 120 480; do
    for kind in convolution convolution_matrix; do
      count=1
      if [ "$kind" = convolution_matrix ]; then count=4; fi
      LD_PRELOAD="$PWD/build/hyperdsp-benchmark-allocations.so" \
        build/hyperdsp-benchmark-audio "$PWD/build/hyperdsp.so" "$PWD" \
        --case "$kind" --rate "$rate" --frames "$frames" \
        --ir "$ir_dir/ir-$rate-$count.wav"
    done
    LD_PRELOAD="$PWD/build/hyperdsp-benchmark-allocations.so" \
      build/hyperdsp-benchmark-audio "$PWD/build/hyperdsp.so" "$PWD" \
      --case convolution_matrix --rate "$rate" --frames "$frames" \
      --ir "$ir_dir/ir-$rate-4.wav" --transitions
  done
done
```

Stereo, Ryzen 7 7700, actual libobs filter callback, one 2,000-callback
measurement per phase. Structural mode alternates 0 and 200 ms wet
predelay with 50 ms crossfades, checking identical output between
inline and control-thread handoff runs. Tail FFT work is synchronous.
Originally all paths hit their 1024-sample tail boundaries together;
priming each path with a different length of silent prehistory staggers
those boundaries without altering the causal impulse response or delay.

96 kHz, 120 frames (1,250 us budget), four-second true stereo IR:

| Phase | p99 before (us) | p99 staggered (us) | overruns before / after |
|---|---:|---:|---:|
| Idle | 1770.16 | 361.24 | 142 / 0 |
| Concurrent settings edits | 1410.17 | 337.49 | 83 / 0 |
| Structural inline | 1941.91 | 718.89 | 237 / 0 |
| Structural handoff | 1870.85 | 703.81 | 196 / 0 |

Across the final 16 steady-state and eight structural phases (48,000
measured callbacks), zero observed allocations/frees, waveform
mismatches, wall-clock budget exceedances or CPU-time exceedances.
Maximum 96 kHz/120-frame structural handoff callback 908.28 us.
Independent direct-convolution comparison on dense 4097-tap four-route
matrix had maximum absolute error 1.52e-7. These are single-run
observations, not hard real-time guarantees. 192 kHz, multi-source,
physical hardware, alternate CPUs/OSs and arbitrary IR content are not
qualified by this matrix. Do not use the synthetic IRs as listening presets;
their dense coefficients can produce large output gain.

## Mono Clock Sync scratch reuse — 2026-12-07

Mono converter output already has the required planar layout. Reuse its
prepared packed buffer until the next callback; eliminate the extra 8,704
float allocation (34 KiB, about one third of the application-owned mono
scratch) and the per-packet output copy. Multichannel deinterleaving,
input sanitation, converter quality, timestamps and the PI loop are unchanged.
The new core test checks scratch capacity and exact equivalence to sanitized
input across all three qualities, variable/maximum packet sizes, priming and
reset. Linux actual libobs clock capture passed.

Eight alternating-order mono benchmark runs (four before/four after,
48 kHz, 120/480 frames, cold start, telemetry, concurrent no-op edits)
plus a candidate stereo structural run: 36,000 callbacks across both builds,
zero observed allocator/free calls, waveform/timestamp errors or callback
budget overruns. Baseline is the preexisting local build binary, not a fresh
isolated build of HEAD. Timing variation across runs does not establish a
CPU speedup; the deterministic scratch/copy reduction is the benefit.
An independent build against the exact previous and candidate headers
compared 2,725,180 bytes of frame counts, timestamps and mono float output
across all three qualities, variable/max packets, nonfinite inputs, drift
and discontinuity. The serialized outputs matched byte-for-byte (SHA-256
3e4d8e220b7ad21d40eddfcec08402c5a3c706163bcae2bbda765fc1404664a6).
No claim about physical-device underruns or other DSP paths.

## Statistical modulation benchmark (nanobench pilot, 2026-12-11)

The existing checksum/mean benchmark and actual libobs callback profiling
remain unchanged. For microbenchmark statistics use the new opt-in
development-only target (same Release configuration):

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DHYPERDSP_BUILD_BENCHMARKS=ON
cmake --build build --target hyperdsp-benchmark-modulation-statistical
build/hyperdsp-benchmark-modulation-statistical
build/hyperdsp-benchmark-modulation-statistical --json > modulation-bench.json
```

The eight workloads are the existing 480-frame, 48 kHz peak follower
(2/8 channels, 1/2/4 routes) and LFO (1/4 routes) configurations.
They exercise the production ModulationMatrix directly, with a
deterministic synthetic signal and state carried across blocks.
A separate 32-block warm-up checks finite, nonzero output. Nanobench
adds its own warm-up, 31 epochs and at least 64 blocks per epoch.
The checksum is consumed to prevent dead-code elimination. Hardware
counters are disabled for portability. JSON includes raw epoch
measurements, iterations, median elapsed seconds per block and median
absolute percentage error (MdAPE, dispersion of epoch measurements,
not a confidence interval). The human-readable report uses microseconds.
This is a microbenchmark, not an OBS callback/deadline, physical audio
or allocation audit; use the existing callback benchmark for those.

Nanobench v4.3.9 (MIT, exact commit and file hashes in
third_party/nanobench/PROVENANCE.md) is vendored unmodified. Only the
opt-in benchmark compiles it; no production plugin dependency, network
fetch on build, packaging change, or automatic timing threshold.

Initial local Release run on Ryzen 7 7700/Linux Mint, eight workloads,
31 epochs each; the CMake-built executable's JSON was parsed and
checked for all expected unique workload names, finite positive
elapsed times and iteration counts. Median us/block and MdAPE:

| Workload | Median us | MdAPE |
|---|---:|---:|
| peak_2_1 | 2.424 | 1.84% |
| peak_2_2 | 3.445 | 1.24% |
| peak_2_4 | 5.543 | 1.02% |
| peak_8_1 | 3.041 | 0.61% |
| peak_8_2 | 5.003 | 0.45% |
| peak_8_4 | 9.248 | 0.19% |
| lfo_1 | 3.587 | 0.45% |
| lfo_4 | 6.286 | 0.22% |

These measurements are a baseline, not evidence of acceleration
or a universal CPU budget. Human-readable output and invalid-option
refusal verified; graph-modulation, modulation-matrix and modulation
CTest checks passed 3/3. Full suite not rerun because production
code is unchanged. Raw local evidence is in the Windows-mounted
meristem-cache/nanobench-pilot.WhfCUs directory. No install or push.
This pilot is a candidate for shared development tooling, not yet
adopted across the other Loam repositories.
