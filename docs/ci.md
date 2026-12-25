# CI qualification

The [workflow](../.github/workflows/ci.yml) pins shared obs-plugin-ci
revision `0745c676928b1d0a049d76f57735d6e07f4a56b3` for SDK provisioning,
builds, CTest and archive tooling.
Full profile: OBS 32.2.0 and 33.0.3 on Linux x86-64, Windows x64, macOS Intel and macOS Apple Silicon.
The [caller](../.github/scripts/ci-native.py) requires the
[exact test inventory](../tests/ci-test-inventory.txt); the JUnit gate rejects
missing, extra, skipped or failed tests. The caller derives the required
inventory from tests/ci-test-inventory.txt and its target-specific rules.
The shared preflight verifies exact configured test names before
compilation; execution and the independent JUnit gate verify the
required results. The common inventory contains 120 cases, including formula-curve,
properties-refresh-obs and sidechain-ring. Linux requires 131 and macOS requires 121;
Windows requires 120. The workflow minimum of 108 is a floor; the exact
platform inventory is authoritative. The configured local 135-case build
includes four additional external-runtime tests (Csound/Faust core and
OBS). Do not infer hosted-platform coverage from a local CTest count. Qt Builder, Clock Sync and the
LADSPA amplifier fixture are required. The package checks cover the
staged native module and installed scanner/CLI, bundled speech renderer
and data, graph presets and exact license/provenance notices, including
DSPark, NNComp and tinyexpr. Extra or missing archive entries fail closed;
notice bytes must match their source. Linux exercises the
extracted archive; Windows checks SDK DLL staging and loads the module
in a fresh process. Source is exported from HEAD without agent guidance and workspace continuity files; the manifest verifies the binary archive payload.

## Current qualification

### Native script-guard portability (2026-12-24)

[Run 51711260426](https://github.com/myrqyry/hyperdsp/actions/runs/51711260426)
at d7f8f68 passed all 119 other Windows tests but failed graph-core on both
OBS versions. The fixture used a POSIX root-only path for its missing-file
assertions; on Windows the production guard correctly rejects that path
as non-absolute before checking file existence. The native temp-directory
fixture tests missing absolute paths and relative-path rejection separately
for both Faust and Csound. The unchanged 256 KiB limit and trusted-script
guard continue to be exercised. Isolated Linux graph-core passed including
both native missing-path checks; a hosted Windows rerun remains necessary.

Intel macOS logs also show repeated severe timestamp gaps across Chip,
Pad, Composer and Keyboard. The new Chip OBS diagnostic reports each
engine independently, retains every capture and RMS assertion, and records
captured frame counts through Panic settling and maximum timestamp gaps.
The general pacing failure remains unqualified. ARM runner cancellations
without executed steps are separate from test failures.

An independent exact-source test reproduced an explicit Panic defect:
Game Boy and all four SID modes emitted reset/DC transients even with no
held voices (peak 10ms RMS up to .25037); 10/72 chip/mono-poly cases
exceeded .001. Explicit Panic now silences output until a positive-velocity
note-on while continuing the hardware and resampler clocks. A complete
chip-instrument test passes all 72 modes. A separate numerical A/B found
identical resumed, immediate-retrigger and ordinary release waveform
hashes for every case. The change does not extend to an ordinary key-off,
change the long-stall policy, or establish a macOS pacing fix.

### Hosted matrix repair (2026-12-19)

[Run 50498722632](https://github.com/myrqyry/hyperdsp/actions/runs/50498722632)
at e34b715 passed Linux x86-64 / OBS 32.2.0. Linux / OBS 33.0.3 failed
Surround; Windows produced two discovery timeouts and two Builder failures;
the macOS legs had source/playback and Opus failures, with an additional
LADSPA contention failure on macOS Apple Silicon / OBS 33.0.3.

- GCC 15.2, Release, x86-64-v3 reproduced the exact 184 Surround
  sample mismatches (max error 5.96046447754e-08). The isolated render
  kernel with contraction disabled passed the unchanged exact comparison
  and all three native routed OBS cases.
- A forced 45 ms delay in the real Sound Pad output callback truncated
  a looping voice before the pacing fix. Short stalls now re-anchor
  Sound Pad, MIDI Instrument and Composer without stopping active audio;
  a forced 140 ms delay still cuts the Sound Pad voice. The local
  native Composer, Keyboard, Bass and Chip tests passed.
- Opus synthetic producers retain the nominal per-block cadence instead
  of compressing the next interval after a scheduler delay. The
  deliberate overrun and exact PCM comparison still run. All nine
  local Opus tests passed, including strict missed/dropped checks.
- Windows discovery children inherit non-interactive error handling.
  Builder fixtures construct nested JSON arrays explicitly and use a
  truly absolute native test path. The discovery and Builder tests pass
  locally on Linux; the Windows-specific branches need hosted verification.

- The throttled LADSPA replacement fixture reached 360,000 of 480,000
  samples with zero PCM errors before the old batch deadline. A local
  150 ms writer-throttle stress case reproduced the early stop. The
  replacement fixture allows a slow batch only while the writer makes
  progress, retains hard progress and total deadlines, and still requires
  all updates and all 480,000 matching samples. The same stress case passed.

The focused local Linux OBS 32.2.0 run passed 25/25 configured cases.
No new hosted run, publication, or live OBS install is implied by this
checkpoint.

### Hosted inventory and package checkpoint (2026-12-15)

[Run 49479552965](https://github.com/myrqyry/hyperdsp/actions/runs/49479552965)
at 0b0cd08 reached exact configured-test inventory preflight on all eight
native targets. No platform completed the entire pipeline.

| Target | OBS 32.2.0 | OBS 33.0.3 |
| --- | --- | --- |
| Linux x86-64 | 130/130 tests; archive inventory failed | 129/130; surround partition test failed |
| Windows x64 | 115/119; two timeouts, two failures | 115/119; same four tests |
| macOS Intel | 111/120; nine unsuccessful tests | 111/120; same nine tests |
| macOS Apple Silicon | 111/120; nine unsuccessful tests | 111/120; same nine tests |

The Linux 33 surround report records 184 partition mismatches with
maximum absolute error 5.96046447754e-08; the exact equality contract
remains unchanged. Windows failures involve clap-discovery and
catalog-discovery timeouts, builder-storage and effect-builder. The
macOS failures involve sound-pad-obs, opus-async, opus-bwe-async,
opus-async-obs, opus-dred-obs, composer-obs, instrument-keyboard,
bass-obs and chip-obs. These logs do not establish their root causes.

The Linux archive inventory omission is reproduced on a real local
CMake stage. The archive gate requires the six DSPark/NNComp/tinyexpr
license and provenance files, and the native non-Linux staging gate
requires the NNComp/tinyexpr files in addition to DSPark. The local
452-file legacy package passes the corrected exact inventory,
byte comparisons, native speech and catalog fixtures, installed
scanner/CLI, CLAP/LV2 tools and 28 graph presets. Missing and altered
tinyexpr notice archives are rejected. The audition helper passed its
fixture; no accessible audio output backend was available.

The local Linux Release build at 0b0cd08 passes the eight focused
formula, property refresh, surround, Opus async/BWE, Composer, graph
preset and instrument keyboard tests (34.56 seconds). Exact inventory
declaration and report-gate tests pass. A full fresh 134-case run
was not performed at this checkpoint. Hosted requalification and the
other failures remain separate work; no tests removed or tolerances
relaxed. No live installation or release.

### Sample-performance qualification (2026-12-13)

Installed and published snapshot: 027a3f6.

- Configured Linux serial CTest: 133/133 passed, 399.69 seconds.
- Isolated native OBS/Timeline: 32/32 checks passed.
- Verified exact two-beat playback at 120 BPM: 48000 frames
  at 48 kHz, with identical corresponding repeated samples.
- Staged package inventory: 436 files verified after installation.

Composer continuation: 6bc64b8.

- Isolated build and focused regression: 12/12 passed.
- Includes native sampler editing, serialization, sequenced
  audio, offline export parity and Sound Pad regressions.
- Full new-build regression and installed-package qualification
  remain pending.

Earlier intermittent failures in CLAP MIDI, neural admission and
Retro Space teardown passed isolated reruns. Those reruns do not
retroactively make the original full-suite runs clean, and their
root causes remain unestablished.

These are snapshot-specific local Linux results, not new hosted
matrix, physical controller or musical listening qualification.
See [sample preparation](dspark-integration.md).

### Cold-start UX checkpoint (2026-12-10)

Linux Release build at `f5d3d5c`: **119/119 configured CTest cases passed** (100.05 seconds). The optional isolated native OBS frontend probe (`tests/verify-cold-start-frontend.sh build/hyperdsp.so`) passed all ten checks with zero reported OBS memory leaks, including actual Graph filter button dispatch, exact UUID selection, unchanged live graph, Bass Finger default, and CLAP scan-driven dropdown population without implicit selection. The probe uses a disposable profile, virtual display and fixture CLAP library. These are local Linux results, not a new hosted-matrix qualification or physical listening test; optional external runtimes not configured in this build remain unqualified.


The expanded inventory has a [local Linux Release checkpoint](sound-interop.md#mainline-reconciliation-and-installed-acceptance-2026-12-06): 84/84 at `7b794b9` with concurrent working-tree changes included. That checkpoint does not qualify the expanded inventory on the hosted matrix. The earlier eight-target pass at `9026c97` (59 cases per target) is recorded under [post-merge repeatability corrections](#post-merge-repeatability-corrections). CI artifacts may expire; use the package for your OBS version and architecture. The isolated audition panel does not provide native Windows or macOS device playback.

## PR #2 qualification checkpoint

PR #2 merged at 5a09e5c. The exact final PR head 2b7dafe passed [run 46088111680](https://github.com/myrqyry/hyperdsp/actions/runs/46088111680), following the all-green [run 46084707743](https://github.com/myrqyry/hyperdsp/actions/runs/46084707743) at c6fea47.

| Target | OBS 32.2.0 | OBS 33.0.3 |
| --- | --- | --- |
| Linux x86-64 | 59/59, package passed | 59/59, package passed |
| Windows x64 | 59/59, package passed | 59/59, package passed |
| macOS Intel | 59/59, package passed | 59/59, package passed |
| macOS Apple Silicon | 59/59, package passed | 59/59, package passed |

All eight passing PR legs retain the Builder, Clock Sync, native LADSPA fixture, package checks and installed helper tests. Windows stages CMake-selected SDK runtime DLLs only in the build tree, checks their digests and performs a fresh DLL load preflight before CTest. The Windows stack-limited native-filter test uses heap-owned engines; no production processing was changed. Missing and empty runtime manifests have distinct diagnostics. Native packages do not duplicate host SDK DLLs. Native Windows/macOS audible audition is still unimplemented. These tests qualify the specified SDKs and package/runtime fixtures, not physical device playback, arbitrary third-party effects, desktop interaction or universal hard real-time performance.

Post-merge [main run 46089690710](https://github.com/myrqyry/hyperdsp/actions/runs/46089690710) exposed two Apple Silicon failures after the green PR: OBS 32 Color fallback RMS 0.321089 versus dry 0.282843, and OBS 33 LADSPA contention fixture with zero sample mismatches but zero property reads (14 settings updates). Both reached 58/59. This is a repeatability issue to investigate, not proof of a new DSP regression or a reason to weaken assertions. The PR qualification table above is for the exact tested PR head, not a claim that every subsequent run passes.

Merged main was rebuilt locally against OBS 32.2.0: all 59 required cases passed in 38.81 seconds, with exact JUnit inventory verification. The staged 20-file legacy package passed dynamic library resolution, actual libobs catalog, installed scanner/CLI and isolated mixed-output capture (187 blocks, 191488 sample frames per track, zero errors/missing/invalid). Installed package content matched staging byte-for-byte and the installed-module catalog smoke test passed in an isolated configuration. Existing desktop OBS was not restarted; the live session and physical audio remain separate qualification.

## Historical qualification log

The following entries record earlier checkpoints and their then-current blockers. Later successful runs supersede earlier pending status; test counts and observations are retained for provenance.

Local qualification: fresh Release build against coherent installed OBS
32.2.0 SDK, 54/54 CTests passed in isolated Xvfb/home, 156.27 seconds.
Both package layouts independently extracted and verified, including
actual libobs LADSPA catalog callback, SDK amp.so scanner and installed
effect-library CLI. Before the scanner fix the real modern layout failed
CATALOG_OBS_PASS; after the fix both layouts passed. Each binary archive
has 17 regular files. Modern layout tested using the OBS32 binary, not
proof of OBS33 ABI/runtime support. Native hosted SDK qualification
remains pending. Windows/macOS need a real portability pass for POSIX
dynamic loading, scanner process lifecycle and dependencies; no nominal
matrix coverage by disabling features. No visibility changes are performed by qualification.

## Host portability checkpoint

The loader and discovery tools now share a native library boundary:
POSIX dlopen and Windows LoadLibraryExW with UTF-8 path conversion,
absolute library paths, and platform-specific discovery extensions.
The scanner owns a process group on POSIX and a kill-on-close job on
Windows. macOS bundle-relative Resources/tools discovery is supported
in the scanner. Two named regressions cover native discovery and
scanner start, result, cancellation and restart. Linux focused tests
passed; the new Windows branch has not been compiled or executed and
macOS has not been tested. Native dependency provisioning, an amplifier
fixture for each target, CMake module/bundle layout, native audio
audition, and native SDK qualification remain open. Linux CI remains
the only enabled profile. HyperDSP run 45917243129 was budget-blocked
before compilation. No change to repo visibility or billing.

Both extracted 17-file Linux packages passed real LADSPA scanner and
CLI checks. Full Linux regression subsequently passed all 56 named tests,
with zero failures or skips. Both layouts used the OBS32.2.0 binary;
this is not OBS33 ABI qualification.

## Hosted OBS 33 regression (run 45919855507)

OBS 32.2 passed 54/54; OBS 33.0.3 compiled and passed 52/54, with failures
in the Effect Builder canvas and Spectral partition test. The Builder's
custom cable press selected the cable, but its unmatched Qt base-class
release could clear that selection. Paired event handling now preserves
selection through release. The widget test chooses an exposed point on
the intended wire, verifies actual selection and disconnect/reconnect,
and exercises last-input rejection instead of relying on an unchanged
JSON result when no cable was selected.

The exact Spectral failure reproduced locally with GCC 15.2.0 at
`-O3 -DNDEBUG -march=x86-64-v3`: Smear 44.1 kHz, first mismatch sample 1254,
maximum absolute difference 6.23614e-6 (limit 1e-6). GCC15 baseline passed;
contract-off, vectorization-off and no-inline experiments isolated a
compiler-specialization/contraction difference. Keeping the FFT-hop body
out of line restores identical block/scalar results, with no changes to
algorithm, tolerance, FFT size or global optimization options. GCC15
baseline/v3/native and GCC13/Clang18 native builds now report zero partition
and latency-alignment error. The same native test logs the first mismatch
and maxima if a future compiler regresses. Hosted OBS33 rerun is required
for confirmation; this is not a new hardware or listening benchmark.

## Native matrix pilot

The hosted Linux rerun at bcbb632 (run 45942590209) passed both OBS
32.2.0 and OBS 33.0.3 with the complete 56-test inventory. The native
Windows x64, macOS Intel, and macOS arm64 caller now uses shared CI
engine e9eb704 and the pinned native libobs/frontend imported targets.
The existing Linux recipe and artifact policy remain unchanged.

Native dependency source archives are SHA-256 pinned in
`.github/scripts/ci-native.py`: Jansson 2.14.1 (MIT), libsamplerate
0.2.2 (BSD), LADSPA SDK 1.17 (LGPL API header). The first two are built
statically and notices are staged. No unrelated plugin runtime libraries
are copied. The native fixture is a test-only amplifier implementing the
SDK example port contract, built for the target architecture and excluded
from the package. All 56 HyperDSP cases are required on each native leg;
no dependency self-tests or skipped required project cases are permitted.
The native hook also tests the staged module's catalog callback and actual
installed probe/scanner/CLI, verifies notice and preset hashes, checks the
package inventory and creates the correct Windows layout or macOS bundle.
The SDK and runtime test paths are isolated. Python 3 remains a required
external scanner dependency. The standalone CLI requires the matching OBS
runtime to be discoverable by the system loader.

Manual portable dependency build: unpack the three pinned source archives
into a user-owned directory with their original top-level directory names,
then configure with `-DHYPERDSP_PORTABLE_DEPS=ON`,
`-DHYPERDSP_DEPS_ROOT=/path/to/deps`, `-DHYPERDSP_NATIVE_FIXTURE=ON`,
`-DHYPERDSP_REQUIRE_BUILDER=ON`, `-DBUILD_TESTING=ON`.
On Windows/macOS also use `-DHYPERDSP_NATIVE_SDK=ON` and configure the
matching OBS libobs/frontend and Qt6 SDK locations through CMake.
Native qualification requires actual hosted results, not just CMake
configuration. A/B isolated audition rendering is retained; audible output
selection/playback on Windows and macOS is still unimplemented (Linux
PulseAudio/PipeWire tools remain unchanged). No native audio device or
physical listening claims are made by the CI suite.

Local portable source-dependency qualification: all 56 project cases in
the first run passed (13 dependency self-tests were inadvertently registered
but not built; corrected the CMake cache scope and independently verified
the exact 56-name registration). Native imported SDK configuration also
registered exactly 56 cases against the local OBS SDK. The 20-file staged
Linux package passed actual libobs catalog callback, probe/scan, CLI and
Unicode-path discovery. The first staged CLI run exposed a missing return
when extracting the common entry point; explicit return and rerun passed.
These are same-host Linux results, not Windows/macOS runtime confirmation.


## Reconciled real-time optimization qualification (2026-11-27)

The previous full matrix (run 45960030248) passed both Linux legs but all
six Windows/macOS legs stopped at dependency configuration: CMake 4 removed
compatibility with the old Jansson minimum policy version. Reproduced on
Linux with CMake 4.2.3; after addressing Jansson, the same issue surfaced in
libsamplerate. Both pinned dependencies now use a dependency-scoped policy
floor of 3.5 on CMake 4+, preserving a caller's higher floor. Archive
versions and hashes remain unchanged. No test or feature is disabled.

Reconciled the real-time optimization branch with main, including the local
Builder theme checkpoint 0e740cf. A fresh Linux Release build using
CMake 4.2.3, the pinned source dependencies and the native amplifier fixture
registered exactly 59 tests; 59/59 passed (51.91 s), and the JUnit inventory
gate accepted all 59. The staged 20-file package passed the real libobs
catalog, installed scanner, CLI and isolated three-track mixed-output
tests (187 contiguous blocks, zero errors). GCC 15.2 x86-64-v3 FFT and
spectral tests passed with zero packet-partition error.

Both hosted Linux and native callers require all 59 cases. Hosted
qualification of the reconciled commit is still required before claiming
Windows/macOS support; a local CMake 4 result does not substitute for it.


## Native Qt SDK test-driver correction (2026-11-27)

Both Linux legs passed for 9700cec (workflow dispatch 46065496698 and
PR #2 run 46065660442). The six native dispatch logs now fail at
`Required Qt Test unavailable`, after getting past the dependency policy
failure. Local configuration with Qt6Test discovery disabled reproduced
the error. Replaced only the test driver with a small Qt Widgets event
helper that delivers real press/move/release and key events and pumps
the event loop. Every existing Builder and filter-analysis assertion and
interaction is retained; the three widget cases remain mandatory whenever
the required Builder is enabled. No separate Qt runtime, production
behavior change or reduced inventory. The three affected cases passed
locally without QtTest, with the full 59-case portable-dependency suite
used as the regression gate.

## First native test execution (2026-11-27)

PR #2 run 46069144154 at 10801c4: Linux 2/2 passed; all four
macOS targets compiled and reached all 59 CTests (50–52 passed per
target). Windows stopped at MSVC C2375 in the test-only LADSPA
amplifier (SDK declaration versus dllexport redeclaration).
Export the existing C-linkage symbol through a Windows .def file
instead; a small x86-64 Windows-target Clang/LLD PE/COFF link test
using the pinned SDK declaration confirmed the exact ladspa_descriptor
export. This is not a full Windows build.

macOS timeouts affected long paced OBS integration tests; logs show
source timestamp drift, and graph-recovery took 20.88 s versus roughly
four seconds locally. Use absolute steady-clock packet deadlines in
the eleven paced source fixtures instead of accumulating sleep_for
overshoot. No packet counts, signal checks, or timeout limits changed.
The native timeout cause is not proven until the rerun. Filter-analysis
also intermittently failed numeric/region edit assertions; use the
C locale for numeric input and print entered text, focus, committed
frequency and band settings. The widget test driver now has per-test
instance gesture state, explicit event modifiers, numeric ASCII key
mapping, and a precise timer/event-loop wait. Review suggestions
addressed without changing production code or removing assertions.

Local CMake 4.2.3 portable-dependency build: 59/59 tests passed
(38.59 s), exact JUnit inventory verified. Native CI must still
confirm the fixes; this does not establish full Windows/macOS support.

## Windows-only remaining qualification (2026-11-27)

Run 46081948114 at 4788bdd passed both Linux and all four macOS
legs, including package verification. Both Windows targets compiled
and ran CTest (35/59 passed each). 23 tests failed to load the plugin
with Windows error 126; the Builder test, which links the frontend
and Widgets directly, passed. This points to dependency discovery in
the dynamically loaded test process, not a reported DSP mismatch.
Stage CMake-selected runtime DLLs beside the Windows build-tree test
executables, verify their digests against the SDK, and perform a
fresh-process DLL load preflight. Do not include these copies in the
installed plugin package. The missing dependency itself has not yet
been identified; native rerun must confirm the correction.

The other Windows failure was the standalone native-filter test.
Reproduced on Linux with a 1 MiB stack limit (exit 139): nested
NativeFilter instances contain more than 1 MiB of comb delay storage.
Allocate the test engines on the heap, as the production adapter
already does. The same limited-stack test now passes, preserving all
numerical and reset assertions. Full local portable dependency
regression: 59/59 passed in 38.80 seconds, exact JUnit inventory
verified. Windows-specific DLL staging and load preflight await CI.

## Post-merge repeatability corrections

Main run 46089690710 finished with six platform legs passing and two
Apple Silicon failures. Color measured fallback before the external
snapshot's documented 500 ms validity window elapsed; LADSPA's unpaced
history fixture completed only 14 updates, before its first property
read at update 16. These conditions were reproduced with the production
module on Linux: a 350 ms delayed Sound read caused fallback RMS
0.586232 (expected 0.282843), and 25 ms spacing of LADSPA structural
updates caused one update and no property reads despite zero waveform
errors over 480000 samples.

The Color fixture retains the delayed producer and advances paced
audio through expiry and ramp settling before its unchanged capture
window. Shared history and latency fixtures require bounded control
progress between source segments, including an entire property-read
interval before the final quarter when metadata checks are enabled.
The writer remains active during audio submission; waits occur only
in the test driver, never inside an audio callback. The LADSPA
replacement fixture retains its deliberate writer throttle. No
production DSP, sample counts, tolerances, CTest timeout or inventory
changed. Focused Linux rerun: Color fallback 0.282843; LADSPA 25
structural edits, one metadata read, zero errors. Full Linux suite
59/59 in 39.16 seconds, exact JUnit inventory verified. Native rerun
is needed to establish repeatability on the previously failing host.

Native follow-up: [run 46092205201](https://github.com/myrqyry/hyperdsp/actions/runs/46092205201) passed all eight platform/OBS combinations at commit 9026c97, including both previously failing Apple Silicon jobs. This qualifies the fixture corrections, not subsequent local sidechain development.

## Release candidates

The shared **Audit release candidate** action rechecks exact successful CI artifacts with read-only permissions. **Prepare release draft** creates a draft pre-release only after explicit redistribution review of the selected build and its dependencies. Neither action automatically publishes a release.


## Property refresh reentrancy qualification (2026-12-14)

The previous installed binary synchronously emitted one
`update_properties` notification per tested invalid configuration in
Convolution, Csound, Faust and Graph. In isolated actual OBS 32, an invalid
Graph JSON edit on that binary exited with SIGSEGV; the kernel reported the
same Qt6Core offset (0x183afa) as the earlier Neural Audio dropdown crash.
The replacement routes those notifications through one module-owned
non-realtime worker, coalescing queued weak source references with a bounded
256-entry pending list, skipping removed sources and joining on unload.
The worker never holds its queue lock during notification. It does not
change DSP or saved settings. A saturated queue or unavailable worker can
delay status visibility until the next refresh/reopen.

RED/GREEN real libobs test: all four cases changed from one inline
notification to zero inline and one off-thread notification, with status
properties preserved. Seven focused tests passed. Isolated real OBS
frontend: three neural presets plus invalid Graph edit and valid recovery
passed, including visible status/error changes. Full configured Linux
CTest suite: 134/134 passed. No other OS/frontend qualification implied.

Related audit: catalog, instrument and speech completion notifications
originate from workers. Separate analysis/keyboard/pitch windows issue
refreshes outside the native property-edit stack. The OBS 32 frontend
can synchronously reload on its own UI thread; the OBS UI-task API with
AutoConnection is not inherently deferred. Host-level defensive queuing
in both source and filter dialogs remains a separate integration task.


## Factory preset expansion qualification (2026-12-14)

Preserved all 12 previous bundled graph files byte-for-byte and appended ten
new graphs, three Bass Finger programs and six chip-family register recipes.
Factory bank indices within the previous ranges are unchanged. New graphs
use the existing native graph loader and full-wet sample-peak limiters
consistent with the prior shipped library. Neural Warmth Parallel requires
48 kHz; Mastering Glue Bus and Spectral Shimmer Freeze require stereo.

Inventory regression was red on the previous build (missing ten graphs,
three bass programs, six chip recipes). The expanded native graph fixture
passed all 22 graphs, with actual preparation, audition, macro endpoint
renders, reactive controls, audio capture and production OBS apply. The
mastering width probe uses unequal stereo channels and its ceiling probe
uses a sufficiently loud signal. All nine bass programs rendered at four
rates; chip core rendered 441 chip/program combinations with distinct
audible sample output. The native OBS source selector/capture tests passed.
Full rebuild and Linux CTest: 134/134 passed. CMake staged package contained
all 22 graphs, original twelve identical to the installed library. Local
installation added only the ten new graph files and atomically replaced the
module, preserving a rollback binary. The installed binary and installed
graph directory passed the same production graph fixture (22/22).
No physical listening or Windows/macOS runtime qualification is claimed.


## Modern electronic Chip Lab collection (2026-12-14)

13 appended register recipes preserve all 140 existing entries at their
original indices. The chip fixture renders 505 chip/program combinations
with constructor/MIDI equivalence and duplicate rejection. SID filter
inheritance initially failed with a zero difference from explicit bypass;
24 recipe probes across four SID models now pass with matching explicit
settings and measurable differences from bypass. The shared physical filter
uses the last started note's recipe, with explicit overrides taking precedence.
Full configured Linux rebuild and focused CTest: 9/9, including native OBS
capture of five new programs, chip mono, Composer, shape, keyboard, and graph
presets. No new full-suite, live installation, or physical listening result.


## Pocket Textures native wavetable collection (2026-12-14)

Four quantized 32-sample recipes, 16 added chip/program combinations,
521 total. Full configured Linux rebuild and focused 9/9 CTest passed.
Native renders compare factory selection to explicit copied wave
sample-for-sample; flat and explicit shape overrides are measured.
Four real OBS source captures and Qt wave editor selection passed.
Composer respects the Game Boy single wave channel. Existing recipe
indices retained; Namco 163 unchanged. No live install or full-suite rerun.


## Local FM patch banks (2026-12-14)

Native synthetic OPM/TFI/VGI tests cover physical operator order, native
detune encoding, malformed input, unsupported fields and render equivalence.
Actual OBS Qt keyboard test loads a two-patch bank, filters, stages, applies,
captures audio, rejects a broken file and resets factory overrides.
Full Linux suite passed 134/134; final compatibility-only parser adjustment
for wider ignored slot-mask metadata and empty-bank diagnostics passed
rebuild and both affected tests. The external reference archive test parsed
all 1,288 nonempty OPM banks (6,909 entries), rejected 26 header-only files,
and rendered 23 selected OPM patches and one external TFI patch.
No external data bundled, live installation or cross-platform qualification.


## Expanded native music library and scene keyboard (2026-12-14)

- Six appended graph presets raise the inventory to 28; the native
  preparation/render/macro/OBS regression passed all 28. Staged graph
  files matched the source assets.
- Persistent patch library: the external X68000 OPM collection yielded
  6,909 entries across 1,288 nonempty banks, 3,768 distinct supported
  register recipes and all 6,909 origins retained. Reimport added zero
  recipes or aliases and preserved favorites. Corrupt-index updates
  failed closed. Native keyboard fixture and focused 9/9 matrix passed.
- VGM/VGZ: original synthetic OPN2 and OPM fixtures verified framed
  PCM skipping, register extraction, native render, gzip equivalence,
  malformed input and wrong-chip rejection. Real OBS loader, staged
  Apply and persistent library path passed. Focused 9/9 matrix passed.
- At `0142eaa`, the staged package was installed in the existing
  Linux user plugin directory using atomic file replacement and a
  rollback binary. Installed package identity and real OBS fixture
  verified: idle white/black and highlighted-key OpenGL pixels,
  note audio RMS 0.0279607, focus-release RMS 6.84828e-6, VGM import
  and library persistence. No scenes or running OBS process changed.
  For the optional graphics fixture, run:

      xvfb-run -a env QT_QPA_PLATFORM=offscreen \
          HYPERDSP_TEST_KEYBOARD_GRAPHICS=/path/to/libobs-opengl.so \
          build/verify-instrument-keyboard /path/to/hyperdsp.so /path/to/data

These results do not qualify real commercial VGM corpora, physical
controllers, listening quality or Windows/macOS runtime packaging.

### Pre-publication regression at 0142eaa

Full configured Linux build passed. Parallel CTest completed 133/134
in 141.65 seconds: composer-obs alone failed at sampler waveform/trim/
draft checks, with subsequent dependent checks also false. An immediate
isolated composer-obs rerun passed (1/1, 10.59 seconds). The failure
was not reproduced in isolation; its cause remains unknown. Do not
treat the first run as a clean full-suite pass. All other tests,
including instrument-keyboard and chip-instrument, passed. No tests
were disabled or changed to obtain the rerun result.
