## 2026-12-30 — Elastic transition production qualification

On the current vibe/gap branch above ffb127e, reproduced native graph
admission regression (unequal native latency accepted without opt-in)
and deterministic DSP phase defects (the old/new graphs received
already-processed frames twice; cold candidate produced zero amplitude).
Preserve the AMDF implementation and restore the separately qualified
experimental opt-in contract: default off, known native latencies at
most 16384 samples, nonzero crossfade/no fixed budget. Both paths advance
once on original input; warm the candidate, commit phase changes at
chunk boundaries and clear stale history for a fresh transaction.
Suppress target-only monitor telemetry while elastic is pending and
report unlocked splices in status. No guarantee of perfect sync or
click-free playback on arbitrary material.

RED reproduced rising/falling duplicate processing; GREEN all elastic
tests, including exact original-input callback sequence, no dropout,
rapid retrigger and full 16384-sample delay boundary. Focused CTest
10/10 including real libobs graph and LADSPA graph: default rejection
retains 0.0710469 RMS, elastic high/low settle 0.282843 / 0.0710469,
busy admission rejection, unlocked-splice diagnostic, unknown-latency
rejection. Package stage and installation are separate gates. Live OBS
was running during qualification; do not overwrite a mapped library.
No sibling branch merge or push.

---

## Current branch state — `vibe/gap-bridge-0bafc0` (verified 2026-12-28)

Outcome: Gap-aware modulation bridging is committed on this branch and awaiting integration with `main`.
Why it matters: The modulation matrix now has a dedicated gap-bridging primitive; future modulation work must build on it rather than re-deriving gap handling.
Current state:
- **Branch context:** `6615216 Add gap-aware modulation bridging` (2026-12-27) — `src/framework/dsp/gap_bridge.hpp` (74 lines) + `tests/verify-modulation-matrix.cpp` (69 lines). HEAD also contains `fe2fb70 Meristem: record current gap-bridge branch state in ACTIVE_WORK.md`; this branch is 2 ahead / 1 behind `origin/main` (`3ccab03 Update hosted HyperDSP qualification boundary`); merge-base `5fda0e0`. It is pushed to `origin/vibe/gap-bridge-0bafc0`.
- **Current working tree:** clean except `docs/screenshots/` (4 PNG docs: effect builder dock, dynamics filter properties, obs main with effect builder, graph filter properties), now tracked by git. No staged or unstaged changes.
- **Verification state:** Not independently re-run against this tree during the 2026-12-28 Meristem repair; see the committed test above. Structural substrate checks pass (doctor `ready`).
Locked decisions: None new; see `.meristem/DECISIONS.md`.
Constraints / do-not-regress: Screenshots in `docs/screenshots/` are tracked documentation assets (Mat confirmed 2026-12-28); do not merge this branch into `main` without reconciling the 1-behind `origin/main` commit.
Current objective: Reconcile `vibe/gap-bridge-0bafc0` with `origin/main`.
Open uncertainty: Whether `gap_bridge.hpp` has further callers/tests beyond the modulation-matrix verification.

---

## Hosted failures repair follow-up (2026-12-19)

The Linux GCC 15.2 Surround failure and short native playback stall
were reproduced and repaired. The exact Surround test, sustained audio
and long-stall policy remain verified; Opus fixture pacing and Windows
scanner/Builder portability are checkpointed. See [CI evidence](docs/ci.md#hosted-matrix-repair-2026-12-19).
The repair commits are local above two unrelated unpushed commits
(6e6f04c, 92420de). Keep the unrelated commits out of any narrow hosted
validation branch unless their inclusion is separately intended.

---

## Local implementation batches on `main` (unpushed, 2026-12-19)

Three local commits are on `main` ahead of push/wiki publication:

- **`de84193`**: soft bypass (`E-02`), live CLAP/LV2 external parameter patching (`E-04`), incremental SoundPad loading (`E-08`), per-callback `obs_get_audio_info()` removal (`E-21`), 16-sample SVF control decimation (`E-22`), `HYPERDSP_CLAP_MAIN_OWNER` (`E-41`), native OBS hotkeys (`E-66`), and demand-driven per-node CPU `µs` profiler (`E-81`). Full CTest 133/134 (standalone `chip-obs` rerun 1/1).
- **`fa90532`**: lock-free audio-rate sidechain bus (`E-01`), bypassed-rack topology edits with `bypass_racks` remapping (`E-05`), and event-driven `PropertyWatcher` dialog hook (`E-31`). Targeted CTest 23/23.
- **`6e6f04c`**: `Vocoder`, `RetroSpace`, `Convolution`, `Faust`, and `Csound` wired into `PreparedGraph` (`E-47`) in both `hyperdsp` and `verify-graph` (`libfaust.so.2` and `libcsound64.so` loaded dynamically at runtime via `dlopen`). Targeted CTest 21/21 + `effect-builder` 4/4.

---

## Hosted inventory and package reconciliation (2026-12-15)

Run 49479552965 at 0b0cd08 passed exact inventory preflight on all eight
legs but failed the pipelines. Linux 32.2 passed 130/130 tests and failed
archive verification. Local real 452-file stage reproduced the inventory
error; corrected Linux verifier requires DSPark/NNComp/tinyexpr notices
and native staging requires NNComp/tinyexpr as well. Actual archive
verification and missing/altered notice controls passed. Local rebuild
and eight focused CTests passed in 34.56 s. Remaining hosted Linux 33
surround, Windows discovery/Builder and macOS nine-test clusters have
not been diagnosed. See docs/ci.md for exact evidence. No runtime code
changed, full fresh 134-case run or live installation.

---

## Documentation and publication reconciliation (2026-12-14)

Scope: seven implementation commits through installed `0142eaa` and
the documentation reconciliation. Current inventory: 28 graph presets,
nine Bass Finger programs and 521 chip/program combinations, plus
local patch library, VGM/VGZ extraction and scene MIDI Keyboard.
README, topic guides, runtime requirements, roadmap, CI receipts and
Meristem continuity reconciled. Full Linux build passed. CTest 133/134:
composer-obs failed in parallel and passed isolated rerun (1/1);
cause not established. No source changes in this documentation
checkpoint. Physical hardware, commercial VGM logs and hosted
cross-platform runtime checks remain separate. User requested push
to main; no release or tag requested.

---

## Native MIDI Keyboard source (2026-12-14)

Added video-only keyboard source linked by UUID to the existing MIDI
Instrument, with configurable octaves, colors, height, channel and
velocity. Real OBS Interact press and focus-release audio verified;
OpenGL readback verified white, black and active-key pixels. Installed
the staged package atomically in the existing user plugin directory,
backed up previous module and verified installed binary and runtime
fixture. Running OBS was not restarted. Physical controllers,
cross-platform packaging and full regression suite not requalified.
The installed checkpoint is `0142eaa`; see the publication reconciliation below. Logs and rollback module on Windows drive.

---

## Native VGM/VGZ FM patch extraction (2026-12-14)

Added bounded VGM command parsing with independent chip/port register
state and key-on snapshot deduplication for OPN2 and OPM targets.
Optional zlib gzip path; no external services. The local bank loader
and persistent patch library accept VGM/VGZ. All snapshots are partial;
full music playback and dynamic sound-effect automation are out of scope.
Original synthetic OPN2/OPM fixtures render successfully; gzip round trip,
wrong chip, truncation and PCM block framing covered. Linux full build,
9/9 focused matrix and final expanded OBS keyboard test passed (native
VGM audio RMS 0.0272166, persistent library import passed). No real
commercial log corpus, cross-platform package qualification or full
regression rerun for this increment. Not installed or published at this intermediate checkpoint; included in the later keyboard installation.
Logs on Windows drive.

---

## Persistent Chip Lab patch library (2026-12-14)

Added local multi-bank file/folder import, search by name/path/game/category,
favorite-first sorting, favorites-only filtering, exact chip/register
deduplication with all distinct origin labels retained, and staged apply.
Atomic versioned index with lock and fail-closed corruption handling.
Actual OBS keyboard regression passed, full configured build and focused
9/9 matrix passed. External isolated X68000 library probe: 1,288 banks,
6,909 entries, 3,768 distinct recipes, all 6,909 origins retained; reimport
added zero recipes/aliases and preserved favorites. No commercial banks
bundled or installed to user library. Included in the later keyboard installation; full
suite and cross-platform checks not repeated for this increment.
Logs on Windows drive.

---

## Local FM patch bank importer (2026-12-14)

Implemented staged, searchable local OPM/TFI/VGI loading in the instrument
keyboard Sound design panel, with persistent selected source overrides and
origin label, malformed-file rejection, and staged factory FM reset.
Added native OPN/OPM detune, rate scaling, second decay and chip-specific
DT2/SSG-EG controls. Verified operator slot order and binary detune encoding.
Unsupported modulation/noise/slot-mask fields are flagged partial; no
third-party banks bundled or global library, sequencer/SFX import implemented.
Full configured Linux rebuild; 134/134 CTest before final parser compatibility
adjustment; rebuilt and reran the two affected tests (2/2) after adjustment.
External selected X68000 OPM archive: 1,288 nonempty files parsed, 6,909
entries, all partial, 26 header-only files rejected. 23 selected game-derived
patches and one published TFI rendered nonzero audio. No live OBS installation,
push, cross-platform or original-game listening comparison. Validation logs and
external test-only archive are in Windows AI-Storage/builds, location recorded
by /tmp/hyperdsp-chip-import-current.
See [local FM patch banks](docs/chip-lab.md#local-fm-patch-banks).

---

## Pocket Textures native wavetable collection (2026-12-14)

Four original 32-sample harmonic recipes (Sugar Glass, Velvet Vowel,
Toy Piano, Prism Fold) on Game Boy, PC Engine, SCC and SCC+; 521 total
chip/program combinations. Prior 153 recipe definitions and indices
preserved, including Namco 163's shared four-wave RAM bank.
Quantization uses native 4/5/8-bit memory. GB factory wave programs use
the single wave channel, including in poly mode; Composer limits chords
to one pitch for these programs. Standard SCC allocates named waves on
A–C only; shared D/E legacy behavior is unchanged. Explicit waveform
selection and custom user wave overrides retain priority. The editor
shows actual quantized samples without materializing an override.
Red inventory regression, full configured rebuild, focused 9/9 CTest.
Native core rendered all 521 combinations and verified 16 factory versus
copied wave, flat and explicit shape comparisons; native OBS capture
passed one new recipe per chip and the Qt editor regression passed.
No live installation, push, subjective listening or full-suite rerun.
See [Chip Lab](docs/chip-lab.md#pocket-textures-native-wavetable-instruments).

---

## Modern electronic Chip Lab collection (2026-12-14)

Appended 13 hardware register recipes across FM4, OPL, SID, Game Boy and
VRC6; 153 bank entries across families, 505 mode/program combinations.
All 140 previous recipe entries retain their exact indices and definitions.
Fixed a directly discovered SID preset bug: the shared hardware filter now
inherits mode, cutoff and resonance from the last started note's recipe
unless explicitly overridden. Program changes alone do not retune active notes;
the physical filter is shared by all voices.
Red inventory and SID filter tests reproduced missing patches and ignored
factory filter registers. Full configured module/target rebuild succeeded.
Focused native matrix: 9/9, including all 505 chip/program renders, 24 SID
filter comparisons, real OBS properties/audio for one new patch per expanded
family, mono, Composer, shape, keyboard and all 28 graph presets.
No live installation or push. Full CTest rerun, physical listening, and
other platform qualification remain outstanding.
See [Chip Lab](docs/chip-lab.md).

---

## Creative graph preset follow-up (2026-12-14)

Six new portable native graph recipes: Pocket Choir, Afterimage, Clockwork Gate,
Rubber Orbit, Bass Translator and Soft Focus. Existing 22 recipes unchanged.
Inventory regression failed on precisely the six missing assets before authoring;
after authoring, the actual native graph preset test passed for all 28.
Focused Linux integration: 7/7 including Builder, Audition, storage and catalog
fixtures. Staged CMake install on Windows storage contains 28 byte-identical
graph JSON files. No processing code or persisted schema change.
No live installation, push, subjective listening, or new full 134-test run.
See [preset guide](docs/presets.md) for controls and limitations.

---

## Latest checkpoint — factory presets and property safety (2026-12-14)

Installed and locally committed the factory preset expansion (`b82327c`)
on top of the Neural Audio and shared refresh fixes (`243e9ed`, `fe3b639`).
22 graph presets, nine Bass Finger programs, 140 chip-family recipes and
441 chip/program combinations. All twelve previous graph assets and
in-range saved program indices preserved. Full configured Linux CTest
134/134 passed after rebuilding all dependent targets; installed production
graph fixture 22/22 passed. The earlier isolated frontend Graph crash
regression passed with the shared deferred notification fix. Documentation:
[presets](docs/presets.md), [CI receipts](docs/ci.md).

Remaining: actual listening and desktop audition, other platform runtime
qualification, and host-level property view protection in OBS Studio Pro.
Do not treat these local results as a new hosted CI or release result.

---

# Cold-start UX remediation (2026-12-10)

Outcome: make each HyperDSP source/filter approachable without removing professional controls or changing source IDs, saved setting keys, or graph schema. Audit scope FP-01 through FP-10. Preserve explicit saved settings; older scenes omitting default values inherit new defaults, as with any OBS default change.

First slice: FP-01 launcher targets by source/filter UUID, disarms live edit and preserves draft; Load target and Apply remain explicit. Native graph summary and warning, advanced JSON group. FP-02 default Bass Finger; explicit FluidSynth selection retained. FP-03 mode visibility; scale-step harmonies retain scale settings even for fixed carrier; incompatible saved speech flags remain visible until cleared, preserving validation. FP-04 Mic profile 1, starter speech text; intentionally retain Surround bypass because upmix replaces existing native surround channels. FP-05 visible bounded warnings, full details still in tooltip/log. FP-10 consistent mix and speech duration labels; sampler trim remains pending.

Verification: four existing libobs tests extended, all four red against previous binary then green against rebuilt module (graph-obs, bass-obs, vocoder-obs, runtime-missing-obs). Further effect-builder (real Qt/libobs target selection), mic-obs, retro-speech-obs and their CLAP/LV2 fixture catalog setup all passed. Logs /tmp/hyperdsp-cold-{red,green,extra}.log. Actual frontend dock button click not yet exercised in isolated OBS host; no live installation, no push. No physical listening or cross-platform qualification.

Remaining: FP-06 asynchronous speech/instrument status and catalog completion, FP-07 preset override presentation without hidden saved overrides, FP-08 route grouping and functional names, FP-09 keyboard canvas editing, FP-10 sampler percentage display; audition automatic re-render and broader live telemetry refresh are separate follow-up items noted in walkthrough. Full suite and isolated frontend verification remain required.

Second slice: FP-07 overrides hidden by default, auto-revealed for existing explicit register settings; the UI-only toggle never alters audible settings. FP-09 keyboard navigation for the shape canvas and 2/4-operator FM diagram; Tab remains normal focus navigation. FP-10 sampler percentage controls retain integer permille persistence. Regression cases for bass, shape, composer and keyboard failed before implementation; rebuilt suite passed 6/6 including chip and catalog fixture (50.35s); extra OPL wrapping check included in final keyboard rerun. Remaining FP-07 polish: show resolved preset values in advanced controls. Broader canvas coverage and actual isolated frontend click still pending.

Third slice: FP-06 speech worker status transitions and instrument readiness/failure now signal OBS property refresh outside the state mutex. FP-08 modulation/sidechain groups on native and LADSPA filters, separate legacy LFO with inactive knobs hidden; no persisted routing change. Five new regressions failed against the second checkpoint; rebuilt targeted suite 11/11 passed (81.80s), including actual libobs audio and notification tests. README updated. Catalog scan completion auto-reload, broader live telemetry/audition refresh, functional display-name changes, remaining canvas keyboard coverage, and resolved preset-value display are still open. Full 119-test run and real OBS frontend dock-button qualification not completed in this pass. No install or push. Logs /tmp/hyperdsp-cold-tier3-{red,green}.log.

Fourth slice: scanner completion monitored in a single owned thread, weak initiating-source observers and completion revision; native LADSPA and CLAP refresh on completion, Qt Builder/Composer refresh lists without touching draft, Composer has a dedicated scan status. Native LADSPA red 1/1 before fix, green 1/1, catalog/Builder/Composer/Shape suite 6/6. Audition now debounces draft/signal edits after first explicit render, only while visible, no automatic playback or live graph writes. Builder test checks auto-refresh, completion status, valid draft re-render and invalid draft rejection; 3/3 including fixture catalogs. Logs /tmp/hyperdsp-catalog-{red,green}.log and /tmp/hyperdsp-audition-auto.log. CLAP scan-specific and frontend host tests still pending. No install/push.

Fifth slice: functional menu hints for Color, Space and Time; selected Bass Finger recipe values and explicit Chip Lab register recipe values in advanced labels (implicit hardware recipes labeled as such, never materialized); keyboard support for editable curve, wavetable and waveform trim canvases with focus indicators and ordinary Tab navigation. Five targeted tests failed before implementation; expanded suite 7/7 passed (45.26s). Logs /tmp/hyperdsp-final-ux-{red,green}.log. Remaining: full suite, isolated frontend, scanner lifecycle edge cases and live graph warning refresh verification.

Final qualification: graph warning changes now notify open OBS properties after releasing the control mutex; regression reproduced against the previous implementation and passes rebuilt. Full configured Linux build and CTest: 119/119 passed (100.05s), /tmp/hyperdsp-cold-full.log. Optional isolated OBS frontend probe in tests/verify-cold-start-frontend.sh, run with build/hyperdsp.so: 10/10 checks passed, zero reported memory leaks, evidence /tmp/hyperdsp-cold-frontend.zRW4bX. Native filter button opens the registered dock, selects exact graph UUID, preserves live graph; built-in Bass Finger default verified; real CLAP scan populates the initiating properties dialog without selecting an instrument. Initial CLAP UI probe was ambiguous because both dock and native dialog have a Scan CLAP button; restricting to the named native properties dialog resolved the test failure. No live install, restart, or push. Surround remains bypass by design; implicit chip factory recipes are not materialized as overrides. Physical listening, Windows/macOS, and unconfigured optional runtimes remain unqualified. Audit walkthrough's broader telemetry refresh is a separate follow-up beyond completion/status and warning notifications implemented here.

## 2026-12-11 — Shared realtime handoff

Replaced the local pointer-tagged implementation with a compatibility alias
to the starter's independently implemented three-slot owning mailbox.
Pinned the exact GPL-2.0-or-later header and preserved null-as-no-op.
Existing 50,000-object concurrency/lifetime regression extended to cover
null publication; normal, ASan+UBSan (with leak detection), and TSan runs
passed with zero wrong-thread destruction. Full configured Linux module
rebuilt; selected native probes including graph, LADSPA graph, vocoder,
clock sync and convolution passed 7/7 including catalog fixture setup.
No full 119-test rerun, physical audio qualification, installation, push
or hosted CI run. Source provenance verified via the starter pin tool.

## 2026-12-11 — Shared realtime telemetry snapshots

Replaced duplicate pinned-slot implementation with a compatibility wrapper
over the starter's RealtimeSnapshot::visit_if predicate API. Existing visitor
copy semantics, false-on-rejection and exception propagation are retained;
the starter's strict noexcept visit/read retain lease-success semantics.
All four current snapshot payload types satisfy the starter's stricter
default-construction constraint in the actual configured module build.
Extended the legacy test before migration to exercise rejection and
exception pin cleanup; old and new versions passed. 100,000-publication,
four-reader coherence regression passed normally, ASan+UBSan with leak
detection, and TSan. Rebuilt configured module; six targeted CTests passed
(snapshot, vocoder, surround 2/6/8 channels, graph monitor).
No full-suite rerun, hosted qualification, installation or push.

## 2026-12-11 — Shared POSIX subprocess ownership

Scanner and speech subprocesses adopt the starter's independently authored
GPL-2.0-or-later posix-child.hpp at 92de209f1ec6a4743ec5d5e99e4485bf6f448813.
Keep each spawn/transport/deadline policy and the Windows Job Object path.
Group cancellation checks ownership without reaping its leader before
signaling; the starter regression exercises a terminated leader with a
surviving descendant. Normal polling still retires the leader and does not
promise cleanup of arbitrary descendants after a successful exit.
Configured module rebuilt; five CTests passed: scanner, speech, real OBS
retro speech, LADSPA catalog scan and real OBS LADSPA. No Windows/macOS
qualification, installation or push.

## 2026-12-11 — Shared SPSC Opus frame queue

OpusSpsc is now a small adapter over the starter's inline SpscRing
at e84974a1184c25b0482bfeb2de9265cdb5878f46. Eight-slot capacity,
single-block all-or-nothing publication, drop-newest, epoch filtering
and exact-time delayed dry fallback remain unchanged. The nested Block
explicitly defaults its noexcept constructor to satisfy the shared
type contract while the enclosing class is incomplete. Rebuilt configured
module and async test; async, BWE async and real OBS async tests passed
3/3. No new benchmark claim, full suite, installation or publication.

## 2026-12-11 — Shared weak audio source taps

SidechainTap delegates callback registration, weak source ownership,
removed-state gating and deferred destruction retirement to starter
weak-audio-tap.hpp (baf53e7e23a45151d375ccdc93e44fcff602b01f).
The poll worker still retains tap/context until detach succeeds; no
strong source reference between polls. Preserve peak packing, freshness,
UUID eligibility and shared subscription behavior. Rebuilt module and
external-sharing test. External sharing, real graph sidechain, LADSPA
catalog setup and LADSPA graph tests passed 4/4; actual graph sidechain
level matched expected 0.0538946, source expired and fallback 0.0178462.
No full suite, hosted CI or installation.

## 2026-12-11 — Awesome C++ nanobench pilot

Pinned MIT nanobench v4.3.9 header/license as a dev-only dependency;
new opt-in statistical modulation benchmark alongside existing
mean/checksum and actual libobs callback benchmarks. Eight existing
peak/LFO workloads, 31 epochs, raw JSON or table, finite active
output guard. CMake Release build and JSON shape/iteration checks
passed; three modulation CTests passed. No runtime code changes,
installation, push, full suite or performance improvement claim.
See docs/realtime-profiling.md. Raw receipts on Windows-mounted
meristem-cache/nanobench-pilot.WhfCUs. Consider reuse in canonical
shared starter/dev tooling after a second independent consumer
demonstrates a common benchmark contract; do not replace existing
queues, parsers or audio implementations without specific evidence.

## 2026-12-11 — TinyExpr custom formula LFO pilot

- Color, Dynamics, Formant, Space, Spectral and Time share the new
  waveform ID 4, Custom formula. Existing settings IDs unchanged.
  Editable scalar phase expression, bounded 256 chars, off-thread
  TinyExpr evaluation into 256-point clamped periodic curve, validation
  status and tooltip. Fixed-capacity audio-side interpolation, no
  parser or heap ownership on audio path. Invalid formula disables route.
- Exact upstream Zlib provenance pinned in third_party/tinyexpr.
  Graph/Builder/native standalone EQ/LADSPA schema remains unchanged.
  Actual Color libobs test old binary failed, rebuilt output passed
  expected 1.25x RMS and invalid route baseline. Formula and 12
  focused tests passed; full configured Linux build and CTest 120/120
  (184.51s). Before/after ordinary-route nanobench comparison showed
  +0.5–4.6% median time (up to ~0.31us per 480-frame block), measured
  with concurrent compilation; not a universal overhead bound.
- Receipts Windows meristem-cache/tinyexpr-pilot.ERQhKj. Documentation
  docs/formula-modulation.md. No physical listening, all-filter custom
  waveform tests, cross-platform build, installation or push.

## 2026-12-11 — Extend formula LFOs to standalone EQ and LADSPA

- All four modern routes in each filter now support waveform ID 4.
  Retained legacy route keys, original waveform IDs, and LADSPA's
  separate legacy sine LFO. Shared formula property/status helpers
  across eight filters, with off-thread compilation and bounded table.
  Invalid LADSPA routes do not unnecessarily enable per-port batching.
- Actual native-obs and ladspa-obs red/green regressions cover property
  visibility, simultaneous EQ route sum (1.125x RMS), LADSPA 1.25x
  RMS and invalid-formula baseline. Full plugin build; seven focused
  CTests passed. Full suite passed at cd9cc3f but not rerun here.
  Receipts Windows meristem-cache/formula-routes.vqnlmI.
- Graph/Effect Builder formula persistence and graphical preview
  remain next, no schema change yet. No installation or push.

## 2026-12-11 — Effect Builder custom waveform routes

- Graph schema 1 accepts optional bounded formula text, waveform
  ID 4 for active LFOs; control-path parser bakes the same 256-point
  table as standalone filters. Existing graph files supported;
  older builds reject new formula routes. Invalid active expressions
  reject draft graph, accepted graph unchanged. No parser on audio path.
- Actual Qt Builder Formula field and host-palette cycle preview,
  invalid state, restore dormant formula, draft-only editing and
  saved graph settings round-trip. Graph audio contract passed (-3 dB
  constant modulation), malformed/missing/nonfinite/oversize rejected.
  Full module and selected test executables built, nine focused tests
  passed (15.09s), including Builder and graph recovery. Full suite
  not rerun; no desktop visual audit, physical listening, install/push.
  Receipts Windows meristem-cache/formula-builder.Evd2mK.

## 2026-12-11 — Complete formula modulation qualification

- All configured Linux Release targets built, CTest 120/120
  (189.86s) on the combined eab20a3 module. Additional actual Qt
  waveform pixel tests in light/dark fixture palettes and rejected
  Apply preservation passed; captured images inspected. Added tests
  compiled separately with exact CMake flags while suite ran.
- Simulated palettes are not a complete Colorway/host theme audit;
  physical desktop/listening and cross-platform runs remain untested.
  Receipts Windows meristem-cache/formula-builder.Evd2mK.
  No production changes, install or push in this qualification pass.

## 2026-12-11 — Formula modulation installed qualification

- Installed the CMake-staged package corresponding to 470af7e
  (production module eab20a3). Compared all package entries before
  replacement: three changed files (module, retro-runtime build helper,
  effects CLI), TinyExpr license/provenance added, no removed entries.
  Previous package retained intact. No scene/settings changes.
- Full configured build and 120/120 CTests previously passed.
  Isolated installed-path Color, native EQ, LADSPA and Builder tests
  completed with exit 0, 75.89 seconds total: formula output and invalid
  recovery, actual waveform painting, invalid Apply preservation and
  full Builder widget test passed. Installed module and license hashes
  reverified. Machine-specific receipts and backup location kept locally.
- Physical listening, actual host theme visual audit and cross-platform
  qualification remain outstanding. No push.

## 2026-12-11 — Native/JavaScript formula bindings pilot

nbind's architecture informed this experiment, not its legacy
NAN/asm.js implementation. Standalone tools/formula-bindings
reuses the production compile_formula_curve and pinned TinyExpr
without modifying the OBS module or normal build. Linux Node-API
v8 addon and WASI reactor with typed-array copies, bounded input
and no host I/O. Local extracted Clang 18 WASI package toolchain,
no system installation. Same native addon qualified on Node
20/22/24/26; actual Chromium 12 valid / 14 invalid cases, 3072
native-vs-WASM samples max difference 0, non-string and ownership
checks passed. Existing production formula CTest passed.
No HyperShader or browser product integration, publication, install,
cross-platform native addon qualification or full plugin rerun.
Build scripts, tests and pinned package receipts documented in
tools/formula-bindings/README.md. Local artifacts on Windows
meristem-cache/formula-bindings.vJlVUK/qualified.

## 2026-12-11 — Ranked enhancement catalog, E-31 Convolution

- New user-supplied 100-candidate HyperDSP catalog is distinct from December 1 audit. Track its ranked top ten and three-wave dependency order in docs/enhancement-backlog.md; current source takes precedence over audit assertions.
- First Wave 1 slice: Convolution uses two audio-owned LinearRamp instances for wet/dry and linear output gain, 10 ms at prepared sample rate, shared clock across channels. Fresh prepare starts at first requested values. Numeric updates preserve IR history and existing structural crossfade/bypass; unchanged targets retain channel-outer fast path. No new dependency or audio allocation in ramp implementation.
- RED core and actual libobs numerical ramp tests failed on old processor (32000 Hz error .199375; native mix .199583/gain .299375). GREEN core 32/48/96 kHz with 1/73/1024-frame partitions (max error 2.29105e-6), actual OBS wet/dry and gain ramps (errors 1.3411e-6 and 3.06964e-6). All three convolution tests passed including existing matrix/IR crossfade/WAV validation. Full configured build and CTest 120/120, 186.04 s. Evidence /tmp/hyperdsp-e31-convolution-{red-build,red,green-build,green,full-build,full-tests}.log.
- Partial E-31 checkpoint only: Pedal and RetroSpace next, then continuous external plugin controls. LADSPA already smooths mix/trims; raw ports remain the gap. RetroSpace character transition fade already exists. No physical listening, new callback timing/allocation benchmark, cross-platform runtime, install or push. Root disk remains low (~1.5 GiB).

## 2026-12-11 — Ranked E-31 Pedal and RetroSpace smoothing

- Pedal uses shared 10 ms MixModulator and sample-clock LinearRamp targets for amount/tone/rate/expression/local BPM. Continuous DSP setters update on a fixed 16-sample cadence during a transition and at the final target; repeated identical settings do not restart ramps. Stereo shares a clock; mode changes retain reset semantics. Local BPM does not imply phase-continuous musical transport sync.
- RetroSpace uses host-clock 10 ms mix/trim ramps and 320-native-sample chorus/reverb send ramps, preserving the dry latency and existing character fade sequence. Initial settings apply immediately. No changes to the hardware DSP kernels or setting schema.
- RED: both new numerical core tests failed (Pedal error .29625, RetroSpace .299062); actual OBS gain capture against previous installed module failed .299375 for each. GREEN: core Pedal 8/48/192 kHz and fixed-block comparison, control edit partition invariance (early deviation .0174351 vs late 7.78098), RetroSpace 32/48/96 kHz input/output trim including aligned latency, native send equivalence to an independently ramped signal (5.96e-7 max error each), existing character fades. Float ramp tolerance 2e-5 at 192 kHz reflects accumulated numerical rounding (measured 1.22041e-5); exact settling and block-invariance retained. Both actual libobs 4800-sample gain captures pass, max error 3.05474e-6. Focused 4/4 and full configured build/CTest 120/120 (186.97 s). Logs /tmp/hyperdsp-e31-native-{red-build,red,green-build,green,probes-build,final,full-build,full-tests}.log and /tmp/hyperdsp-e31-{pedal,retro-space}-obs-red.log.
- Native portion of E-31 complete (Convolution, Pedal, RetroSpace). External continuous ports remain: LADSPA already has mix/trim modulation, LV2 distinguishes stepped/CV inputs, Faust distinguishes buttons, Csound must retain fixed ksmps latency. No external engine changes yet. Physical listening, callback allocation/timing under live ramps, other platforms and active OBS installation not qualified here. Disk remains tight (~1.3 GiB free). No install/push.

## 2026-12-11 — Ranked E-31 LADSPA and LV2 control-port interpolation

- Shared allocation-free PortRamp calculates the current value from start/target and elapsed samples, avoiding incremental rounding and callback-size-dependent progress. LADSPA and LV2 scalar continuous controls use a 10 ms ramp with a persistent 16-sample held-value cadence while transitioning; final shortened segment settles at the target. Initial values remain immediate, unchanged targets do not restart ramps, discrete ports remain immediate. LADSPA existing additive route averaging is retained (shorter run chunks during a base ramp); LV2 CV inputs receive sample-by-sample ramps shared by all instances. LV2 declared triggers and all controls on latency-reporting plugins remain immediate; no change to latency-fault behavior or variable-block admission.
- RED real LADSPA SDK amp and LV2 fixture scalar port tests failed with .2 amplitude step error; GREEN both 2.98023e-8, LV2 CV zero error against reference, exact partitions 1/73/1024, LADSPA 44.1 kHz mid-ramp retarget. Real OBS captures (standalone LADSPA port edit and LV2 graph macro edit, 4800 samples each) pass with 2.98023e-8 maximum error. Existing LADSPA catalog gain measurement initially failed because it included the new ramp; added two warmup blocks without changing tolerance, actual settled PCM .0707107/.0282843 and default .282843/.113137. Native LADSPA modulation, routing, history and LV2 state/fault checks pass. Focused 8-case set passed across original run and corrected catalog rerun.
- Full build succeeded. Full CTest 119/120 (189.01 s), only filter-analysis failed at pre-existing multiband UI focus/commit check (BAND_COMMIT low=-42 instead of -36, restored gain valid); isolated same-build retry passed 1/1 with low=-36, no change to that test. All 120 tests have passed across runs, not a clean first-pass suite. Evidence /tmp/hyperdsp-e31-ports-{red-build,red,green-build,green,native-build,native,catalog-build,catalog,full-build,full-tests,analysis-retry}.log. No definitive root cause for intermittent UI assertion.
- E-31 native effects and LADSPA/LV2 slice qualified locally. Faust/Csound continuous controls next; preserve Faust buttons/discrete semantics and Csound ksmps quantum/latency. External plugin semantics may not be fully described by metadata; arbitrary third-party click-free output, live-ramp CPU/allocation measurements and cross-platform runtime remain unqualified. Disk ~1.3 GiB free. No installation or push.

## 2026-12-11 — Ranked E-31 Faust and Csound smoothing

- Faust continuous controls use shared PortRamp, fixed 16-sample cadence while transitioning and existing 256-sample chunks when settled. Csound latches continuous targets at the beginning of each native ksmps input quantum and advances ramps by consumed host samples, retaining the exact existing ksmps delay. Both use 10 ms target ramps; first values apply immediately. Buttons/checkboxes, integer-hinted Csound channels and integral-grid sliders stay immediate; finer slider increments treated as display precision. No runtime compilation/replacement or new buffering during edits. Csound explicit integer metadata also survives duplicate Cabbage channel declaration.
- RED both actual interpreter core and real OBS native capture regressions failed with .4 maximum amplitude error. GREEN Faust 44.1/48/96 kHz, partitions 1/73/1024, discrete buttons/grid; Csound same rates and partitions, ksmps 1/32/256, mid-quantum retarget and discrete grid. Both real libobs 4800-sample captures pass at max 5.96046e-8. Full build and expanded CTest 124/124, 188.38 s, clean first pass including filter-analysis. Optional HYPERDSP_TEST_EXTERNAL_RUNTIMES enabled locally (was OFF; installed libraries present); no committed change to build defaults. Logs /tmp/hyperdsp-e31-script-{config,red-build,red,green-build,green,native-probes,native-build,native,full-build,full-tests}.log and /tmp/hyperdsp-e31-{faust,csound}-native-red.log.
- E-31 scoped implementation complete across Convolution, Pedal, RetroSpace, LADSPA, LV2, Faust and Csound. Limits: LV2 reporting latency keeps immediate updates; scalar control cadence is not sample-accurate for arbitrary scripts; fine slider metadata cannot establish all discrete/structural semantics. No physical listening, live-ramp CPU/allocator benchmark, other-platform runtime, installation or push. Next ranked Wave 1 E-02 external graph live parameter patches; reconcile current external node snapshot/Builder eligibility and preserve instance/state/latency/macro precedence. Root disk remains tight (~1.2 GiB).

## 2026-12-11 — Ranked E-02 LADSPA live parameter patches

- Extend trivially copyable ParameterSnapshot BaseSettings with fixed-size LADSPA base ports and wet/input/output gain. Control owner validates changed/removed continuous fields against immutable metadata of the accepted engine, never its audio-owned current values; topology, mappings, state and format checks remain. Removal restores schema defaults; integer/toggle changes require prepared replacement. Audio owner resolves complete base plus current effective macro overrides and reuses running engine setters and E-31 smoothing. Builder enables live numeric LADSPA controls only when bindable; existing stale compare, draft-only structural edits, opt-in and failure behavior retained.
- RED real SDK LADSPA graph patch rejected by old native-only snapshot. GREEN direct coalesced edits, invalid port/range refusal, default restoration, macro precedence, and upstream delay impulse survives patch (.5). Actual libobs graph procedure accepts live gain edit, rejects stale request and restores gain (RMS .0708786 -> .141757 -> .0708786). Real Qt Effect Builder inspector spinbox publishes .75 without disarming; catalog fixture added to Builder test when available. Focused 6/6 and expanded 5/5 (includes catalog fixtures); full configured build and CTest 124/124, 188.97 s. Logs /tmp/hyperdsp-e02-ladspa-{red-build,red,green-build,green,expanded-build,expanded,full-build,full-tests}.log.
- LADSPA scope checkpoint only, not all E-02. Internal history of an independent stateful LADSPA plugin not directly measured (SDK amp fixture stateless; upstream graph delay verified); no new universal third-party real-time, latency, allocation/timing or cross-platform claims. LV2 and CLAP live patch support remains pending; preserve snapshot semantics and reject latency-affecting or unsafe controls. No install or push; root disk ~1.1 GiB free.

## 2026-12-12 — Sound Pad MIDI performance

Native Sound Pad receives the existing instrument MIDI procedure; per-pad
note/channel mappings default to 36–51/omni, and are stored in OBS source
settings. Learn consumes one note, times out at 15 seconds, cancels when
the dock hides, and avoids rebuilding samples on mapping-only changes.
Velocity is linear amplitude; note-off does not stop one-shots; panic
stops all pads. Same-pad hits within a render block coalesce. No separate
ALSA subscription or physical controller mapping changes.
RED direct libobs test failed on missing MIDI path; GREEN actual capture
half velocity peak .125984, persisted mapping and full-velocity playback.
Aftermarket native virtual ALSA route RED missing destination, GREEN 13/13
including actual dock right-click learn, cancellation on hide, old mapping
rejection and disabling route. Aftermarket configured CTest 61/61.
Full configured build and CTest 129/129 (128.25 s), no failures. Installed
HyperDSP and Aftermarket binaries passed native MIDI 13/13, original
Soundcn/dock 14/14, Unscene 6/6, and Chip Lab MIDI 28/28 with zero
reported leaks in each isolated host. Checksum-verified prior packages
backed up on Windows SSD; evidence under loam-experiments/sound-pad.EUOR4B.
Physical APC input and Windows/macOS runtime unqualified. Banks, slicing, trigger
modes, quantization and performance recording remain follow-up work.

## 2026-12-12 — Sound Pad performance banks and trim

Four 16-slot banks, existing slot keys 0–15 preserved as bank A. Active
bank persisted; note/channel learn is bank-local and cancels on bank
change. Already accepted hits continue across bank switches without
sample reload. Per-slot gain, nondestructive start/end trim, and 16
source-wide choke groups apply on the next hit. Same-block choke uses
arrival order; same-slot hits still coalesce. Shared decoded budget
64 MiB; changing assignments rebuilds the loaded set. Dock exposes
bank selection and Pad settings; asynchronous file/download assignment
captures the original absolute slot. No destructive sample changes.

Real libobs RED missing bank/trim path; GREEN 2400 frames at .125 peak,
choke, bank A mapping, cross-bank tail, canceled learn, empty C/D.
Native source-panel RED missing selector; GREEN staged and installed
20/20 with actual trim playback, menu settings, cross-bank Soundcn
download and audio. Staged MIDI 13/13 and Unscene 6/6. Installed host
zero reported leaks. Prior module backed up with verified checksum
on Windows SSD, evidence under loam-experiments/sound-pad.EUOR4B.
Full configured CTest 129/129 (129.86 s) after bank changes. Subsequent UI-only fix: native layout RED clipped third text line, GREEN font-metric pad height and MIDI tooltip. Final installed native probe 21/21 with zero reported leaks; targeted Sound Pad/Soundcn CTest rerun after UI adjustment.
Physical APC and cross-platform qualification remain open. Automatic
chopping, gate/toggle/loop, repeat and recording are not implemented.

## 2026-12-12 — Sound Pad appearance

Per-slot optional RGB color and eleven built-in vector icons in Pad
settings; native color picker, hex input, theme reset, None icon.
Stored in source settings, independent of audio and bank switching.
Scoped pad styling with contrasting text; corner icons preserve the
full label width. RED native appearance checks missing; GREEN 25/25
with real bank persistence, theme defaults, trim and Soundcn. Inspected
actual screenshot and corrected native icon text clipping. No custom
image imports or hardware LED synchronization in this slice.

## 2026-12-12 — Custom Sound Pad icon images

Added bounded local raster import, proportional 64px PNG storage inside
source settings, custom icon preview, removal and cancel preservation.
No external file dependency after import. Native source-panel probe
29/29, including removal of original fixture, bank switch persistence,
cancel and removal, audio, and live Soundcn. Targeted regression tests
and installation verification recorded in Windows evidence directory.
APC LED synchronization deferred: existing APC controller process owns
physical LED output; use its existing OBS bridge in an opt-in mode
rather than opening a second writer. No hardware or APC project changes.

## 2026-12-12 — SVG-first custom pad icons

Preserve bounded static SVG vector data per slot, use Qt SVG with a
resolution-aware icon engine, optional text-color silhouette tint, original
multicolor rendering, existing raster fallback. No external assets,
scripts, animation or stylesheet loading. Native full builds require
Qt SVG; pad-svg test included in required CI inventory.
RED native import and focused compilation on previous version; GREEN
focused SVG renderer, Sound Pad audio and Soundcn tests 3/3; actual installed
OBS source-panel integration 30/30 (SVG import, original file removal,
multiple rendering sizes, tint, bank persistence, cancel/removal, audio,
live Soundcn). No reported leaks. Prior package checksum backup and test
evidence on Windows SSD. Full suite and cross-platform packaging not
rerun in this slice. No push or APC modifications.

## 2026-12-12 — Stream Leveler preset

Twitcho-inspired mixed playback preset using existing native high-pass,
85 Hz shelf, 3 kHz presence EQ, compression with makeup gain and -2 dBFS
sample-peak limiter. No gate, adaptive normalization or added dependency.
Three coordinated macros; bass boost defaults off. RED preset inventory
missing entry; GREEN 12/12 preset graphs including production filter apply,
monitor readback, macro endpoints and 44.1/48/96 kHz mono/stereo checks.
Default steady 440 Hz fixture quiet gain 1.58799 and loud gain 0.359617.
Full local CTest 130/130 passed (191.98 s). Synthetic audio tests are not
listening or real-stream loudness qualification. No install or push.

## 2026-12-13 — YAWN performance integration, first checkpoint

Mat requested the complete set of YAWN-inspired features, not just a
single DAW import. Reconciled current transport, sampler, Composer,
Sound inference and APC capabilities in docs/yawn-integration.md;
remaining work is explicit there. First checkpoint adds per-slot
one-shot/gate/toggle/loop, original-slot gate release across bank/mapping
changes, absolute press/release API, native playback mode control, and
nondestructive automatic transient slicing with confirmation. Decoded PCM
is shared by identical path strings within the existing 64 MiB budget.
No upstream code/assets imported. No audio callback allocation change:
the existing Sound Pad worker prepares samples and publishes bounded
audio blocks. Loop seams and stops are not crossfaded.

RED real source checks for modes and slicing failed before implementation.
GREEN actual source PCM gate/toggle/loop/panic, legacy trim/choke/MIDI,
slice cuts 100/300/500/1000 and 2400 audible slice frames, all 64 slots
ready with one shared 10-second WAV. Qt/OBS native panel 34/34 including
cancel, confirm, persistence, audio and live Soundcn; real virtual ALSA
route 16/16 including bank-crossing release and disable stops loop.
Zero reported leaks in both host sessions. Full suite started on same
binary before the additional focused shared-budget test; result recorded
separately when complete. Evidence: Windows loam-experiments/yawn-hyperdsp-20261213.
No installation, push, physical hardware or full DAW parity claim.

Full configured HyperDSP suite 130/130 passed (385.86 s, clean run)
against the same module. The expanded shared-budget probe passed separately.
Aftermarket test checkpoint e72d728; HyperDSP 50788c3. APC Controller
318445a adds optional read-only Sound Pad LED mode using existing single
writer, disables pad scene actions, matches bank/note/channel/color,
clears on removal; 146/146 full pytest and real isolated OBS WebSocket
source discovery/settings/bank/removal passed. No actual hardware
output exercised, no restart or normal profile changes. Next: shared
transport-aware quantized launches; full scope in docs/yawn-integration.md.

## 2026-12-13 — YAWN: Timeline-quantized Sound Pad launches

Source-wide saved launch timing (Immediate, next sixteenth/beat/bar)
in dock and Properties. Mouse/MIDI share the existing worker-side
Timeline poller, with running-position prediction, absolute-slot queue,
queued indication, gate release/panic and cancellation on observed
clock discontinuity, expiry, tempo/timing change and reload/deactivate.
No silent local tempo fallback. Existing lock-free delay BPM path
unchanged. v1 has no seek revision: >60 ms discontinuities detected;
very short seeks/stop-start between polls may be missed. Scheduling
is in 10 ms audio blocks, not physical sample-clock synchronization.

RED standalone no-clock rejection; GREEN source regression. Final
isolated native OBS with actual installed Timeline: 19/19 checks,
including real large seek, bank retention and toggle parity, no
reported leaks. Callback arrival after predicted grid at 120 BPM:
1.830/3.083/4.220 ms. Existing Timeline delay filter and graph native
checks both 11/11 (exact impulse sample offsets and fallback).
Evidence on Windows SSD: loam-experiments/yawn-quantized-20261213.
Full configured regression started on final binary; result separate.
No install/push or hardware restart. Next: independent per-track
Composer/Sequencer clips and follow actions, reuse this transport;
consider explicit producer revision to harden short-seek cancellation.

Final regression receipt: full configured parallel CTest 129/130
(194.86 s). Existing clap-native-midi-obs failed once with a
120.95 ms timestamp discontinuity. Immediate isolated rerun (including
its catalog fixture) 2/2 passed, CLAP PCM loud=.05/silent=0/recovered=.05.
All 130 tests have passing evidence, but not a clean single full run;
root cause of the intermittent CLAP failure is not established.
Aftermarket isolated offline panel 25/25 and virtual ALSA 16/16
against the final module; zero reported leaks in those hosts and both
Timeline tempo regression hosts. No production installation or push.

## 2026-12-13 — DSPark first integration: Sound Pad duration

Pinned DSPark v1.9.0 (14a44cff6f58904ab3ad5967ea471c73f590bb3a),
13 verbatim TimeStretch code headers/inlines plus MIT license.
Separate adapter TU resolves native SIMD/OBS SIMDe compile conflict.
Sound Pad 50–200% pitch-preserving duration prepares trimmed PCM;
unity preserves old path, original WAV and source-relative slice
coordinates. Shared identical processed variants retain the 64 MiB
PCM cap (scratch excluded). Changes to warp/warped trim reload the
source and stop voices, not a live warp or automatic BPM match.

RED actual source ignored duration; GREEN actual OBS 150% 440 Hz
half-second trim gives 331 cycles, 32757 audible-threshold frames;
50% and unity pass. Stereo independent core checks exact lengths and
pitch, invalid geometry/budget/ratio rejection. Focused CTest 2/2;
Aftermarket native dock 27/27 including confirm/cancel duration and
slice/audio regression, zero reported leaks. Staged Linux package
includes verified DSPark license/provenance and native CI inventory.
Evidence Windows loam-experiments/dspark-20261213. Full regression
started on final binary; receipt separate. No install/push or
cross-platform qualification. Next DSPark integration work and
limitations in docs/dspark-integration.md; YAWN roadmap updated.

Final regression: 130/131 full parallel CTest (201.31 s).
neural-obs rejected one fixture as over its measured callback budget;
isolated rerun 1/1 passed, including exact dry-path RMS. No causal
claim about parallel load; intermittent failure is retained in logs.
All 131 tests have passing evidence, not one clean full run.
HyperDSP feature commit 39cb9ef; Aftermarket native probe 51bbe6f.
Pinned upstream whitespace retained unchanged; project changes pass
git diff --check. Both working trees clean, no live install or push.

## 2026-12-13 — DSPark spectral slicing

Pinned OfflineTransientAnalyzer (six additional verbatim upstream
files), separate adapter TU, once per unique path per preparation pass
before duration processing. 32 MiB charged analysis budget; only cut
lists retained. Original envelope action unchanged. New explicit
spectral action with three novelty-strength presets, proposed source
percentage markers and existing destructive-assignment confirmation.
16 slices, 50 ms spacing, bank bounds retained. No waveform editor yet.

RED real libobs test missing spectral procedure; GREEN anti-phase
stereo masked-percussion fixture: legacy 0,1000 vs spectral
0,83,250,416,583,750,1000; all three sensitivity presets and invalid
indices pass. Independent adapter 9/9; focused stretch/source 2/2.
Standalone comparison five of five attacks over sustained bass,
legacy zero of five, 12–15 ms measured on three-second fixtures.
Native UI test command was refused by device command checker;
review also refused, no test changes executed in Aftermarket.
Native preview behavior remains unqualified; no workaround attempted.
Evidence Windows loam-experiments/dspark-analysis-20261213.
Next: qualify dialog, then BPM/loop analysis and source/target BPM
ratio; no install/push. Full regression receipt recorded separately.

Final configured regression: 132/132 CTest passed in one run
(195.61 s), including the previous intermittent neural and CLAP MIDI
fixtures. Staged Linux package license and provenance byte-verified.
Native spectral dialog interaction remains unqualified due to the
device command checker refusal described above. Feature 5e665ce.
No installation or push.

## 2026-12-13 — DSPark original-sample tempo analysis and matching

Combined OfflineTransientAnalyzer and OfflineTempoAnalyzer on the
existing preparation worker; shared spectral features, 32 MiB job
budget, five additional verbatim pinned v1.9.0 files. Per-path analysis
cache retains compact cuts and tempo report. At least 2 s input;
40–240 BPM detection requires tracked reason, >=0.5 confidence,
>=3 reliable intervals and >=half the grid supported. No numerical
guess accepted for sustained tones. Source-relative report remains
unchanged after trim/stretch.

Match sample tempo menu builds a native dialog with original/target
BPM, alternative candidate and confidence, explicit current Timeline
BPM snapshot (existing worker subscription), rounded duration ratio
50–200%, no fallback or ongoing tempo modulation. Manual BPM fields
are blank if no estimate. Apply only the existing duration setting
and recheck source path/revision/trim/duration. No new audio path.
Loop seam search and downbeat/meter analysis remain pending.

RED actual OBS test missing tempo procedure. GREEN source reports
120.000 before/after 150% stretch and trim; tone/invalid slots zero.
Core 15/15 includes 90.005/120.000/150.000 BPM click fixtures,
reliable interval gating, ratio boundaries and existing slicing.
Focused CTest 3/3. Final UI build successful. Native tempo dialog
test command and review refused by device checker (unterminated
single quote); not retried; actual dialog interaction and Timeline
button remain unqualified. No Aftermarket/test-wrapper changes.
Staged package and pinned source/license byte verification on Windows:
loam-experiments/dspark-tempo-20261213. No install/push. Full suite
receipt separate. Next: bounded prepared crossfade loop rendering,
with explicit preview of the changed loop period; native UI qualification
remains open.

Previous tempo checkpoint 6b7b188 full configured regression completed
cleanly: 132/132 (196.91 s). Native tempo/spectral interactions remain
unqualified; the loop dialog test below is a separate new test.

## 2026-12-13 — DSPark bounded prepared crossfade loops

Two additional verbatim v1.9.0 headers, LoopFinder and Crossfade.
Worker caches a near-end candidate once per distinct full WAV:
0.25–10 s, fixed start=0, final 10 ms search, comparison 512,
fade min(rate/200,512), <=256 coarse and <=256 refinement pairs.
Opt-in per-pad setting prepares immutable crossfaded PCM; default
off. Native dock shows source/end/fade/repeating length and cost
before confirmation, then selects Loop mode. Restore retains mode.
Original WAV untouched. Full trim and 100% duration required;
incompatible settings reject playback rather than silently substitute
dry PCM. Dock assigns/slices clear affected prepared cycles; edit
and tempo controls require restore first. Recomputed on reload.
Prepared sample used by every mode while enabled. Retained PCM
budget unchanged, no extra playback DSP or beat alignment.

RED actual source lacked loop preview and ignored setting.
GREEN 47,564-frame period, 240-frame fade at 48 kHz, seam cost
0.000071, 105,600 real captured frames with exact repeated PCM,
incompatible trim rejection and restore recovery. Core 20/20
44.1/48/96/192 kHz seam improvement, stereo, deterministic immutable
input and rejection cases. Focused CTest 4/4. Native isolated OBS
with real Timeline 24/24, including five actual prepare/restore
confirmation and cancellation tests, zero reported host leaks.
Native loop preview screenshot, package and logs on Windows SSD:
loam-experiments/dspark-loop-20261213. Pinned files byte-verified.
Full configured suite started on final build; receipt separate.
No live install/push. Next: independent user-selected loop bounds,
trimmed/warped and beat-aligned periods, then Composer clip warp;
previous spectral/tempo dialog qualification remains open.

Previous whole-WAV loop checkpoint 4d19c10 full configured regression
completed cleanly: 133/133 (195.88 s).

## 2026-12-13 — Selected and stretched crossfade loop regions

New Prepare loop region action drafts original-file start/end (0.1%
resolution) and pitch-preserving duration (50–200%), then previews
the exact shortened repeating period via a separate joined Qt worker
using the same WAV decoder, region preparation and DSPark search as
the source. Confirmation saves trim/duration/seam/Loop mode together;
cancel writes nothing. Revision, path, settings, rate and file
size/mtime rechecked. No new dependency or render DSP. Prepared
region 0.25–20 s; original WAV max 10 s, fixed selected start,
bounded near-end search. Ordinary unprepared trim stays no-reload.
Restore removes only crossfade; retains selected trim/duration/mode.
Region settings require explicit preview or restore in dock; unrelated
pad edits allowed. Preview memory limit does not reserve source
retained budget; admission may still fail, recover by restore.
External replacement can change candidate after confirmation/reload.
No beat alignment, waveform marker GUI or listening qualification.

RED real source rejected trimmed and warped loops. GREEN actual libobs
half-region and 25–75% at 150% pass; 35,446-frame cycle at 48 kHz with
zero repeated PCM difference, too-short region rejected and recovery.
Whole WAV 47,564-frame period remains exact. Core 24/24, focused 4/4.
Final real isolated OBS/Timeline 28/28 including 4 new region
preview/cancel/confirmation/period/restore checks; zero reported
leaks. Separate gain edit on an active prepared region not directly
exercised. Staged package and evidence Windows SSD:
loam-experiments/dspark-region-loop-20261213. Previous spectral/tempo
dialog interaction still open. No live install/push.
Next: exact beat-aligned prepared periods and Composer clip warp.

## 2026-12-13 — Install/push selected-region snapshot, then exact beat loops

User requested installation, push, then continuation. Snapshot 68e8351
was already on origin/main; verified git push up-to-date and exact
remote hash. Final configured CTest 132/133: retro-space-obs audio
and ramp assertions passed, then aborted in teardown with invalid
pointer. Isolated same-build rerun 1/1 passed; cause not established.
Prior package backed up and tar-compared on Windows SSD; installed
all 436 staged files and verified each digest; no OBS restart or
scene/config changes. Installed module SHA256:
c4ae5a37a78190d5f24bdf24e9a1140a3da30c3647674b964be50c998c0ec386.
Evidence/rollback under loam-experiments/dspark-region-loop-20261213.

Continuation: exact beat periods in Prepare loop region, 0/free or
1–32 beats, 20–480 BPM centi-BPM, explicit current Timeline BPM copy.
Nearest-sample cycle plus power-of-two 64–512 overlap (matching
comparison window), stretch selected region with exact ratio, reject
wrong output length or poor seam. Manual duration preserved while
ignored in beat mode; restore/assign/slice clear beat enable.
Fixed tempo, no live sync, no fractional-sample drift correction.
No new callback DSP or dependency. Existing budgets and 50–200%
ratio limits apply. RED source ignored beat settings, green 48000
samples for 2 beats at 120 BPM with zero captured repeat difference.
Core loop 29/29, focused CTest 4/4, real isolated OBS/Timeline 32/32
including Timeline BPM copy, cancel/confirm/period/restore, zero
reported leaks. Evidence Windows loam-experiments/dspark-beat-loop-20261213.
New work local only, not installed/pushed; full suite not rerun on
this new build. Next Composer clip warp and independent quantized
launching; earlier spectral and tempo dialog tests remain open.

## 2026-12-13 — Install/push exact beat loops, then Composer sampler warp

User requested install, push, then continue. Verified staged build ID
and native 32/32 receipt for 027a3f6. Verified rollback tar at
Windows loam-experiments/dspark-beat-loop-20261213/rollback.eNZ46m;
installed all 436 staged files and compared SHA256 digests.
Installed module SHA256:
f89ae5de036b6f7109cc0aa9a2014dbb893ee873936a4b20512668138d257113.
Guarded git push succeeded, remote main verified at 027a3f6.
No normal OBS launch/restart or scene/config changes. Serial full
133-test regression started on that exact original build; receipt
separate. New work uses an isolated Windows-drive build.

Composer/Sequencer sampler now has per-track pitch-preserving duration
50–200% in the existing waveform editor, draft Apply/Save semantics,
schema 11 for non-unity settings (1–10 default to 100%; unity keeps
existing schema selection). Original trim then shared offline DSPark
stretch at instrument construction, 16 MiB retained prepared PCM
limit per sample track, no DSP added to note render. Existing
pitch/transpose still changes speed; no ongoing tempo tracking,
independent clips, loop-seam preparation or musical listening claim.
RED missing duration setting; GREEN actual 9000-frame 150% trimmed
stereo sample at 48 kHz, 82 cycles, identical partitions, schema
round-trip and invalid-range rejection. Sequenced pattern and offline
WAV export PCM parity pass. Fresh isolated CMake native build,
final focused 12/12 including composer-obs native UI duration/draft
save, shape, MIDI import, CLAP song and all Sound Pad regressions.
Initial isolated run omitted CLAP probe/fixture; final run built them
and passed. Logs and build Windows loam-experiments/dspark-composer-warp-20261213.
Continuation local only, no installation/push, no full new-build
suite or cross-platform qualification. Next independent clip launch
grid, shared transport quantization and follow actions.

## 2026-12-13 — Sample-performance continuation reconciliation

Installed and published HyperDSP snapshot: 027a3f6.
Completed configured Linux regression: 133/133, 399.69 seconds.
Native OBS/Timeline qualification: 32/32.

Composer implementation checkpoint: 6bc64b8.
Focused regression: 12/12.
At the audit baseline, the working tree was clean and this
implementation commit was one commit ahead of origin/main.
The Composer continuation is not installed or published and has
not completed its own full configured regression.

Next objective:
Independent Composer track clip launching and scene grids,
using the established sample preparation and Timeline transport
contracts. Follow actions remain a subsequent explicit behavior.

Open qualification:
Spectral slicing and standalone tempo-matching native dialogs;
representative musical listening; physical MIDI hardware;
cross-platform and worst-case preparation performance.

Reference: [DSPark integration](docs/dspark-integration.md),
[YAWN integration](docs/yawn-integration.md), [CI](docs/ci.md)
and the project-local [sample performance skill](.agents/skills/hyperdsp-sample-performance/SKILL.md).
Skill behavioral activation cases are designed, not executed.
