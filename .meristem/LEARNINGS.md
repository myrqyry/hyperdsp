<!-- meristem-template:v1 -->
# Learnings

Project-local reusable lessons. A learning should prevent future work or error, not merely narrate what happened.

Use entries like:

## YYYY-MM-DD — Learning

- **Signal / failure:**
- **Mechanism:**
- **Scope:**
- **Evidence:**
- **Recommended behavior:**
**Validation status:** observed | tested | unvalidated

## 2026-11-27 — Real-time engine ownership

Clock Sync returned engine-owned output buffers after unlocking its processing mutex. A downstream libobs probe that changed quality twice on a control thread while consuming the packet reproduced a heap-use-after-free under AddressSanitizer. The bounded latest-wins handoff now exchanges ownership only at the next serialized callback boundary, and the control writer reclaims superseded or retired state. The actual probe passes ASan after the repair; a 50,000-publication ownership stress test passes ASan/UBSan with all destruction on control. Explicit converter replacement still re-primes; host-level libobs locks and third-party internals are outside this guarantee. Preserve audio history on ordinary parameter edits rather than rebuilding state.

## 2026-11-27 — Dynamics contention regression

With a constant full-wet −20 dB limiter and concurrent release edits, the old OBS adapter leaked 449,130 samples above the test ceiling across 3,000 packets (peak 0.4). Audio-owned DSP state with latest-wins routed settings now passes the identical test (peak 0.1, zero violations across 3,000 packets and 30,966 control updates on one run). Subscription references are prepared and reclaimed off audio; telemetry invalidates on publication and checks its epoch/generation so old blocks cannot revalidate stale data. Numerical dynamics, actual libobs capture and Qt filter-analysis focused tests pass. Remaining adapters still use try-lock bypass; prioritize Spectral/Color/Graph, and do not run allocating format resets on the callback.

## 2026-11-27 — Latency continuity during control edits

A downstream libobs probe compares each sample against a deterministic delayed stereo input. The old adapters produced 579,636 incorrect sample positions (Color, 24 samples delay) and 612,273 (Spectral, 1024 delay) of 960,000 positions each under concurrent control edits. Shared routed settings now optionally own a control-prepared format-dependent engine. Only control copies/reclaims references; audio borrows the engine and applies same-format settings in place. Both regression probes report zero errors (123,568 and 422,660 concurrent updates respectively on this run); seven focused numerical/libobs tests passed. Explicit topology changes still reset and are not crossfaded.

## 2026-11-27 — Graph control and audio ownership

Graph macro updates formerly acquired the graph processing mutex and caused dry latency discontinuities: 697,753 incorrect sample positions in a 960,000-position downstream libobs probe. Graph replacement and validated fixed-size macro snapshots now use the ownership handoff. The control-side accepted values/immutable metadata support saves, restore and properties without accessing mutable audio history. Same-graph macro edits retain node/delay state; topology replacements are still not crossfaded. The probe passed with zero errors, including a run with 3,248,554 updates and 203,034 property inspections. Full Linux Release rebuild and all 57 CTests passed, including builder, recovery, monitor and LADSPA graph. Five of 15 standalone filter adapters (Clock Sync, Dynamics, Color, Spectral, Graph) no longer take processing mutexes. Ten remain: Native, Formant, Time, Space, Stereo, Mic, Multiband, Dynamic EQ, Transient and LADSPA. The separate nonblocking telemetry publication mutexes remain. Next: reuse format-prepared routed settings for Time/Space/Formant; then migrate native/simple standalone effects, and separately refactor LADSPA metadata and parameter preparation. Live CPU timing, ThreadSanitizer and Windows/macOS qualification remain unverified.

## 2026-11-27 — Time, Space and Formant history continuity

The real libobs history contention fixture compares fresh engines receiving identical deterministic stereo bursts and silence, changing an inactive parameter concurrently on one. Original adapters diverged at 268,360 (Time), 404,405 (Space), and 25,249 (Formant) of 480,000 sample positions each. Prepared routed settings now preserve DSP history on same-mode edits. All three probes report zero mismatches, including echo/reverb tails; 7 focused tests passed. Format-dependent allocation stays off audio. FractionalDelay::clear now resets position and valid-history length in constant time, treating unwritten taps as zero; all current callers write every channel before advance. Interpolation after clear, wrap and repeated clear has regression coverage. Explicit topology resets still discard history, no crossfade or live timing claim.

Full Linux Release rebuild and all 57 CTests passed; Time core ASan/UBSan passed. Eight of 15 adapters now avoid processing mutexes. Remaining: Native, Stereo, Mic, Multiband, Dynamic EQ, Transient, LADSPA. Next: fixed-size non-routed settings snapshots for the simpler telemetry-enabled adapters, and a dedicated LADSPA ownership pass. Telemetry publication try-locks, live CPU timing, ThreadSanitizer and other OS qualification remain outstanding.

## 2026-11-27 — Dynamic EQ, Multiband and Transient

Reused the bounded settings handoff with optional routes (non-routed settings do not subscribe). DSP histories remain audio-owned, control changes take effect at packet boundaries, and telemetry uses generation/epoch checks as Dynamics does. Baseline libobs history probes diverged at 76,451 Dynamic EQ, 120,034 Multiband, and 119,983 Transient sample positions out of 480,000 each under repeated no-op/inactive edits. After migration all three matched reference exactly; band-transient also matched under 214,917 updates. Ten focused tests passed. Mode/crossover resets remain deliberate; monitor publication try-locks remain.

Full Linux Release rebuild and all 57 CTests passed. Eleven of 15 adapters now avoid processing mutexes. Remaining: Native (legacy route keys, use custom control-side subscription preparation), Stereo (single-writer diagnostic generation), Microphone (profile/rate changes and fixed-size engines), LADSPA (separate metadata, immutable control packet and third-party instance lifetime). Telemetry publication try-locks, live CPU timing, ThreadSanitizer and cross-platform verification remain outstanding.

## 2026-11-27 — Native Filter, Stereo and Microphone

Standalone history contention probes reproduced 2,208 Native Filter, 7,680 Stereo and 11,147 Microphone incorrect sample positions out of 480,000; all matched uninterrupted reference after handoff migration. Native uses control-prepared legacy route keys and logical comb reset (no bulk clearing), with ring-wrap/reset impulse coverage. Stereo audio owns diagnostics; generation rejects outdated snapshots immediately on control updates, covered by procedure test. Mic profile stages now use four fixed-capacity biquads, no heap allocation on profile configuration; profile/rate changes still reset state. Full Linux Release rebuild and all 57 CTests passed. Fourteen of 15 adapters now avoid processing mutexes. Only LADSPA remains: separate control-side validated mix/LFO/route/port packet and saved-target strings from audio-owned engine state; use a bounded ownership handoff for same-instance parameter updates and off-callback retirement of replacement plugin handles. Existing properties read instance route strings under processing mutex; make these control-owned or immutable. Preserve pre-activation initial controls and invalid-library dry fallback. Then address the independent monitor/telemetry publication try-locks. ThreadSanitizer, cross-platform and live timing/installed GUI qualification remain outstanding.

## 2026-11-27 — LADSPA processing mutex migration complete

LADSPA now prepares validated numeric controls, route destinations and external subscriptions off audio and hands off packets retaining the existing plugin or a prepared replacement. Initial controls are connected before activation. Only audio mutates published instance state; property reads use accepted immutable metadata and saved target names. Invalid selections retain deliberate dry bypass, and replacements are not crossfaded. Real libobs SDK amplifier regressions reproduced 26,879 incorrect sample positions on same-instance updates and 960 during equivalent mono/stereo plugin replacement. Both now report zero across 480,000 positions each; final full suite also verified concurrent property inspection (17 reads during 272 replacements). Full Linux Release rebuild and 57/57 CTests passed. All 15 filter adapters have removed processing mutex acquisition. Only GraphMonitor and FilterTelemetry publication try-locks remain on audio paths; control/worker/catalog locks stay off audio. Third-party run() real-time behavior, installed GUI, callback timing, ThreadSanitizer and other platforms remain unqualified. Next use bounded single-writer/multi-reader snapshot storage for diagnostic publications with coherent-frame stress tests; do not use a non-atomic seqlock over mutable payload.

## 2026-11-27 — Diagnostic snapshot mutexes removed

GraphMonitor and FilterTelemetry share RealtimeSnapshot: three preallocated slots, single serialized publisher, bounded atomic reader pinning, no non-atomic seqlock payload. A publication may be skipped when both spare slots are pinned; readers may miss a frame under contention. Invalidation is epoch-checked before and after copying; existing versioned procedure layouts and leases are unchanged. New deterministic pinned-reader saturation and recovery test plus 100,000 publication attempts with four readers passed (261,522 coherent reads on full-suite run). ASan/UBSan passed; ThreadSanitizer failed to start with unexpected memory mapping (exit 66), so race-sanitizer qualification remains outstanding. Actual libobs graph monitor three-reader and four standalone analysis two-reader regressions passed, including in-flight invalidation. Full Linux Release rebuild and 58/58 CTests passed. No std::try_to_lock remains in src; remaining mutex acquisition sites audited as control/worker/catalog only. Do not infer end-to-end real-time safety or deadline compliance from this alone: next measure callback duration distributions, allocation behavior and OBS integration under load, then qualify platforms. Third-party LADSPA run() and libobs internals remain outside the host's mutex guarantee.

## 2026-11-27 — Install, remote checkpoint, measured performance

Installed 0c7d0ea to the existing legacy OBS plugin directory via staged install and per-file atomic replacement; 17 files verified against staging and installed libobs graph monitor smoke passed. Previous installation backed up at /tmp/hyperdsp-pre-mutex.xWz50j/hyperdsp. Running OBS still mapped the old inode; did not restart. Pushed and verified 0c7d0ea on origin/ci/shared-linux-build. Remote main has independently advanced through 5d5dc74 (platform matrix, spectral FMA and UI fixes); not merged or overwritten. Reconcile before main release.

New opt-in Linux benchmark wraps production callbacks in real registered libobs filters, separates timing from output comparison, reports wall quantiles, thread CPU budget and overshoot count. Test-only glibc interposer requires initial-exec TLS (default TLS crashed during loader startup; corrected and self-check verified). Six steady-state workloads at 48 kHz stereo/480 frames, 2,000 blocks per phase, 24,000 measured callbacks per run. Previous installed binary (exact source unknown) had hundreds of thousands of mismatching sample positions under edits; new binary zero for every workload, zero observed interposed allocation/free calls in both audit runs. First audit had zero >10 ms callbacks; CMake-built repeat had one 11.955 ms spectral-gate callback under edits. No deadline guarantee. See docs/realtime-profiling.md for measured data, scope and reproduction. Next expand benchmark coverage, active telemetry, layout/block-size and topology transitions, paced load; investigate tail latency, then reconcile main and cross-platform qualification. Benchmark-only checkpoint not installed or pushed.

## 2026-11-27 — Expanded callback audit across all adapters

Expanded opt-in libobs benchmark to 16 workloads covering all 15 adapters, 120/480-frame blocks, real graph/analysis/status polling and concurrent readers. Clock Sync tests simulated 400 ppm drift, variable packet sizes, timestamps and channel relation; LADSPA uses explicit SDK amp.so fixture. Final strict audited runs: 128,000 callbacks total, zero waveform/timestamp errors, zero observed allocator/free calls, zero wall or CPU budget overruns in those runs. Earlier expanded 120-frame run had one graph wall-time overrun (2.810 ms vs 2.5 ms budget) with only 0.268 ms thread CPU; exact scheduling cause unverified. Fixed benchmark validity threshold for low-energy graph output, not production DSP. Full Linux Release CTest 58/58 passed. Docs/realtime-profiling.md preserves measurements and scope. Next test cold/structural adoption, multiple simultaneous sources, rates/layouts, paced workload, then investigate any measured hotspots; do not optimize from median FFT cost alone. No production changes, no install/push in this checkpoint.

## 2026-11-27 — Cold, structural and multichannel audio callback audit

Added cold measurement, seven acknowledged topology changes per phase, mono/stereo/5.1/7.1 layouts, 48/96 kHz rates, per-channel waveform comparison, exact SDK amplifier gain and Clock Sync segment re-priming/timestamp checks. Final six audited matrices (including warm compatibility run) passed: 384,000 callbacks, 896 scheduled configuration changes, zero observed heap allocation/free calls and zero waveform/timestamp errors. 31 wall-time deadline exceedances, zero thread-CPU deadline exceedances; do not infer hard real-time guarantee or identify scheduler cause without a trace. At 96 kHz 7.1 with 120 frames the graph p99 reached 1.077 ms of 1.25 ms; Color boundary maximum 170.23 us, no heap calls. The spectral FFT is the next measured optimization target, with paced simultaneous-source workloads and scheduler tracing still pending. Layouts were configured in separate processes, not live format changes. Full Linux Release CTest 58/58 passed. No production changes; no install or push. Detailed reproduction and scope in docs/realtime-profiling.md.

## 2026-11-27 — Measured FFT optimization

At 79bacd3 the 96 kHz/7.1/120-frame spectral and graph workloads were approaching the callback budget. Replaced strided std::complex butterflies with stage-contiguous twiddles and explicit real/imaginary arithmetic specialized by direction. GCC 13 confirms 16-byte vectorization with default Release flags; no new dependencies/ISA assumptions/fast-math. Three pinned microbench runs: 132.178 to 9.783 us per 1024-point forward/inverse pair (13.5x). Alternating real-libobs A/B, three runs per effect/build: spectral p99 1046.88 to 275.66 us, CPU budget 34.463 to 8.217%; graph p99 1205.47 to 357.45 us, CPU 39.046 to 12.507%. Each build 24,000 measured callbacks, zero observed heap calls or within-build contention mismatches; wall overruns 156 to 8, zero measured thread-CPU overruns. Direct double-precision DFT and round-trip tests pass with unchanged baseline numerical error. Carried forward the noinline spectral-hop fix and diagnostics from main bcbb632; GCC 13 x86-64-v3 core tests pass, GCC 15/native platform verification remains. Stage tables add ~4 KiB per 1024-point FFT. New larger preview workspace failed at a 512 KiB process stack; moved its 32768-point FFT and impulse to the isolated non-audio worker heap, then same limited-stack test passed. Full Release 59/59 passed before the preview-only adjustment; rebuilt module, preview, Qt builder and FFT focused tests 3/3 plus limited-stack preview passed afterward. Reproduction and caveats in docs/realtime-profiling.md. Next: paced simultaneous-source qualification and reconcile remote main before release. No install/push in this checkpoint.

## 2026-11-27 — Paced simultaneous-source qualification

Added opt-in --sources 2|4|8 for active spectral/graph cases, independent OBS sources and filter states, distinct deterministic inputs and references, synchronized producer threads, thread-local callback probes, 20 Hz telemetry and 10 Hz no-op UI edits. Recreate sources between phases (initial exploratory run reused OBS timestamp state, causing host timestamp warnings). Final five audited runs all passed: 56,000 paced callbacks on c00f6dc, 16,000 on saved pre-FFT module, zero observed allocator/free calls and waveform mismatches. Eight stereo graphs at 48 kHz/480 frames ran 20 s per source, combined callback CPU 15.285% of one core. Eight 7.1 graphs at 96 kHz/120 frames pre/post FFT: combined callback CPU 325.636% -> 115.041%, worst source p99 4956.08 -> 969.27 us, callback overruns 1795 -> 78, submission deadline misses 8671 -> 1860. Scheduling/host misses remain; synthetic source submission is not actual mixed/device output and strict pass is not a deadline guarantee. Full final Linux Release CTest 59/59 passed, including preview changes from c00f6dc. Docs/realtime-profiling.md records methodology and data. Next: actual OBS mixed output capture, staggered sources/scheduler investigation, reconcile main and qualify platforms. Test-only checkpoint, no install/push.

## 2026-11-27 — Actual OBS mixed-output qualification

Opt-in benchmark-mix uses isolated OBS graphics canvas, four independently paced spectral-unity/-6 dB graphs and actual three-track audio_output_connect callbacks. Distinct tones, track assignment, exact summed waveform, stereo relationship, per-block amplitude/phase/residual and timestamp continuity verified. A real threshold macro alternates 0/1 (range zero), both states observed via GraphMonitor V3 on all four sources. Strengthened positive runs: 187 blocks/191,488 stereo frames per track, zero missing/invalid/error counts, 51 updates per source. Wrong-route negative control failed with 374 amplitude violations even though combined track sum still matched. 60 ms producer lead and excluded priming/draining, isolated Xvfb/matching OBS graphics module. No physical device/encoder or live OBS settings accessed; test-only change, no install/push. Next reconcile main and native platform matrix, then actual desktop output/device qualification where needed. See docs/realtime-profiling.md.


## 2026-11-27 — Reconcile real-time optimization branch and native CI

Merged the local main theme checkpoint 0e740cf (including remote main 5d5dc74 and its native packaging) into the real-time branch without conflicts; DSP handoff, FFT, graph, LADSPA and telemetry runtime unchanged from be3700e. Prior run 45960030248: Linux 2/2 passed, all six native jobs failed at Jansson's CMake 4 policy declaration before plugin compile. Reproduced the error with isolated CMake 4.2.3; after the Jansson-only fix, libsamplerate exposed the same issue. Scoped minimum policy 3.5 to both pinned dependency add_subdirectory calls, no archive/hash changes. Fresh CMake 4.2.3 Release portable dependency/native fixture build 59/59 passed (51.91 s), exact JUnit inventory verified. Staged 20-file package passed catalog, scanner, CLI and mixed-output capture (187 blocks, zero errors). GCC 15.2 -O3 -DNDEBUG -march=x86-64-v3 FFT and spectral core tests pass, partition error zero. CI minimum 59 on every leg. Push reconciled branch for full matrix qualification; remote main promotion remains gated on actual native results. No live install/restart.

## 2026-11-27 — PR #2 native QtTest blocker

At 9700cec, Codex and Kilo reported no findings; Linux OBS 32 and 33 passed both dispatch run 46065496698 and PR run 46065660442. All six native dispatch jobs got past the CMake policy issue and stopped at missing Qt Test. Reproduced via CMAKE_DISABLE_FIND_PACKAGE_Qt6Test=ON; replaced QTest interactions with test-only Qt Widgets event driver (actual mouse/key dispatch and event-loop waits), mechanically verified all existing test assertions retained. Three affected cases passed, then CMake 4.2.3 portable-dependency full suite passed 59/59 in 41.87 s, exact JUnit inventory verified. ldd confirms neither UI test links Qt6Test. Native CI must still establish platform-specific behavior; no production code change or relaxed test gate.

## 2026-11-27 — Native tests reached macOS; fix export and pacing

PR #2 run 46069144154 on 10801c4: Linux 2/2 passed; macOS compiled and executed 59 CTests on all four legs (50–52 passed, 7–9 failed). Windows MSVC C2375 from native-amp.cpp dllexport redeclaration of LADSPA SDK C symbol. Use .def export on Windows, verified isolated Windows-target COFF stub export with Clang/LLD and pinned header (not full MSVC build). Mac timeouts occur in long paced tests; OBS logs timestamp drift, graph-recovery 20.88 s compared with ~4 s local. Eleven fixtures now use absolute steady-clock release deadlines, unchanged samples/assertions/timeouts. Numeric UI failure diagnostics and stable C locale; widget-events helper per-instance single-button gestures, explicit modifiers, numeric-only key text, precise timer event-loop wait. Kilo's claim that C++ inline variables have separate per-TU copies was incorrect (ODR); nevertheless explicit per-instance state preferable. Local CMake 4.2.3 portable dependency 59/59, 38.59 s, exact inventory verified. Native fixes pending hosted validation; no production changes or live install.

## 2026-11-27 — Windows-only remaining qualification

PR #2 run 46081948114 on 4788bdd passed 6/8 native legs (Linux 2/2, macOS 4/4, verified packages); both Windows compiled and executed CTest 35/59. 23 plugin-loading tests fail error 126, Builder (direct Qt/OBS frontend linkage) passes. Candidate fix: stage exact CMake-linked DLLs in Windows build-tree only, checksum against SDK and independently load plugin in a fresh Python process using LOAD_WITH_ALTERED_SEARCH_PATH. Exact missing transitive dependency not identified; Windows rerun required. Remaining standalone native-filter segfault reproduced at Linux 1 MiB stack limit (139); two large comb history engines exceed that stack. Heap allocate test instances like production; same restricted-stack test passes. Full Linux portable dependency CTest 59/59, 38.80 s, exact JUnit inventory. No production DSP changes, test reductions or live install.

## 2026-11-27 — Windows review follow-up

Kilo's CMake JOIN delimiter warning is incorrect: independently configured a minimal CMake project with the exact nested-expression separator and asserted exact newline-delimited bytes; no stray angle bracket. Hosted Windows run 46084707743 also confirms manifest parsing, matching SDK DLL digests, DLL load preflight, all 59 tests and 20-file package verification on OBS 33.0.3; both Windows jobs passed. Missing-manifest diagnostic review is valid: preserve the original exception as cause and explicitly distinguish missing versus empty manifest, including the expected path. Exercised actual stage function failure paths with a temporary directory: red FileNotFoundError, green both explicit ValueErrors. No change to valid manifest handling or package behavior.

## 2026-11-27 — Merged build and documentation reconciliation

Final PR head 2b7dafe passed all eight native matrix legs (run 46088111680); merged at 5a09e5c. Post-merge main run 46089690710 exposed repeatability failures on Apple Silicon: OBS32 Color fixture fallback RMS .321089 versus dry .282843; OBS33 LADSPA history contention zero errors but zero property reads (14 updates). Both 58/59; cause unresolved, no assertion relaxation. Linux merged Release 59/59 in 38.81s, exact inventory verified; staged 20-file legacy package passed dependency resolution, catalog, scanner, CLI, three-track mixer (187 blocks, 191488 frames/track, zero errors). Installed package matches staging byte-for-byte and isolated installed-module catalog smoke passed. Previous installation retained outside the plugin directory; existing desktop OBS left running. Documentation reconciles old mutex descriptions, platform qualification, scanner layout and benchmark scope without rewriting historical results. Native audible audition, physical output, live producer validation and extreme scheduling remain open.

## 2026-11-27 — Repeatability, not weaker DSP assertions

Main run 46089690710 finished 6/8. Reproduced both Apple Silicon failure
conditions locally: Color with 350 ms delayed Sound procedure, old
200 ms settling gave RMS .586232 vs .282843; LADSPA with 25 ms writer
spacing gave one edit, zero property reads, zero errors/480000 samples.
Color now respects the documented 500 ms freshness window plus a
separate ramp warmup. History/latency fixtures use bounded control
progress checkpoints between audio segments, including a full
16-update metadata-read interval before the last quarter. Retain
the delayed/throttled regression conditions; targeted tests pass with
fallback .282843 and 25 structural edits, 1 metadata read, no errors.
Full 59/59 CTest in 39.16 s, exact inventory. No production changes or
test reductions; native qualification pending.

## 2026-11-27 — First cross-source sidechain slice

Appended route source ID 11 (Sidechain audio peak) without renumbering
existing sources. Shared route properties in six adapters and the graph
Builder select public OBS audio input UUIDs. ExternalInputs worker
attaches weak-source capture taps; capture publishes linked finite peak
and monotonic arrival as one atomic (150 ms expiry), no PCM buffering or
producer calls from receiving DSP. Source removal invalidates the tap,
and state survives until synchronized detach or deferred destruction.
No permanent source refs or new processing mutexes.

Red actual libobs Dynamics: old build ignored source 11 and had no
picker. Green RMS .141419 active versus .282843 base, mute/stall/remove/
destroy fallback and recovery. Graph and Qt tests red before integration;
green graph RMS .0538946 as independently calculated, fallback .0178462,
weak producer expired without explicit remove, Builder picker/Apply/
missing ID retention. Core missing channel and unknown ID rejection
retained. Four focused cases and complete 59/59 Linux CTest in 48.91s,
exact inventory verified. New [guide](../docs/sidechain.md) states
remaining boundaries: legacy Native/LADSPA properties, deduplicated taps,
independent attack/release and actual sample-aligned sidechain detector,
physical output/native platforms and capture-specific timing/alloc audit.
No install or push of this feature checkpoint.

## 2026-11-27 — Sidechain connection clarity

User emphasized that even with wiring experience sidechain setup is
confusing; prioritize explicit source → control → affected effect,
quiet/loud results and measured activity, not opaque route terminology.
Shared native properties now derive a visible sidechain flow summary
from the selected source UUID, destination and signed amount. Builder
adds + Sidechain for existing macros (initial -0.5), named route list,
selected graph and a per-binding quiet→loud illustration using actual
metadata, default macro value, range clamping and reversed endpoints.
Draft illustration is explicitly not a live meter. Route identity
survives source rename; missing source shown unavailable. Red native
property and Qt widget tests failed before implementation; green
actual OBS route and Qt tests, including both directions of a reversed
binding, source rename and explicit Apply. Rendered Qt panel inspected
at normal width (parameter detail scrolls below controls). Full Linux
59/59, 44.26s, exact inventory. No DSP changes, no install/push.
Direct no-macro ducking setup, live peak and contribution indicators,
visual cables, legacy adapters and native-platform qualification remain.

## 2026-11-27 — Intent-first ducking, no restricted editing mode

User clarified that approachability should never come from hiding useful
professional controls. Add convenience actions that produce ordinary
editable graph objects; explain the relationship and outcome, retain
all meaningful settings. Builder Lower volume when… appends a gain
node, unique macro with -12/0 dB endpoints and base 1, and peak route
with amount -1, attack 20 ms, release 350 ms. Existing graph preserved;
no live changes before Apply. Direct reduction range edits the actual
binding endpoint. Source 11 uses configurable linear attack/release
ramp durations (1–200 / 10–2000 ms); other external sources retain 10 ms
smoothing. Repeated equal snapshots do not restart a ramp. Red tests
proved missing shortcut and ignored timing (half attack 1, half release
0); green half attack .500003, half release .499822, exact settled 1/0.
Qt test verifies graph append, original graph preservation, reduction
and timing edits, selected UUID and explicit Apply. Real libobs dynamics
and graph sidechain regressions pass; all five focused cases and full
59/59 suite (44.19s), exact JUnit inventory verified. Previous 9026c97
native qualification completed 8/8 at run 46092205201, both Apple
Silicon issues corrected. New sidechain commits remain local and
uninstalled. Next: live activity/contribution, sensitivity/threshold,
visual control cables and no-existing-filter setup; not yet a
threshold-based or sample-aligned compressor sidechain.

## 2026-11-27 — Theme inheritance for sidechain and ducking

Reviewed the sidechain UI changes: standard Qt controls and OBS-native
properties, no hardcoded palette or stylesheet. Existing graph/plot
renderers derive colors from effective host widget palettes with contrast
correction. Extended actual Builder widget regression to switch custom
light/dark application palettes and host widget-specific QSS after
creating and applying a ducking graph. Checks inherited roles in the
connection labels, source picker, shortcuts and numeric editors; rendered
summary contrast; preserved source UUID, dB range, attack/release, text
and draft. Both rendered light/dark screenshots inspected. Existing
graph/plot theme and new sidechain theme regressions pass. Test-only
checkpoint; real OBS desktop theme switching (including Colorway) and
native-platform coverage remain unverified. No production changes,
installation or push.

## 2026-11-27 share external modulation subscriptions
User clarified that existing third-party duplication plugins should be
supported through compatibility adapters, rather than recreated as a
requirement. Adopt useful implementation techniques in our own plugins.
HyperDSP external inputs now coalesce identical (kind, channel, category)
subscriptions under the existing control-thread registry lock. Only the
Sound classifier consumes category; other kinds normalize it away.
Consequently same-source sidechain routes share one audio callback and
peak snapshot across effects, and identical external queries share polls.
Independent route smoothing and settings remain unchanged. Last subscriber
release still uses the existing worker detach protocol. RED identity test
failed before change; GREEN real libobs test passed three shared routes,
independent removal, rename, source removal and expiration. Build passed;
native-obs and ladspa-graph-obs passed. Full suite launched, qualification
not yet complete at this checkpoint. No measured CPU/physical-device
claim. Existing unrelated effect-builder edits retained; no installation
of mixed working-tree build and no push.

## 2026-11-27 — Native Retro Speech source

Reused Voice Synth Lab's separately held historical SAM C-port bridge;
added v1 ABI version check and optional trusted build-time library path.
Public build defaults to no reference backend, with no substitute voice.
OBS source exposes all current SAM parameters and explicit Speak/Stop/
Replay/Refresh status. Worker serializes historical renders, paces 20 ms
native-rate audio, cancels delivery by generation; no synthesis on OBS
audio callback or service/subprocess. No autoplay. Original PCM parity
verified in private bridge (16187 samples); OBS resampler initially
overshot two samples, fixed by 3 dB output headroom. Actual libobs capture
35,203 frames, zero invalid, replay/stop/recovery/concurrent sources and
deletion pass. Full 61/61 in 45.62s, exact JUnit inventory. Separate
backend-disabled build verified unavailable status and zero output.
Private historical parser still experimental/noninterruptible during
render; further audit required before unattended use. No private code
or library packaged. No install or push. Existing unrelated Builder
geometry edits left untouched.

## 2026-11-27 — Both Retro Speech and a live channel vocoder

User explicitly wants both, separately usable and composable. Added the
native channel vocoder with 4–32 log-spaced analysis/synthesis bands,
internal saw/pulse/triangle/noise carrier, frequency, noise, formant
shift, width, attack/release, sensitivity, wet and gain controls.
Prepared coefficients published through RealtimeHandoff; no processing
mutex or allocation in sample loop. Core and actual OBS registration
tests red before implementation. OBS automatically adds ASYNC to audio
filters; registration check uses audio flag bit, not exact equality.
Frequency selectivity, channel isolation, packet partition invariance,
silence decay and dry recovery passed. Actual OBS captures 48000 frames;
Retro Speech through vocoder captures 35237 frames, 21593 nonzero,
zero invalid. Full local suite 63/63, 45.53s, exact inventory verified.
Separate default build passes vocoder core and OBS plus explicit missing
SAM backend. Neither installed nor pushed. External PCM carrier,
voiced/unvoiced detection, per-band controls, graph integration,
subjective listening and dedicated profiling remain open. Unrelated
Builder edits preserved. See docs/vocoder.md.

## 2026-11-27 — Musical vocoder carrier tracking

User wants Auto-Tune-like closest musical note selection, retaining both
Retro Speech and the vocoder. Added bounded YIN-style pitch tracker,
fixed/free-follow/scale-snap carrier modes, 12 keys, 5 scales, reference
A4 415–466 Hz, correction strength and glide. No dry vocal correction.
First channel supplies shared carrier pitch, unvoiced holds last note;
roughly 60–500 Hz search with ~10 ms hop and 50–60 ms startup history.
All controls exposed through native OBS properties. Core red before
implementation; green 5760 independent scale cases, harmonic-rich
224/110/350 Hz inputs estimated 224.046/110.003/350.227 Hz, silence and
noise rejection, tested 8/44.1/48/96/192 kHz, free/partial/full correction
and packet partition invariance. Actual OBS 224 Hz input yields strong
220 Hz output instead of fixed 200 Hz harmonic. Full 63/63 in 44.75 s,
exact inventory; diagnostic-only test refinement passed focused rerun.
No install/push; unrelated Builder edits retained. Listening quality,
pitch stability, stereo analysis selection, dedicated timing/allocation
qualification and external PCM carrier remain open. See docs/vocoder.md.

## 2026-11-28 — Retro voice performance and coloration

Extended both independently usable voice tools per user request. Vocoder
has two additional independently phased carriers with +/-24 semitone
intervals, 0–1 weights, normalized sum, and vibrato 0.1–12 Hz / 0–200
cents after tuning. New controls default neutral; 10 ms ramps. Tests
measure octave/fifth components and vibrato sideband; fixed/variable
packet partitions match. Vibrato test uses 4 Hz with an integral-cycle
measurement window to avoid leakage from the main tone. Retro Speech
caches unchanged unsigned PCM and applies optional DAC truncation,
sample hold and playback volume when speaking or replaying. Explicit
1–16 repetitions and 0–5000 ms pauses, stop wakes the pause. Replay
uses current playback controls even when edited text is invalid.
Actual libobs repeat/cancel/muted replay and existing concurrent source
tests pass. Full Linux 63/63 in 45.89 s, exact inventory; separate
backend-disabled focused 3/3. No private backend distributed, no
install/push, unrelated Builder edits preserved. Harmony intervals
are chromatic relative to corrected carrier, not diatonic harmony.
Additional engines, external carrier, phoneme scripting, live note
display and measured listening/performance remain open.

## 2026-11-28 — Scale-aware harmonies and programmable speech sequences

Added optional scale-step harmony mode alongside existing fixed semitone
intervals; two independent signed steps (-14 to +14) from the nearest
scale anchor, preserving intentional base detuning. Core verification
measured C versus C-sharp harmony when changing the key for the same
carrier A; signed steps and octave crossing verified. Native OBS
controls expose both modes and both harmony settings. Retro Speech now
supports bounded phrase sequences: @voice pitch speed mouth throat and
@pause milliseconds directives, 8 phrases / 32 lines / 2048 characters,
20 seconds of cached PCM total. All cues validate before rendering;
the complete render replaces cache only on success. Actual OBS
sequence capture: 74608 frames, matching separately rendered phrases
35237 + 29771 frames and 9600 pause frames. Malformed directives and
excess duration rejected; previous cache replay passed. Full Linux
63/63 in 49.60 s, exact inventory; backend-disabled build 3/3.
Separate existing Builder edits preserved. No install or push.
Per-phoneme timing, live note display, external carrier and additional
qualified historical engines remain open.

## 2026-11-28 — Custom note masks, pitch diagnostics and rhythmic speech

Added absolute custom pitch-class mask with explicit chromatic fallback
when all notes are disabled; both snap and scale-step harmonies use it.
Versioned pitch snapshot proc reports detected, target and carrier
before vibrato; native refresh label and 250 ms stale timeout. Focused
actual OBS test passed. Retro Speech adds @tempo, @rest and @repeat,
with bounded phrase expansion, exact native-sample rests and no repeated
engine calls. Actual capture 82475 frames, dangling repeat rejected.
Full Linux 63/63 in 48.91s and backend-disabled 3/3 verified. Native
label refreshes on demand; continuous visual monitor remains open.
No installation/push. Existing Builder changes preserved.

## 2026-11-28 — Native live vocoder pitch keyboard

Previous custom-note and rhythm slice verified 63/63 and committed
23d3092. Added separate Qt-enabled nonmodal pitch keyboard with native
checkable buttons arranged by pitch class, explicit allowed marks,
detected/target/current carrier readouts and Input/Target markers.
Polls the real versioned DSP snapshot at 50 ms intervals only while
visible. Clicking a preset key seeds a custom absolute mask from the
preset, edits settings and refreshes native properties. Single window
per filter, weak lifetime, disabled/stale clearing and source removal.
Red Qt test had no open_pitch button; green actual OBS/Qt test drives
230 Hz audio, excludes A-sharp, observes 220 Hz A target, tests theme
palette inheritance, hide/reopen, disabled and source removal. Initial
235 Hz fixture correctly selected B when A-sharp disabled; corrected
fixture rather than changing nearest-note algorithm. Screenshot inspected
with explicit checked/unchecked text. Full Linux 63/63 in 51.71s,
exact inventory; DSP-only backend-disabled focused tests 3/3.
Native widget palette tested; actual desktop Colorway switching not
qualified for this window. No installation/push. Existing unrelated
Builder files preserved. External carrier, finer phoneme timing and
additional qualified historical engines remain open.

## 2026-11-28 — Adaptive vocoder consonant excitation

Optional per-channel high-frequency energy detector adds noise excitation
to internal carrier. Independent strength, threshold and attack/release;
default zero preserves earlier sound. 1.5 kHz lowpass/residual energy
split, 5 ms energy smoothing, silence gate, bounded noise interpolation.
No additional heap allocation or mutex on processing path. Spectral
heuristic, not phoneme recognition; bright pitched signals can trigger.
Core red before feature, actual OBS red missing diagnostics, green
measured synthetic vowel energy 707.456/703.162, nonperiodic consonant
energy 0.0204229/4.55464, silent right channel zero and partition
invariance. Actual OBS reports high 0.999997, vowel 1.48631e-11,
silence zero. New versioned excitation proc and live keyboard label
verified with actual Qt/OBS audio and stale/disable clearing. Full
Linux 63/63 in 52.05s, exact inventory; backend-disabled 3/3. Real
speech intelligibility and dedicated performance profiling remain
unqualified. No installation/push; unrelated Builder edits preserved.
External PCM carrier and finer speech synthesis controls remain open.

## 2026-11-28 — Self-contained computer speech runtime

User requires no external programs that users have to set up. Seven
actual eSpeak voices (Klatt 1–5, Classic, Anika Robot) now use a
package-owned source-built eSpeak NG 1.52.0 executable, compiled voice
data, source archive, licenses and build recipe. No PATH lookup or
host data fallback; Qt worker launches it privately. Native SAM ABI
retained as a separate optional experimental reference; no historical
SAM redistribution claim. Default bundled-build voice Klatt 1, not
SAM. Linux full 63/63 and staged install speech verified with PATH and
ESPEAK_DATA_PATH invalid; explicit missing runtime test with host
eSpeak present passes; default selection focused rerun passes.
Actual Windows/macOS build/package qualification remains open.
Upstream phoneme compiler has short path assumptions, addressed by
building in a short temporary directory. Historical authenticity is
the user's priority, not generic robot effects. Distinguish actual
chip emulation, reference engine, voice ROM, and creative extensions;
preserve private research separately from release distribution.

## 2026-11-28 — Native TI TMS5220 LPC synthesis

User explicitly prioritizes actual chip and voice mechanisms, with no
user-installed programs. Vendored four unmodified BSD-3-Clause
MAME-derived standalone C core files from EchoTalk at
fcfa72813902c0b0f77e9339f649c2bfd3b312b3, with provenance and notices.
No Textalker software or proprietary vocabulary ROM included.
Bounded native SPEAK EXTERNAL hex frame validation and 8 kHz PCM
renderer; cached sample rate retained across replay; real OBS audio.
Original fixture independent upstream run 4801 PCM16 samples,
FNV-1a f34a0e686d649aef; integrated result exact, libobs 28710 frames
at 48 kHz. Invalid/truncated frame rejection and cache replay passed.
Full Linux 63/63 in 59.05s; DSP-only actual LPC playback passed with
neither SAM nor eSpeak. This is reference-core parity for one synthetic
fixture, not hardware parity or original Textalker TTS. Windows/macOS
and independently recorded hardware comparison remain unqualified.
Next: historically grounded text/LPC front end, Votrax ROM-specific
emulation, IBM 704/Dandy distinction, original VOSIM/Klatt mechanisms.
Voice Synth Lab authenticity contract also updated (20afa5f).
Prior bundled TTS checkpoint 0a497d6. No installation/push.

## 2026-11-28 — TMS5220 typed speech front end

User clarified that within Retro Speech and Vocoder, prioritize actual
speech mechanisms and voices over additional creative effects; overall
HyperDSP effect development remains in scope. Native raw chip rendering
unchanged. New TMS5220 text mode reuses the bundled offline Classic
eSpeak PCM as analysis input, converts to 8 kHz with windowed sinc,
25 ms frames / 37.5 ms Hamming window, normalized correlation pitch,
stabilized Levinson-Durbin 10/4 order reflection coefficients and
nearest actual TMS5220 table codes. Native chip generates final audio,
not postprocessed eSpeak PCM. No external user setup. Nine-second
phrase input cap, decoded <10s, aggregate sequence cap 20s, native-rate
rests and replay. No copied encoder source or historical word bank.
Tests red missing encoder, green 12 voiced/8 unvoiced/4 silent frames,
200 Hz quantized period, 5201 decoded samples, actual libobs typed
speech and sequence playback; existing raw reference preserved.
Full Linux 63/63 in 63.68s, DSP-only raw/encoder tests pass and
text explicitly unavailable without bundled front end. Historical
Textalker pronunciation tables, intelligibility listening, original
Dandy 704 and other chip voice engines, Windows/macOS remain open.
No install or push; unrelated Builder edits preserved.

## 2026-11-28 — Native Kelly–Lochbaum oral tract

Added original native ten-section power-normalized waveguide,
20 kHz, nominal 17.15 cm oral length, area-dependent lossless
junctions with propagation loss and opposite-sign glottal/lip
reflections. Original illustrative areas for 17 phone tokens;
per-phone duration and Hz, continuous tract/pitch/source transitions,
glottal pulse, local frication, simple lip radiation. Score bounded
to 64 cues and 9 seconds; no text helper required, cache replacement
only after full valid render. Native OBS score mode with default
approximate HELLO, not named Dandy or IBM hardware recreation.
Uniform tube resonance verified at 500/1500/2500 Hz; 125 and 250 Hz
fundamental checks, deterministic score, silence decay, invalid input
and actual OBS capture 29242 frames, replay passed. Full Linux
63/63 in 63.85s, DSP-only actual source test passed; final diagnostic
label correction separately retested. No measured historical tract
areas, nasal/lateral branch, full consonant inventory, arbitrary text
front end or listening parity yet. Reference Smith PASP waveguide
theory and Kelly–Lochbaum chapter. No private voice assets imported.
Existing Builder edits preserved. Remote main advanced independently
with README commit d35dbde; no merge, install or push.

## 2026-11-28 — Nasal branching and consonant articulation

Seven-section nasal waveguide with three-port power-normalized
scattering at oral junction four. Zero velum aperture preserves
original oral response; interpolated coupling, separate nasal
radiation. Added M N NG, Z ZH V TH DH, P B T D K G (31 total tokens).
Stops use near-closure then up to 20 ms release toward next oral
shape and a shaped local noise burst. Original approximate geometry.
Native impulse test nasal energy 1.02947 vs mouth 0.202577 with
oral constriction, coupling difference 1.37534; closure/release,
all new phone outputs distinct, actual libobs nasal score, prior
oral resonance/pitch and replay tests pass. Linux full 63/63 in
67.01s and DSP-only actual source passed. No historical voice
identity or subjective intelligibility qualification. Next:
bundled text-to-phoneme front end driving native tract, preserving
manual scores and explicit unsupported-phoneme handling.

## 2026-11-28 — Physical tract typed-text front end

Committed prior nasal/consonant milestone afe2192. Added separate
Kelly-Lochbaum text mode; package-owned eSpeak emits only separated
phoneme symbols (-q -x --sep=_), never audio. Explicit bounded native
mapping to timed physical area scores, approximate R/ER/AO targets
(34 tokens), compound phones, stress pitch/duration and clause rests.
Unknown symbols reject rather than silently drop. Manual score mode
works without helper. Focused actual OBS Hello there 27648 and Daisy
daisy 41616 frames; mapping tests cover pangram, speed and invalid
token rejection. Linux full 63/63 in 68.63s; DSP-only tests passed.
Original illustrative area shapes and approximate pronunciation,
not IBM 704 or Dandy voice parity; listening and measured geometry
remain open. No installation or push; unrelated Builder edits preserved.

## 2026-11-28 — MRI-derived vocal tract geometry

Selectable measured-anchor profile uses three numerical area functions
(IY, AA, UW) from Story, Titze & Hoffman 1996, NCVS report 9 table 3;
recorded formant references from table 4. Fixed-length ten-section
overlap-weighted harmonic reduction preserves series inertance.
Original illustrative default and other phones unchanged. Both text
and manual scores use the selected geometry. Actual native waveguide
nine-peak mean absolute relative error 13.01% -> 10.46%; IY F1 and
AA F1 worsen, so no blanket fidelity claim. Native tests verify
geometry distinction, unchanged non-anchor phone, invalid names,
selected OBS playback. Linux full 63/63 in 69.72s and DSP-only
actual OBS test passed. Higher-resolution measured tract with
original lengths, full vowel inventory and listening comparison
remain open. MRI subject is not historical IBM 704/Dandy voice.
No install/push; unrelated Builder edits preserved.

## 2026-12-07 — Reuse converter output for mono

Clock Sync uses libsamplerate's interleaved output directly for one channel;
that is already planar. Preserve the existing prepared-state lifetime and
input sanitization rather than introducing a global buffer pool. Removed
8,704 floats (34 KiB) of mono scratch and one output copy per packet.
Multichannel path unchanged. RED missing scratch diagnostic, GREEN rebuilt
clock-sync and actual clock-obs tests; 36,000 audited callbacks across
paired mono baseline/candidate and candidate stereo structural runs, no
observed allocations/frees, errors or deadline overruns. Timing does not
establish a CPU speedup; baseline preexisting local build. Other ongoing
retro/surround edits preserved. No installation or publication.
Independent exact old/new header builds serialized 2,725,180 bytes of
frame counts, timestamps and mono samples; SHA-256 matched. Configured
suite: 85/96 passed initially, 10 missing executables and stale CLI
assertion. Rebuilt those targets and CLI; all 12 selected rerun cases
(including catalog fixture dependency) passed, covering all 96 across
both runs. Not a fresh rebuild of all test executables. Logs
/tmp/hyperdsp-clock-mono-{full,missing-build,missing-ctest,paired,stereo,focused}.log.

## 2026-12-07 — Plugin discovery failure versus empty inventory

Element scanner review exposed the distinction between a failed scan and a valid empty result. HyperDSP now rejects probe launch errors, missing explicit CLI roots, entirely inaccessible nonempty LADSPA_PATH, and all-failed probe runs before atomic catalog replacement. Mixed results publish successful descriptors only and record failed libraries; do not persistently blacklist plugins based on scanner infrastructure failures. The real SDK amplifier and invalid-probe/library regression cases in `tests/verify-catalog-discovery.py` verify catalog preservation and valid empty scans.

## 2026-12-13 — Sample preparation and exact-period qualification

Native DSPark intrinsic headers conflict with OBS SIMDe when
combined in the same translation unit. Keep the adapter separate
without rewriting vendored headers or globally changing CPU targets.

An exact musical loop must compensate for its crossfade overlap.
At a fixed endpoint, use a comparison window that fits the overlap
so seam evaluation uses the intended repeating lag.

A tempo candidate can have a high score without reliable rhythmic
intervals. Require the implemented evidence gates before suggesting
a tempo.

For sample-performance changes, verify actual captured PCM and
the appropriate persistence/native interaction boundary.
Preview, procedure acceptance and build success are not equivalent
to successful playback.

Retain exact snapshot identity in regression receipts. A failed
full run followed by an isolated passing test is not one clean
full-suite run. Do not infer the cause of intermittent failures
from scheduling conditions alone.

Reference: [DSPark integration](../docs/dspark-integration.md)
and [CI qualification](../docs/ci.md).

## 2026-12-29 — Native elastic graph transitions (isolated implementation)

A variable delay cannot simultaneously promise arbitrary-signal transparency,
zero permanent added latency, and a fixed completion deadline. Keep fixed
budget/default transitions unchanged; opt in to a separately bounded path.
The hardened native implementation prewarms both graph outputs and their
delay history, aligns only declared latency, and evaluates delay taps across
all channels (mono cancellation is not silence). Stationary smooth splices
are preferred, short remainders use at most 0.002 samples/sample slew, and
a diagnostic flags an unmatched deadline splice. The old graph stops
processing at fade completion, with deferred ownership release after
settlement. Pending structural recalls reject rather than rebase an
in-progress mixed output; explicit zero crossfade remains immediate
replacement. The Graph monitor suppresses target-only analysis in transit.

The original gap-bridge checkout had a separately evolving uncommitted
elastic prototype. This implementation was isolated from main at 3ccab03;
do not conflate the two implementations or overwrite the other worktree.
No deployment, install, remote push, or host-global timestamp changes.
See [the user-facing contract and repro commands](../docs/effect-graph.md).

Local Release build passed; 138/138 configured Linux CTests passed in a
single run (160.68 seconds), including actual graph-obs and ladspa-graph-obs
admission/retention, both latency directions, pending rejection, and noise
deadline diagnostic. The earlier 30-second LADSPA fixture timeout was from
additional real-time-paced PCM; the test now has a 40-second wall-clock
allowance and ran in 30.40 seconds without changing audio assertions.
Standalone ASan/UBSan core passed, 54 allocation/free probes (1/2/8 channels,
8/48/192 kHz, DC/tone/noise, both directions) counted zero C++ allocation or
free calls while processing. Eight generated speech placements had no forced
splice, no nonfinite output, and exact settled identity-path output (72.69–
928.96 ms transition including warm+fade). On 440 Hz 1024-sample changes
with a one-second adjustment allowance, observed periods were 108–110
samples, minimum window RMS 0.282261, no forced splice. Measured isolated
256-frame search overhead at 192 kHz/8 channels was up to 345 microseconds
in this local bench; this is not a full graph CPU-deadline guarantee.
