# HyperDSP

Standalone deterministic audio effects, DSP plugin host and native music instruments/composition tools for OBS. HyperDSP is the audio counterpart to HyperShader, not a Live Latent Lab submodule.

## Current architecture

- `CMakeLists.txt` builds a C++20 OBS module. `src/plugin-main.cpp` registers the sources and filters; `src/engines/` and `src/framework/` hold reusable DSP and processing infrastructure beneath the OBS adapters. Shared effect metadata feeds native selectors, graph parameter validation, and the effect library. See [README](../README.md) and the [effect library contract](../docs/effect-library.md).
- The [effect graph](../docs/effect-graph.md) is a bounded, versioned serial/parallel graph with native effects, gain/weighted mixing, and locally cataloged LADSPA nodes. Prepare candidates off the real-time callback; reject invalid edits without displacing the accepted graph. Processing uses bounded, preallocated buffers. Alignment covers known fixed native latency, not arbitrary LADSPA latency or OBS-wide synchronization. LADSPA libraries execute trusted native code.
- The optional Qt 6/OBS frontend in `src/ui/` provides the [Effect Builder](../docs/effect-builder.md) and [standalone live analysis](../docs/filter-analysis.md). Drafts are separate from applied audio and require explicit Apply. Standalone analysis covers Dynamics, Multiband, Dynamic EQ, and Transient; the last three have interactive controls. DSP-only builds retain processing without the GUI. [Clock Sync](../docs/clock-sync.md) is standalone because it changes frame counts and timestamps.
- `src/interop/` consumes optional Sound confidence and Sight motion/hand data through versioned OBS procedures. See the [Sound](../docs/sound-interop.md) and [Sight](../docs/sight-interop.md) contracts. Keep producer access off the audio callback and preserve safe fallback when producers or fresh signals are unavailable.

- Sample performance uses the existing Sound Pad, Composer and Sequencer sources with bounded offline PCM preparation. DSPark-backed analysis, stretch and loop adapters live in `src/framework/dsp/`. Timeline remains the optional shared transport authority. See the [sample preparation contract](../docs/dspark-integration.md) and project-local [sample performance skill](../.agents/skills/hyperdsp-sample-performance/SKILL.md).

## CLAP qualification (2026-12-07)

- CLAP instrument patches (2026-12-08): scanned writable plain-value metadata drives a searchable per-track Patch dialog, with individual/default reset and draft Apply. Save/Play rebuilds with sparse overrides in schema 9; schema 8 remains for unedited synths. Validate against the actual plugin before processing, cap the editable inventory at 256, preserve values through transport reset and WAV render, clear overrides when switching instrument. Named reusable numeric presets are stored atomically under local config clap-presets with UUID filenames, scoped to exact plugin identity. Loading copies the patch into the dialog draft; songs are self-contained. Explicit native snapshots capture a fresh draft synth via bounded CLAP state streams on the lifecycle owner; 64 KiB per track, schema 10 (or 11 with non-unity sampler duration) and preset version 2, native state replaces numeric overrides. Restore before activation and revalidate layout/latency. Native effect graph draft snapshots are implemented; live GUI capture and automation remain separate.

- Sequenced CLAP instruments (2026-12-08): probe/scanner classify zero-input mono/stereo output descriptors with one compatible note input; latency is validated at activation. Channel rack Scan CLAP/Reload instruments exposes catalog entries, preserving path+descriptor identity in schema 8. Reuse the shared Linux lifecycle worker, Instrument interface, bounded CLAP/MIDI note events, transport reset, SongPlayer and mixer, MIDI/WAV exports. Geometry, piano roll and arrangement all share the player. External live MIDI-source integration and isolated native draft GUI editing are implemented; no live-instance GUI yet. Missing or incompatible synths stop preparation with a diagnostic; do not silently substitute an instrument. Stereo CLAP and mono MIDI fixtures plus real installed Nekobi/Kars PCM verified; installed Nekobi passed the Qt shape-obs fixture with 40,800 captured frames, and all 13 focused tests passed. See [CLAP instruments](../docs/song-composer.md#clap-instruments-linux).


- `hyperdsp-clap-probe` uses the pinned official CLAP 1.2.7 SDK to list descriptors, inspect buses and parameters, and execute a bounded offline PCM test with optional plain-value parameter event. The separate `scan-clap.py` discovers descriptors in per-library subprocesses and atomically writes a separate CLAP catalog. The initial Linux live effect graph backend is implemented; mono/stereo zero-latency sequenced instrument hosting is implemented. See [CLAP qualification](../docs/clap-qualification.md).
- Local Mint discovery found 212 descriptors across 37 libraries with zero probe failures. The installed DISTRHO 3 Band EQ processed 16,384 stereo frames; its master parameter at −6 dB reduced RMS from 0.08837557 to 0.04418778. The CMake CLAP ABI and scanner tests passed. Initial Linux live graph qualification now includes 59 inspected stereo and 43 mono descriptors, real OBS capture with the installed DISTRHO EQ at −6 dB, fixture graph/OBS/macro/failure recovery and Effect Builder Apply tests. No broad per-plugin real-time or cross-platform qualification yet.
- For live hosting preserve the existing graph control/audio ownership boundary. CLAP requires a stable main-thread owner per instance, explicit audio-thread lifecycle, a shared DSO registry with no init/deinit concurrent with other instances, callback/restart handling and latency/state/port contracts. The Linux live backend uses one shared lifecycle service and graph-owned serialized PCM calls with preallocated events/buffers; do not extend it to macOS/Windows without actual OS-main-thread dispatch. Runtime restart/error silences the node and surfaces status; explicit Apply rebuilds. Keep opaque state, GUI, MIDI/instruments and dynamic port work separate. Direct CLAP edits require Apply; macros are live. Draft Preview and A/B Audition now admit the same local CLAP catalog identities, use separate instances, reject processing/restart failures and preserve the live graph. Native/LADSPA policy is unchanged.

## Native instruments and composition (2026-12-07)

- [MIDI Instrument / Chip Lab](../docs/midi-instrument.md) shares the native instrument framework, 36 selectable chip modes, Bass Finger, optional local SoundFont runtime and catalog-approved Linux CLAP synths. Chip controls retain hardware-specific behavior; see [Chip Lab](../docs/chip-lab.md).
- [Sequencer and Song Composer](../docs/song-composer.md) are distinct audio source IDs, sharing the schema-6–11 SongPlayer and instrument engines. Sequencer owns the four-channel rack, eight patterns, piano roll, sampler, chord stacks, swing and mixer. Composer owns the 32-bar arrangement, song transport and exports. Explicit UUID-based import copies saved sequencer patterns/instruments/mix/tempo into the composer draft, preserving the arrangement; it is not a live link. Existing composer sources retain local pattern editing.
- Schema 11 persists non-unity sampler duration. Older song schemas default to unity, and the existing encoder selection remains for songs without the new setting. The sampler and Sound Pad share offline duration preparation; they do not yet share a clip grid or continuous transport-following warp engine.
- Shape sequencer: independent geometry-to-note generator and native Qt canvas tab, reusing the existing SongPlayer, pattern editor draft, MIDI/WAV export, and sequencer-to-composer transfer. One saved polygon per track/pattern, proportional bounded one-bar timing, turn-based scale degrees, optional pan, explicit Write notes then Save/Play. Non-default geometry selects schema 7 unless a later feature requires a higher schema; schema 6 remains the base format. Save/Reload, pattern copy/paste and composer import carry sketches without automatically changing notes; playback layout ignores geometry. No independent free-length loop scheduler or new source ID. See [Shape sequencer](../docs/song-composer.md#shape-sequencer).
- User wants these editors in native OBS Properties, with the sampler inline in the sequencer rather than a separate source or window. Qt host detection is guarded by a recognized native layout, source identity and property hint; native OK commits the draft, Cancel restores opening settings. Fallback editor available on unsupported hosts. No Aftermarket dependency or private OBS ABI linkage.
- Each source renders on its own worker. Keep musical timing and DSP off the UI/render callback. Live mixer updates preserve transport and independent draft edits. Legacy schema 1–5 songs remain readable. Local WAV assets stay at their original paths. MIDI/WAV export and optional local Songsee analysis use the same arrangement; analysis is offline, not a live control signal.
- Current priority is the FruityLoops-inspired composition workflow: expandable channels, independent polyphonic notes, richer arrangement/clip editing, sample library and slicing, per-channel effects and automation. Preserve the separate sequencer/composer workflow; avoid diverting into adjacent analysis tooling. See roadmap and feature requests.

## Hosted inventory and packaging (2026-12-15)

The exact hosted suite includes formula-curve and properties-refresh-obs:
130 Linux, 119 Windows, 120 macOS cases. Local optional Csound/Faust
fixtures raise the configured Linux count to 134. At 0b0cd08 the Linux
32.2 suite passed 130/130 but its archive gate omitted bundled
DSPark/NNComp/tinyexpr notices. Both archive and native staging gates
must retain exact inventory and byte checks. The corrected local
452-file package and eight focused tests passed; missing or changed
notice controls failed as required. Other hosted failures remain open;
see [CI evidence](../docs/ci.md#hosted-inventory-and-package-checkpoint-2026-12-15).
Do not weaken test thresholds or drop required fixtures to qualify a release.

## Current sample-performance qualification (2026-12-13)

Latest receipts are maintained in [docs/ci.md](../docs/ci.md#sample-performance-qualification-2026-12-13). The installed 027a3f6 snapshot passed 133/133 configured Linux tests; the subsequent 6bc64b8 Composer snapshot passed its 12-test focused matrix. These are distinct receipts.

## Current factory library and property lifecycle qualification (2026-12-14)

- Factory library at installed `0142eaa`: 28 bundled graph presets, nine Bass Finger programs, 521 chip/program combinations across 36 modes. Existing graph assets and in-range program indices preserved. See [preset guide](../docs/presets.md), [Bass Finger](../docs/bass-finger.md) and [Chip Lab](../docs/chip-lab.md). Neural Warmth Parallel requires 48 kHz; Spectral Shimmer Freeze and Mastering Glue Bus require stereo.
- Local FM library supports OPM/TFI/VGI and partial OPN2/OPM VGM/VGZ snapshots; atomic versioned local storage, exact native register deduplication, origin aliases, manual tags and favorites. No game data bundled. Dynamic register gestures and composer patch-library integration remain future work.
- MIDI Keyboard video source is a UUID-linked controller and visualizer of the existing audio instrument, not another synth. Uses native graphics/interaction and delivered-note snapshots, including the ALSA input route. Qt editor remains separate. Installed binary passed native OBS interaction, audio capture and OpenGL pixel readback.
- Property lifecycle fixes at `243e9ed` and `fe3b639`: Neural Audio uses frontend-owned modified-callback refreshes; Convolution, Csound, Faust and Graph send notifications through a bounded weak-source worker. Avoid inline property rebuilds from native UI update paths. Actual isolated OBS reproduced the prior Graph edit crash and passed after repair. Host-side defensive queuing remains separate.
- Verification is revision-specific: the earlier 22-graph package passed 134/134 configured Linux tests and installed graph fixture 22/22; later 28-graph and 521-combination inventories, patch-library persistence, VGM extraction and installed keyboard graphics/audio have targeted native evidence. See [CI evidence](../docs/ci.md). The pre-publication full Linux run at 0142eaa passed 133/134; the sole composer-obs failure passed a subsequent isolated rerun, with cause unestablished. Physical listening, hardware controllers, hosted CI and other-platform runtime qualification are separate.

## Historical local qualification (2026-12-07)

At a9245a7 the configured Linux Release suite passed 96/96, the isolated actual OBS frontend fixture passed 10/10 (including inline sampler, native OK/Cancel and transfer), and the installed libobs composer/sequencer audio fixture passed. Themed native interfaces were inspected. This is local evidence, not a new hosted cross-platform qualification. Earlier hosted CI results below are historical. No physical listening, live cross-source pattern synchronization or independent overlapping-note support is established.

## Verification and project authorities

- The [README](../README.md) owns build prerequisites and user workflows. On Linux, run `tests/verify.sh` for a fresh Debug CMake build and the configured CTest suite. `CMakeLists.txt` is the authority for test registration and feature gating, including optional Clock Sync and Qt tests. Use numerical DSP checks and real libobs capture for processing changes, and the Qt tests for frontend changes where enabled. Report desktop, hardware, listening, and real-time CPU qualification separately from automated results.
- The topic documents under `docs/` own subsystem contracts and verification details. [Roadmap](../docs/roadmap.md) owns project direction and pending capabilities. The ownership decision below, topic documents, and Git history retain existing rationale and historical verification evidence; use the Meristem decision and learning logs for new entries when warranted.

## Sidechain modulation (2026-11-27)

[Sidechain peak source ID 11](../docs/sidechain.md) appends to the shared route and graph schemas. Worker-attached capture taps publish bounded scalar peaks directly; no strong source ownership, no receiving-callback producer calls. Removal/destruction/expiry restore zero contribution. Shared route adapters and graph Builder support UUID selection; legacy Native/LADSPA, independent sidechain detector, deduplication and dedicated performance qualification remain follow-up tasks.

Sidechain UX direction: user wants setup to be dead simple and obvious even to someone comfortable with wiring. Prefer a named, directional connection and concrete quiet/loud outcomes over opaque signed depths or IDs. First slice adds shared native route summaries, Builder + Sidechain for existing macros and per-binding direction/value illustration (draft only); renames preserve UUID and missing sources remain explicit. User explicitly wants easy entry points with full professional editability, not hiding useful controls to look clean. The Builder's Lower volume when… appends ordinary graph gain/control/route objects without replacing the draft; direct dB-range edit updates the actual macro endpoint. Source 11 now exposes independent attack/release; all normal route/macro/node editors remain available. Next: live signal/contribution meters, optional visual control cables, sensitivity/threshold and no-existing-filter setup.

## Earlier qualification (2026-11-27)

The merged real-time refactor removes HyperDSP processing mutexes from all 15 adapters using bounded ownership handoff; telemetry is bounded and nonblocking for audio. Ordinary edits preserve state, structural replacement can reset it. [Profiling](../docs/realtime-profiling.md) records measured Linux callback allocation/timing and isolated mixer evidence. All eight hosted [CI targets](../docs/ci.md) passed 59 required cases and package verification at the final PR #2 head. Post-merge Apple Silicon Color fallback and LADSPA contention fixture corrections passed all eight native targets at 9026c97 in run 46092205201. Subsequent sidechain commits require their own qualification. This does not establish physical audio, live producer, extreme scheduling or native audition playback qualification. Historical milestones below are preserved as evidence, not current status.

## Open structural uncertainty

- The roadmap still calls for coordinated microphone DSP migration and installed OBS smoke tests. Repository build and test coverage do not establish the state of production OBS installations or live Sound/Sight deployments.

## Ownership boundary (2026-11-24)

- HyperDSP: conventional deterministic audio processing, programmable DSP, native audio effects and their controls.
- HyperShader: conventional deterministic video processing and shaders.
- Live Latent Lab.Sight: video/vision AI and ML, including inference and derived signals.
- Live Latent Lab.Sound: audio AI and ML, including inference and derived signals.
- Aftermarket: optional UI, mixer and routing integration; not a competing DSP engine.

HyperDSP and HyperShader can optionally consume signals from either Sight or Sound. AI-derived control data does not make the consuming effect an ML effect. No required model runtime, neural provider, or dependency on either Lab plugin; absent, disabled or stale signals must degrade safely.

Use existing versioned OBS procedure interfaces and stable source UUIDs where applicable, rather than a new broker by default. Discover/read on the control or worker thread, publish bounded validated parameter snapshots to the audio callback; no model execution, blocking IPC, discovery or allocation in the callback. Keep missing input policy explicit per effect. Signal-driven processing is deterministic conditional on the audio and control inputs; this does not imply neural upstream results are reproducible.

## Historical implementation and verification notes

These entries describe successive milestones. Limitations and “next” items reflect their point in history and may be superseded by later entries or current source. Test results here are historical, not a fresh verification run.

At the initial milestone, HyperShader had an optional Sight client and Sound published versioned procedures; HyperDSP had not yet added its own client. Mic DSP was ported and verified in isolation and alongside YAMNet-only Sound; full migration and install remained outstanding.

First native host: LADSPA, verified against the installed SDK amplifier through actual libobs stereo capture, including stereo and duplicated mono instances, live parameter updates and dry failure. No neural dependencies. JSFX candidate YSFX was fetched for inspection only; Apache-2.0 vs inherited GPL-2.0 compatibility is unresolved.

LADSPA discovery now uses an explicit separate-process probe per library, atomic user JSON catalog, and native OBS search/category/effect controls. Catalog selection and default reset verified through real libobs audio capture. Local scan: 273 eligible descriptors across 215 libraries, zero failed probes; this does not qualify every effect. No GUI visual smoke or live installation yet.

LADSPA now uses backend-independent MixSettings for linear wet/dry and ±24 dB input/output gain. Defaults preserve prior effects. Failed/unavailable effect leaves original audio untouched; nonfinite wet samples fall back to dry. Actual OBS tests cover mix and trims. No latency compensation or parameter ramps yet. Sound v1 declaration and docs inspected; reads stay on control/worker paths. API Documentation Checker did not evaluate native OBS procedures (zero items); do not claim contract coverage from it.

MixModulator now provides shared sample-clocked sine LFO for wet/dry and output amplitude, 10 ms linear ramps for mix/gain/depth, and preallocated per-sample mix frames shared across voices. Core phase/ramp tests and actual OBS 2 Hz stereo tremolo test pass; no model dependencies. Native port modulation, external signals, envelopes and latency alignment remain outstanding.

Native HyperDSP Filter registered independently from LADSPA. TPT SVF modes, fractional comb, 12–48 dB/oct cascades, mixer, LFO (4 waveforms), linked peak-envelope follower, one modulation destination (frequency/Q/EQ gain/mix/output), smoothing and per-channel state. Numerical response and actual OBS audio verified, including envelope auto-wah. See docs/roadmap.md for preserved broader suggestions; not all implemented. Full production install, external signal binding, arbitrary modulation matrix and additional plugin formats remain pending.

Optional normalized Butterworth alignment added for 2/4/6/8-pole low/high-pass; stage Q and prewarped response independently evaluated using Wolfram Language. Numerical response matches reference and real OBS alignment switch is verified. Existing resonant default preserved. Q is ignored in fixed alignment; topology changes reset state. See docs/filter-math.md.

Reusable BandEnergy detector and native modulation bindings added: bass/mid/treble at fixed 250/2500 Hz crossovers, 24 dB/oct detector edges, linked maximum channel power, asymmetric attack/release and ±24 dB sensitivity. Core tested at 44.1/48/96 kHz with phase-opposed stereo; real OBS capture verifies bass and treble response and rejection after release settles. No LADSPA band bindings or external producers yet.

LADSPA reactive routing added using shared BandEnergy and reusable ReactiveSource (four LFO shapes, envelope, three bands). Signed parameter-unit amount; mix/output sample-clocked, continuous port modulation averaged per <=64-sample run. Port binding identity includes path/label/index and does not retarget on effect change. Real OBS SDK amplifier test verifies gain modulation, rejection, stale destination, output modulation and disable; old LFO retained. No general matrix or Sight/Sound bindings yet.

LADSPA matrix now supports four independent reactive slots, summing same-destination contributions before bounds, independent sources, signed amounts and stable effect-specific identities. First-slot saved keys retained; other slots default off. Real OBS SDK amplifier regression verifies simultaneous plugin-port and output modulation, additive same-port routes, cancellation by fourth route, disable/restoration and existing behavior. Native filter matrix and external signals remain pending.

Shared ModulationMatrix now owns four independent source states, signed depth ramps and sparse destination contributions for native filters and LADSPA. Native filters have four routes, with original first-slot keys preserved and extras default off. Backend-specific parameter bounds and LADSPA sub-block averaging retained. Native source changes reset state and disabled routes stop immediately. Core tests and real OBS native/LADSPA multi-route capture verify summation, cancellation and restoration. No external signals or new host formats yet.

Optional Sound category confidence source added to all four native/LADSPA routes. Existing v1 category stream with stable parent/filter UUID, worker-side reads, atomic timestamped score, 500 ms consumer expiry, 10 ms external ramps. Contract fixture through actual libobs verifies native and LADSPA audio, disabled/detached/missing/slow producer fallback and recovery. Actual neural model and installed frontend not yet tested; serial worker can be delayed by blocking producer. See docs/sound-interop.md.

Shared external adapter now supports Sight motion energy, hand X/Y and pinch closeness (source IDs 7–10) on all native/LADSPA routes. Motion uses parent/filter UUID; tracking uses Sight named hand channels with inventory uniqueness/enabled validation. Current producer pinch is closeness, not distance. Both wire headers copied unchanged from Sight d140d38. Actual libobs contract fixtures verify audio routing, invalid ABI/dimensions, ambiguous/absent/detached producers and picker. Live models/frontend/GPU lifecycle/CPU overhead unqualified. See docs/sight-interop.md.

Future direction proposed by user: Effect Builder dock analogous to HyperShader Shader Builder. Preserve native DSP expansion and optional neural signal boundaries; build validated reusable effect graph and parameter metadata before UI. See docs/effect-builder.md. No dock implementation yet.

Native HyperDSP Dynamics added: linked compressor, downward expander, noise gate (hold/hysteresis), sample-peak limiter, bypass, shared mix/gain and four modulation routes including optional Sight/Sound. Reusable OBS route property helper for future effects. Core curves/transients/gate behavior and real libobs stereo plus Sound contract fixture verified. Limiter wet branch only, no lookahead/true peak or guaranteed safety under callback bypass. See docs/dynamics.md. Next native saturation/time effects.

Native HyperDSP Color adds tanh saturation, cubic/hard clipping, triangle fold, signed 2–16 bit quantization and 1–64 sample hold; optional 2×/4× filtered FIR oversampling with 24-sample aligned dry path. Shared four routes, optional Sight/Sound, reusable OBS route properties. Core alias bin reduction, alignment, block continuity and actual OBS stereo/fixture tests verified. No scene-wide latency compensation, live CPU profile or GUI/install yet. See docs/color.md. Next delay/modulated time effects.

Native HyperDSP Time adds delay/echo, stereo ping-pong, two-tap chorus, flanger and vibrato with shared FractionalDelay, signed feedback/damping and four modulation routes. Storage prepared per actual channels/rate, 2-second maximum. Core impulse, fractional, block continuity and max delay tests; real libobs all modes and Sound fixture verified. No tempo sync, crossfaded retiming, live CPU or GUI/install qualification. See docs/time-effects.md. Next phaser/reverb.

Native HyperDSP Space adds 2–12-stage phaser and four-line Hadamard feedback-network reverb per channel pair, independent input diffusion, pre-delay, nominal RT60, damping, size and width. FractionalDelay extracted into reusable header with smaller prepared storage. Shared four routes and optional Sight/Sound. Core notch, magnitude, impulse/decay/damping/width/partition tests and actual libobs stereo/Sound fixture verified. No live CPU profile, smoother room retiming, convolution or GUI/install qualification. See docs/space-effects.md.

Native HyperDSP Spectral adds FFT gate, phase-advancing freeze, temporal magnitude smear; fixed 1024/256 Hann WOLA and 1024-sample aligned dry path. Shared FFT plan and four routes incl optional Sight/Sound. Core reconstruction, gate separation, freeze/off-bin sustain, smear, partition tests and actual libobs stereo/Sound fixture verified. No global latency compensation, adaptive noise profile, pitch shift or installed/live CPU qualification. See docs/spectral-effects.md.

Spectral modes extended with peak-region phase-vocoder pitch (+/-24 semitones) and additive frequency shift (+/-5000 Hz), existing fixed 1024/256 WOLA latency and four routes, saved mode/destination IDs appended. Core multi-rate off-bin tones, harmonic ratios/spacing, boundary rejection, unity, partition and proportional stereo verified; actual libobs capture and Sound fixture modulation/fallback passed. Amplitude coloration, peak/transient artifacts and formant preservation remain limitations. See docs/spectral-effects.md.

Native HyperDSP Formant adds three parallel normalized SVF resonators, illustrative A/E/I/O/U profiles and log-frequency/bandwidth/dB morphing, custom centers/widths/gains, global resonance shift and four shared routes including individual offsets/gains. No fixed buffering latency, static coefficient cache. Core multi-rate response, width/gain, morph, routes, partition/extreme input and actual libobs Sound fixture midpoint/full/fallback verified. Creative resonance shaping only, not formant extraction/preservation, measured vocal model or installed/listening/CPU qualification. See docs/formant-effects.md.

User wants easy external effect discovery. Added explicit asynchronous LADSPA scan/reload from OBS properties, LADSPA_PATH and per-user/multiarch discovery, tokenized metadata search, package recommendations and official collection URL buttons. Actual libobs callback and real SDK scanner tests; no automatic download/install, only trusted library probing. Eventual unified installed/native/community/upstream library direction preserved in docs/effect-builder.md. See docs/external-effects.md.

Unified effect library metadata: 38 native non-bypass modes across eight filter families drive real OBS selector labels and IDs; merge scanned LADSPA entries with metadata-only eligibility, shared token search, installed hyperdsp-effects CLI and schema-1 JSON. Actual libobs registry parity and SDK catalog/CLI tests verified. Local LADSPA paths are not portable identities. No graph, graphical unified library, parameter schema, favorites or acquisition yet. See docs/effect-library.md.

Initial HyperDSP Graph: schema-1 bounded DAG with weighted edges, all 10 native Color/Spectral modes plus gain, topo validation, fixed-latency edge alignment, preallocated 256-frame chunks, actual OBS JSON filter and invalid-candidate retention in current session. Shared typed Color/Spectral parameter definitions drive OBS properties/defaults/read, graph validation and CLI graph_supported/parameters metadata. Core cancellation/1048-sample alignment/partition/rejection and actual libobs serial/parallel/invalid JSON/fallback tests pass. Jansson dev dependency; no persisted last-good recovery, crossfade, OBS-wide alignment, graph modulation/sidechains, other backends or dock yet. See docs/effect-graph.md.

Graph expanded to all 38 native modes (eight families) plus gain. Shared base float schemas drive OBS, validation and CLI; discrete choices validated, short-delay mode-specific defaults and bounds; 24 parameter keys per node to accommodate full custom formant. Core all 28 new mode processing/partition/isolation tests; linked dynamics and intentional stereo ping-pong/reverb, actual OBS mixed chain. External LADSPA graph nodes, graph modulation, durable fallback, crossfade, UI and live resource profiling remain. See docs/effect-graph.md.

LADSPA graph nodes share the extracted LadspaEngine and hint resolution with standalone hosting. Explicit local scanned identity admission, live port validation, mono/stereo layout, wet/dry and trim; scanner exports raw control hints, CLI rate-aware parameters and completeness/unknown-latency flags. Core SDK amp serial/parallel/native cancellation and actual OBS capture/rejected-edit retention verified. Graph external latency is unknown/uncompensated, native libraries trusted not sandboxed; portable IDs, graph modulation, more formats and dock remain.

Graph exposed controls: optional schema-1 controls array (8 normalized macros/32 unique bindings), endpoint validation against actual native schemas and LADSPA live port hints; defaults/overrides resolved on preparation, in-place updates without graph rebuild, gain ramp and existing DSP smoothing. OBS graph_control_<id> generated sliders persist user values; stable IDs intentional. Core multi-target/rollback/delay-preservation and SDK port mapping plus actual OBS slider/capture and two installed JSON examples verified. Graph audio-rate modulation, visual preset browser, durable last-good recovery and live glitch/CPU tests remain.

Installation safety: standalone microphone OBS ID changed to hyperdsp_mic_filter; existing graph family IDs and settings remain stable. Installed Sound still owns historical mic_modeler_filter; no scene migration or Sound changes performed.

Graph macro modulation: optional routes array, four shared modulation matrix slots, linked raw graph input detection, 64-sample persistent control quantum, in-place mapped engine updates, separate manual base, optional Sound/Sight worker subscriptions swapped with accepted graph. Core LFO/envelope/external and partition checks and actual libobs contract fixture Sound/Sight fallback tests passed. No visual route editor or CPU qualification.

Persistent graph recovery via OBS save callback: graph_last_good schema 1 stores accepted JSON plus manual macro base values; draft attempted first on creation, fallback revalidates all dependencies and controls, invalid backup retained with dry output. Explicit Restore working graph button updates draft and values without rebuilding unchanged graph. Real libobs save/JSON roundtrip/recreate/audio and property callback regression; no forced autosave, DSP history, rendered GUI or full scene restart proof.

Initial Effect Builder dock implemented with optional native Qt6 Widgets/OBS frontend API, deferred registration, compact dark graph canvas, searchable cached native/LADSPA inventory with shared CLI parameter metadata, weighted input/output inspector, import/export and explicit validated apply procedure to an existing selected Graph filter. Qt widget test against actual libobs module and isolated OBS startup registration passed; inspected rendered widget. No drag-to-connect, macro/route authoring, unsaved draft autosave or preview. DSP-only option retained. No live install/push this turn. See docs/effect-builder.md.

Effect Builder direct canvas editing: draggable nodes/endpoints with session-local positions, live cable redraw, drag from output to input including output reroute, selection/Delete/context disconnect, cycle/duplicate/limit checks and last input protection. Inspector remains available. Real Qt viewport gesture regression including rejected disconnected draft and untouched live filter; rendered screenshot inspected. No persistent layout metadata or arbitrary node deletion yet.

Effect Builder theme correction: removed fixed dock/widget QSS; inherit OBS styling, derive custom graphics from host QPalette with contrast correction and dashed inverted cables. Live palette/style and OBS theme events recolor existing scene items without resetting draft/layout. Two contrasting custom palettes verified in Qt widget test. Full desktop Colorway switching not yet verified.

Controls tab authoring: named normalized macros with fresh stable IDs, numeric cross-node targets from shared bindable metadata, editable endpoint ranges, duplicate/choice/integer exclusion, binding deletion and route-referenced control protection. Draft-only until production apply; actual widget test verifies native generated slider. Dedicated modulation editor remains next.

Clock Sync standalone utility (hyperdsp_clock_sync_filter): independent bounded PI controller + system libsamplerate, source or OBS arrival clock, 50–2000 ppm limit, three sinc qualities, discontinuity relocking, output sample-count timestamp continuity, atomic diagnostic snapshots. Not a fixed-frame graph node. Synthetic ±400 ppm/zero, variable 44.1 kHz packets, limit and real libobs downstream capture passed. Inspired by norihiro/obs-async-audio-filter; no upstream source copied. Real hardware/arrival jitter/CPU qualification remains. Builder modulation editor remains next.

Effect Builder Modulation tab: four draft routes targeting stable macro IDs; all ten existing source types, signed amount, source-specific LFO/detector controls, shared Sound/Sight channel discovery/refresh, unavailable saved identity preservation and domain-switch clearing. Real Qt/OBS graph transaction test with Sound/Sight fixtures, limit/rejection/removal and source-dependent row geometry; normal/narrow render inspected. Theme inherited, no fixed colors. Not canvas modulation cables or live signal meters. No install/push.

Live Monitor tab: versioned graph monitor procedure, paired channel-1 1024-sample windows, one-second capture lease and 500ms freshness, separate audio try-lock publication, generation invalidation, UI-thread FFT/20Hz polling only when visible, palette-derived plots and base/effective macro values. Actual libobs 1.5kHz -6dB and reactive .5→.75 checks, deterministic lease and Qt live/stale test; normal/narrow screenshots inspected. No physical device benchmark, per-route meters, draft preview or frequency-response estimate. No install/push.

Isolated Preview tab: shared graph JSON parser, fresh native PreparedGraph on worker, 0.5s synthetic tone and channel-1 waveform/spectrum/RMS/peak, stationary gain/filter-only 32768-sample impulse FFT response and truncation heuristic. Draft defaults, external routes zero, LADSPA rejected before loading, silent/no live settings writes, stale invalidation and palette-aware plotting. Core and Qt production widget regression passed; rendered response and tone inspected. Audible audition, phase and other family response qualification remain.

Audition tab: separate native graph render with sine/pink/sweep and local bounded PCM16 WAV, known latency compensated, shared playback attenuation and -12dBFS digital sample peak cap, explicit PulseAudio/PipeWire sink selection via pactl/paplay QProcess, hide/stop/stale invalidation. Actual widget file chooser + null sink playback checks; no OBS audio source creation or live settings writes. Desktop capture may capture the chosen device; no acoustic safety or physical playback claim. No install/push.

Effect Builder persistence: versioned separate editor documents with bounded graph/layout, atomic QSaveFile writes, 500ms changed-only autosave and close flush; recover without target selection (even Refresh), one previous-draft slot on explicit replacement, bundled examples and named UUID local presets, corrupt recovery preserved and archived on explicit New draft. Qt widget restart/drag/preset/new/previous/corrupt recovery tests and isolated storage regression passed. Plain DSP JSON unchanged; no multi-document history, layout export or preset management UI. No install/push.

Bundled preset expansion: eight new native-only graphs (Voice Foundation, Parallel Punch, Radio Transmission, Tape Echo, Envelope Wah, Rhythmic Pulse, Spectral Dream, Stereo Chorus), ten total. New chains end in full-wet sample-peak limiters. Shared graph-presets test covers actual OBS apply/monitor, all macro endpoint output differences, mono/stereo 44.1/48/96 kHz, reactive movement, and audition rendering. Voice cleanup stimulus needs sustained quiet interval for detector release. Builder title-cases bundled names, shows macro/route tooltips, tests loading Envelope Wah without live settings change. No physical listening/CPU benchmark, install or push.

Multiband: reusable ThreeBandCrossover using existing TPT Butterworth sections and upper-edge all-pass alignment; three linked-channel Dynamics compressors, phase-matched internal wet/dry, standalone hyperdsp_multiband_filter and graph native ID :1; 39 modes / nine families. Crossovers base-only, reset on standalone change, zero fixed latency is not zero phase. Core recombination and band isolation, real OBS graph/standalone parity and macro test passed. No dedicated standalone reactive routes or meters yet; graph macros supported. No install/push.

Stereo: shared zero-buffer Stereo mid/side matrix with width 0–2, balance, independent mid/side gain and mix/trim, 10ms ramps. Standalone hyperdsp_stereo_filter and graph :1; stereo-only, standalone bypass on other layouts, graph rejects, registry marks incompatible. Output StereoAnalysis 250ms weighted cross-power, mono fold loss, side fraction; atomic standalone status procedure/manual refresh with stale/disabled rejection. Real OBS wide/mono and graph macro parity, core exact partition and registry/CLI tests. 40 modes/10 families. Graph monitor still channel 1; no vectorscope, standalone routes or listening/CPU test. No install/push.

Transient: shared native Transient engine, fast peak + slower envelope contrast, independent signed ±12dB attack/sustain and rise/fall contour times, linked 1–8ch, 10ms gain/mix ramps, no fixed latency or limiter. Standalone hyperdsp_transient_filter and graph :1; seven bindable parameters, 41 modes/11 families. Core stepped/impulse/steady-tone/partition tests plus actual libobs standalone/graph/slider/bypass pass. Sustain targets decays, stationary signal tends neutral; periodic residual ripple. No standalone routes, frequency-selective shaping, physical listening or CPU benchmark. No install/push.

Three-band Transient: same hyperdsp_transient_filter standalone mode2 and graph :2 (mode1 retained), six signed band gains, shared contour times/mix, fixed crossover base params. Extracted ThreeBandBank and crossover into three_band.hpp for both compressor and transient; original compressor path regression unchanged. Mode-dependent OBS property visibility, saved mode gains retained, state reset on mode/crossover edits. Five-rate recombination, all three band contour response, mix=0 phase reference, bypass, partition, actual OBS standalone/graph/slider/mode switch and registry tests passed. 42 modes/11 families. No install/push; dynamic EQ/de-essing next.

Dynamic EQ: native standalone hyperdsp_dynamic_eq_filter and graph :1. Shared SVF constant-Q unity-center bandpass plus existing soft-knee compressor curve, signed dynamic gain via bandpass summation; linked peak detection, attack/release and 11 bindable params. 43 native modes/12 families, eleven bundled presets incl Vocal De Esser (6.5kHz, -9dB default, limiter and 3 macros). Five-rate test, simultaneous 180Hz/6.5kHz separation (-.000642/-8.99995dB), release, partition, real libobs attenuation/boost/bypass/graph slider parity, preset suite and registry pass. Off-center response differs from gain-dependent peak EQ, no external sidechain/listening/CPU benchmark. No install/push.

Live analysis slice: GraphMonitorFrameV2 nests unchanged V1 signal record plus stereo paired right samples; v1 proc retained, v2 proc same lease/epoch and try-lock snapshots; two-channel only, resets partial window on layout change. UI Monitor adds theme-palette vectorscope (input larger/output smaller dots), output short-window cross-power/mono fold/side fraction and channel-1 observed spectral difference masked quiet bins (not transfer function), same stale clearing. Real OBS and Qt tests passed before final full regression. Per-node gain reduction, actual dynamic EQ response and band telemetry remain next; no install/push.

Node telemetry: V3 snapshot embeds unchanged V2, bounded 16-node engine states sampled after host block only under existing lease. Dynamics internal smoothed reduction (excludes makeup, wet/dry, final limiter ceiling clamp), held detector peak; multiband independent detector/reduction and crossover values; Dynamic EQ actual smoothed gain, current frequency/Q and detector peak, analytic frozen wet response excluding mix/trim. Monitor Node activity selector for supported applied nodes, palette-aware plots, stale clearing. Actual OBS measured EQ -8.99995, compressor -16.5263, mid -15.7453 dB. No per-sample telemetry overhead or new locks, standalone plots/transient telemetry and worst-case performance still outstanding.

Standalone analysis: shared NodeAnalysisPlot + telemetry extractors, FilterTelemetryFrame v1 proc for Dynamics/Multiband/Dynamic EQ, lease 1s freshness 500ms, separate try-lock publication only after active processed blocks. Native Open live analysis button under optional Qt frontend opens modeless exact-instance dialog, duplicate opening raises existing, weak source lifetime and frontend/module exit cleanup, hide stops polling. Existing graph V3 unchanged. Qt/libobs verified button path, live measured gains, size/bypass/disabled/stale/source lifecycle, narrow renders. DSP-only proc without GUI. No install/push; physical GUI session and CPU profiling still outstanding.

Interactive Dynamic EQ standalone: NodeAnalysisPlot optional editor (graph read-only), dashed configured limit/solid live response, drag hollow handle log-frequency + signed gain limit, wheel Q, accessible numeric controls. Existing OBS settings authority, partial changed-field updates coalesced 33ms, final flush and property refresh, external edits reflected, works without fresh audio. Focus-only sync bug caught by real Qt test and fixed by preserving actively modified text rather than all focused fields. Real libobs tests drag before release, wheel, numeric DSP gain -12dB, external and stale edit. No install/push; actual desktop native property synchronization not qualified.
Keyboard regression also caught Qt Close auto-default on Enter; disabled auto-default and verified numeric Enter commits without destroying dialog.

Multiband editor: standalone analysis adds palette-aware log-frequency region map and draggable crossover boundaries, release-only commits to avoid repeated resets, cancel on hide, region/combo band selection and schema-driven threshold/ratio/makeup. Native changed-field updates, active numeric entry committed to previous band before selection, external sync. Real OBS/Qt test measured 250 Hz unchanged during drag then 402 Hz, ratio1 neutral and ratio4 -15.7453 dB, verifies isolation and cancelled drag. Narrow geometry tests caught Qt word-wrap minimum-size overlap; resolved with short single-line hint and explicit two-line footer; inspected 360 px render. Graph read-only and three-band transient editor remain outstanding. No install/push.

Transient analysis/editor: retained last processed sample contrast/gain, new appended TelemetryKind values for broadband and band transient without snapshot layout change. Native proc/button shares FilterTelemetry; graph node selector and plot support both. Template BandEditor shares existing compressor crossover/selection/commit behavior with transient, mode guards prevent inactive writes; broadband attack/sustain and shared timing controls in both modes. OBS/Qt verified mid decay -10.4456dB with -12 setting then +5.19645dB with +6, high crossover 2500 until release then 3962, mode/setting isolation, bypass, lifecycle, narrow 360px render. Real graph monitor onset +3.62636/+3.77487dB broad/mid, decay -10.4667/-10.4456dB; duplicate unchanged-graph test setup fixed. Last-sample state, not peak hold/RMS, short transients may be missed. No install/push, desktop property sync/listening/CPU remain outstanding.

## Live graph A/B control transitions (2026-11-30)

Same-graph macro targets can be transitioned over 0–10000 processed
audio milliseconds via the native properties; 64-sample control updates,
existing engine smoothing, no graph replacement. Session-local Capture/
Recall A/B snapshots store accepted targets, invalidate on graph
replacement and do not persist across source recreation. Existing
reactive offsets and latest-wins control handoff preserved. See
docs/effect-graph.md. RED native A/B regression lacked buttons; GREEN
real libobs 500 ms recall A/B, measured RMS endpoints .0178462/.282843
and intermediate .230863. Unit 100 ms ramp exact across 1/317-sample
partitions, retarget and concurrent modulation; delayed impulse
preserved .501187 at 4800 samples. Seven surrounding graph CTests and
native graph-obs passed. Isolated DSP-only build (concurrent unrelated
Builder edits excluded); no full-suite/physical listening/cross-platform
qualification or live install/push. Arbitrary structural preset
crossfade remains separate pending work.

## Persistent A/B and latency-aligned structural transitions (2026-11-30)

Supersedes session-only A/B scope: each slot now stores complete graph
definition and accepted macro targets with the OBS filter, survives save
and recreation, supports explicit clear and revalidates through normal
admission on recall. Separate same-graph control and structural graph
durations. Optional 0–16384 sample fixed output budget aligns known
native latencies before performance; budget/format change resets state.
Different/unknown latency without compatible budget rejects fade.
Previous and replacement graphs process the same input, warm up known
latency then linear sample-clocked crossfade. A pending structural fade
rejects another; zero duration explicitly replaces. Existing polling
worker releases old state after audio lease ends or cancellation.
RED save/recreate and structural RMS regression failed; GREEN real
libobs persistent A/B .141757/.282843 RMS, structural old .0710469,
early .0848672, final .282843; exact non-periodic waveform alignment
max error 2.98023e-8 at 1/777-sample partitions. Focused 3/3 native/core
tests passed. No arbitrary LADSPA latency inference, deadline bound,
global timestamp compensation, or physical listening guarantee.

### Recovery budget follow-through

Save accepted fixed output latency separately alongside schema-1 recovery
record, validate before graph preparation admission, restore accepted
budget with accepted graph, preserve rejected draft. RED rejected budget
recreation unexpectedly yielded dry .282843 RMS; GREEN retains and
recovers .141757 RMS, explicit Restore reinstates accepted 512 samples.
Persistent clear survives save/recreate. Builder validation now also
checks structural transition compatibility without publishing.

## Native live preset actions (2026-11-30)

Stable recall_a/recall_b procedures reuse the same validated A/B recall
transaction as property buttons; no capture/clear action, no implicit
completion acknowledgement. Reject absent slot, disabled/removed filter,
incompatible or pending structural fade. Control/UI path only. Timeline
and Aftermarket now enumerate private filters through public parent
scope. Actual cross-repo integration using production consumer code and
real HyperDSP/libobs audio: Timeline A RMS .0710469, Aftermarket B
.282843, serialized source/filter recreation restored Timeline A
.0710469; detachment invalidated both old bindings. Optional local
tests/verify-source-action-interop.sh records this regression without
adding sibling repo build dependencies. Native graph/ladspa/recovery
focused CTests 4/4. Existing Builder working tree excluded from commit.

## Higher-resolution physical speech and pitch contours (2026-11-30)

Optional measured_high_resolution profile: shared power-normalized
40-section oral/28-section nasal solver at 80 kHz, existing MRI anchor
area functions reduced to 40, other areas piecewise expanded; fixed
nominal length preserved. Distance-normalized propagation loss, scaled
noise/derivative, centered 127-tap antialias FIR to 20 kHz PCM. Original
two profiles byte-identical across eight representative legacy renders
against previous compiled source. Actual acoustic peaks IY 215/2400/3445,
AA 820/1210/2885, UW 380/925/2725 Hz. Mean relative formant error coarse
10.46%, high-resolution 10.92%; AA improves, aggregate does not. No
measured-length or historical identity claim. Manual PHONE:ms:startHz:endHz
scores provide phase-continuous linear-Hz pitch contours; three-field
syntax preserved. All native tract render stages check current generation
at bounded sample intervals; cancelled output leaves cache intact.
RED missing high-resolution/cancellation APIs, then rejected four-field
score; GREEN actual libobs manual/text playback and three-profile
rising/falling pitch periodicity >.98 at reference windows, bounded
cancel/invalid score regression. ASan/UBSan all 34 phones and nine-second
score, decimation cancellation; legacy comparison exact. Further measured
lengths, lateral geometry, acoustic boundaries, visual editor, dynamic
text triggers, additional historical engines, SAM safety and listening
qualification remain open. See docs/retro-speech.md.

## Physical voice shaping (2026-11-30)

Six opt-in native Retro Speech settings apply to all three physical
profiles in manual/text/sequence requests; no changed defaults or
other-engine behavior. Global tract length 14–22 cm changes propagation
clock round(c N/L); cumulative duration rounding and centered fractional
windowed-sinc resampling maintain 20 kHz PCM and intended pitch.
Uniform tube measured 610/500/390 Hz at 14/17.15/22 cm. Open quotient
30–85%, independently seeded gated aspiration, velum scaling 0–200%.
Optional heuristic one-pole aperture-dependent reflection; fixed-area
gain bounded, no time-varying passivity proof. Reflection magnitude
5 cm² at 200 Hz .919028 / 6 kHz .54313; .2 cm² at 6 kHz .893719.
Optional equivalent parallel lateral tube for L with near-closed tongue
section and two three-port junctions. Actual occluded-tube mouth
impulse energy .241397 -> 1.2552, nasal output zero; no measured
lateral anatomy claim. RED missing APIs, GREEN core and libobs
manual/text combined-settings playback. Fifteen default scores byte
exact against preceding compiled source; standalone ASan/UBSan
all 34 phones x 18 extreme combinations and max nine-second score
passed, cancellation/rejected output preserved. No demonstrated
intelligibility or historical fidelity improvement. Future work:
speaker-specific measured geometry, refined acoustic boundaries and
articulation, visual phoneme editor, text-input triggers, additional
historical engines, SAM safety and listening. See docs/retro-speech.md.

## Effect Builder direct attachment (2026-12-07)

Suite UX FP-04: Attach graph menu lists existing audio input sources,
rechecks the parent UUID, creates uniquely named empty HyperDSP Graph
filters and selects the exact parent/filter UUID without applying or
replacing the draft. Existing default unity graph/zero latency and explicit
Apply boundary retained. New visible-only one-second inventory refresh
preserves selected UUID, avoids unchanged list rebuild, and requires
explicit target selection after removal. No native undo for attachment;
remove through OBS Filters. RED production-module widget regression
missing Attach action; GREEN actual module and widget rebuilt and
effect-builder CTest passed, including empty graph, retained draft,
explicit Apply, second distinct attachment, and removal without retarget.
Seven additional rebuilt/current graph, storage and Chip Lab CTests
passed. The attempted 94-test run was stopped after detecting stale test
executables; the initially failing chip-obs passed after recompilation.
No full freshly built suite qualification claimed.
No production install, publication, actual desktop interaction or
broadcast-session qualification. Unrelated pre-existing retro/package
edits are outside this checkpoint. See docs/effect-builder.md.

## Opus Lab bypass and nominal delay visibility (2026-12-07)

Suite UX FP-06/13 partial: native Properties runtime snapshot and explicit
refresh, plus additive hyperdsp_opus_lab_status_v1. Prepared rate/channels,
mode and nominal delay distinct from last observed block state/delay;
unsupported format is explicit bypass, new generation waiting until
consumed, preparation rejection reported separately. One packed lock-free
atomic observation in audio callback; no new control mutex, allocation,
logging or property updates in callback. Existing DSP/timing semantics and
legacy procedures retained. RED actual module missing status/refresh.
GREEN rebuilt all nine Opus CTests, including five actual OBS paths:
48 kHz synchronous/worker/DRED and unsupported 44.1 kHz mono/48 kHz 5.1.
Bypass tests verify output audio arrives, zero codec counters/delay,
correct prepared format and actual observed block. Nominal delays
46.5/86.5/126.5 ms in tested modes; not measured end-to-end A/V latency.
No continuous activity/disabled-filter monitor or live desktop GUI
qualification, no full 96-test suite rerun. Existing unrelated retro
runtime/package changes excluded. No live install/push.

## Effect Builder accepted graph status (2026-12-07)

Suite UX FP-06/13: additive graph_status_v1 reads accepted graph definition,
budget-derived latency/rate, external latency knowledge, saved divergence,
last filter error, structural audio revision and transition status via
existing control metadata. Try-lock reports unavailable on contention.
Builder readout separately reports draft match/not applied/rejected for
the selected UUID and accepted nominal delay; visible-only refresh uses
existing target timer. Native filter JSON description shows accepted delay
even when an error is present. No audio callback changes or auto-restore.
RED widget regression missing status; GREEN actual module and Qt widget
plus actual recovery audio regression (rejected 256-sample budget retains
512 samples at 48 kHz, including save/recreation). Six additional graph
core/OBS/modulation/control/preset/storage tests passed; 8/8 focused total.
No full-suite rerun, live desktop layout or A/V compensation qualification.
Unrelated existing retro/package edits preserved; no install/push.

## Effect Builder live editing pause/resume (2026-12-07)

Suite UX FP-07: globally visible Live parameters control distinguishes
draft-only, armed and paused/resume-on-Apply modes. Non-live edits stop
queued patches and discard the live baseline, preserving explicit resume
intent until a successful Apply to the same target. The existing read-only
patch admission check gates resumption. Unchecking while paused, Undo/Redo,
document replacement, target change, failed Apply or failed re-arm clears
intent. Pending crossfade does not schedule a retry. No persisted mode or
new audio callback work. RED actual widget/audio regression reproduced
lost resume intent; GREEN rebuilt module and Qt test measured unchanged
output before structural Apply, applied output and resumed numeric patch,
opt-out, rejected Apply and target switch; eight focused graph/Builder
CTests passed. Full optional suite, actual desktop layout and pending
crossfade re-arm scenario not independently exercised in the new test.
Unrelated retro/package changes excluded. No install/push.

### Element-inspired / shape composition continuation
- User authorized continuing the remaining upgrades without individual confirmation. Verified checkpoints: reusable CLAP instrument preset library and bounded native instrument snapshots. Native snapshot fixture plus installed Nekobi capture, preset round-trip, song reload and OBS audio passed; eleven focused tests passed. Next: LV2/VST3 hosting; live-instance GUI/lifecycle dispatch remains a separate upgrade; then broader platform and runtime qualification. Shape direction still includes independent loop lengths, curves, morphing, Euclidean rhythm rings and audio-reactive geometry. Keep these in scope; do not claim completion before end-to-end validation.

- External MIDI checkpoint: MIDI Instrument / Chip Lab now selects scanned CLAP synths, using the same source procedure, keyboard and optional ALSA endpoint. Prefer MIDI 1 for live channel-voice events, native CLAP note dialect for note-only plugins. Explicit note release and channel panic events supplement reset (installed Nekobi proved reset alone insufficient); real ALSA PCM and subscription retention verified; all 17 focused tests passed including Chip Lab and keyboard. Keep patches for this live source, note recording into patterns, MIDI output/clock and nonzero-latency instruments distinct from the implemented input route.

- Native effect state checkpoint: graph nodes accept optional lowercase hex clap_state (24 KiB decoded per node, existing 64 KiB JSON limit); state excludes nonempty numeric params, restores before activation, and changing state requires preparation rather than scalar patch. Builder captures separate draft instance asynchronously, rejects stale/oversized results, supports clear/reset, undo and existing preset/recovery storage. Macros can override restored base values. Invalid state retains accepted live graph. Ten focused graph tests passed; installed DISTRHO 3 Band EQ state round-trip (123 bytes) reproduced 16,384 PCM frames at relative RMS difference 6.51e-8. Native live GUI state capture remains pending.

- Reusable effect rack checkpoint: existing bundled/local graph presets can be appended or inserted on a selected cable via Presets. Copy nodes and native snapshots; preserve the signed upstream weight with a Gain adapter if needed; remap branch references, macros and routes; reject structural/size limit failures atomically. Expanded nodes use the existing graph runtime without new schemas, dependencies or callback work. Explicit insertion arranges the graph; Undo restores positions. Ten focused tests passed; strengthened Qt/storage fixtures passed production OBS validation and measured -6 dB PCM response from two -3 dB gains. Persistent nested/collapsible editor groups are now implemented; group-level latency-aligned dry bypass is implemented.

- Rack grouping checkpoint: local Builder documents version 2 only when groups exist, v1 remains readable; groups are named laminar member sets (31 max, 16 effects), collapse state and membership persist via preset/recovery/undo/redo. Imported racks preserve nested groups; internal insertion extends containing groups and node deletion remaps memberships. Racks tab provides collapse/expand, rename, ungroup, wrap entire graph; collapsed canvas cards hide internal cables and show read-only boundaries. Double-click expands. Ten focused tests passed, plus strengthened recovery/Qt tests with a fresh editor and actual double-click event. DSP graph schema and processing are unchanged; plain graph exports omit editor metadata. Group audio bypass is implemented via optional executable metadata; linked presets remain pending.

- Rack bypass checkpoint: optional graph root bypass_racks holds sorted member sets, disjoint or strictly nested; one upstream signal and one output, known internal latency only (reject LADSPA). Validate/prepare original graph, replace outermost bypass output with dry delay retaining original graph latency, skip internal processing; one incoming edge retains signed weight, fan-out uses unity. Weighted insertion adapters stay outside new rack groups. Racks tab toggles draft bypass with explicit Apply; Undo, preview, presets and plain graph export preserve bypass; recover groups from raw imports. Lock topology edits while bypassed. Re-enable prepares fresh DSP; live history/state-preserving bypass is not claimed.

- Rack bypass verification: 12 distinct focused tests passed; exact signed parallel cancellation at 1,024 samples, real OBS CLAP dry/invalid-rejection/re-enable PCM, Qt toggle/undo/redo, imported group reconstruction, preset persistence, rebuilt native modulation/control/LADSPA tests and live graph-obs.

- Native draft GUI checkpoint: Linux/X11 packaged helper owns QApplication main thread and separate silent 48 kHz process worker, supports embedded/floating CLAP X11 GUI, callbacks, bounded timers/fds, parameter input and native state. No live OBS audio or plugin instance is shared. Effect Builder and song Patch dialog launch catalog-approved identities with private request/result files; explicit capture, bounded state and stale-draft guards reuse existing native state transactions; cancel/crash preserves draft. Real installed Nekobi GUI rendered under Xvfb; an inactive-only editor visually changed volume but did not save it, so silent worker is required. Real wheel edit then captured volume 75→100. Live-instance GUI, native factory presets, dynamic restart, audible audition and non-Linux remain separate.

- Native editor verification: 15 focused regressions passed; opt-in Xvfb Builder and song Patch helper launch/capture (fixture gain 0.75), discard, draft-only persistence passed; actual Nekobi and DISTRHO EQ state round trips passed; staged helper install and Qt dependencies verified.

### Completeness audit follow-through
- Reconciled external source-only audit against the live checkout. Confirmed and corrected RBJ notch and invalid-sample stability, stereo finite input handling, MIDI CLAP list reload and status refresh, scanner feedback, retro speech/vocoder button context, LADSPA live-edit classification, native song CLAP dialog close guard and same-JSON faulted graph preset recovery. Four deliberately strengthened tests failed on the old module; 13 focused tests passed after rebuild; added same-JSON transient CLAP restart fixture passed actual OBS recall. The two UI guard changes are covered by general regression tests, not yet individually exercised. Scan feedback path not independently launched against the user's real catalog. Continue audit STUB-08 modulation parity and STUB-11 reverb transition, then platform-specific STUB-07/14a and intentional gated/quarantined paths separately. LV2 SDK packages fetched to Windows-drive build cache but live hosting remains unimplemented; retain that roadmap.
- Audit continuation: STUB-08 standalone Native/LADSPA route source IDs now match shared 0–20 modulation schema, preserving existing setting keys, adding explicit sidechain picker and flow descriptions plus attack/release. Native core verified each external ID 11–20 and expiry; actual OBS Native and LADSPA sidechain fixtures verified PCM response and producer removal fallback. STUB-11 Retro Space character changes now fade only reverb over 256 native samples down/up, switching at zero; reverting before switch preserves the existing tail. Exact PCM fade and native OBS regression passed. No claim of firmware-exact timing or live audience/music provider coverage for both adapters. Total 19 distinct focused tests across audit sweep; full-suite/cross-platform not run. STUB-07 Windows/macOS audition, STUB-14a cross-platform CLAP, STUB-14b non-Qt subprocess policy, STUB-14c verified ONNX model contract remain outstanding; add individual tests for STUB-03/09/10 when qualifying. Keep LV2/VST3 upgrade direction after audit.

- STUB-07 checkpoint: replaced platform-gated pactl/paplay audition transport with packaged isolated hyperdsp-audition-playback (miniaudio 0.11.24 exact upstream header/hash; low-level playback only, PulseAudio/PipeWire, WASAPI, CoreAudio). Enumerate endpoint identities, require explicit matching device at open, disable automatic Windows routing, explicit Pulse non-movable stream, fail on reroute/interruption, bounded PCM16 input and drain/timeout. Qt QProcess preserves draft-only render/attenuation and stop-on-hide; discovery failure leaves rendering available. No default/null fallback. Tests: helper contract and invalid PCM/missing ID, actual null sink mono + stereo PCM captured 84480 frames with energy ratio .2499, default sink unchanged, staged legacy install actual Builder playback/stop/WAV and widget suite passed. New CI test/inventory and packaged helper/licenses across targets. Windows/macOS code not compiled or executed here; physical playback, full suite and native cross-platform qualification outstanding. Remaining STUB-14a portable CLAP host, STUB-14b non-Qt speech, STUB-14c quarantined ONNX, LV2/VST3 remain. No live install or push.

- STUB-14a intermediate checkpoint: CLAP SDK thread-check explicitly requires actual program main thread for Windows/macOS lifecycle. Added opt-in HYPERDSP_CLAP_MAIN_OWNER standalone mode, bind once/pump owner queue, direct owner call, reject unbound open and wrong-thread bind/pump, lock-free native audio thread identity (DWORD/GetCurrentThreadId or pthread_t). Linux production remains existing worker; non-Linux module gating deliberately retained. Common CI inventory now requires clap-main-owner, clap-graph, clap-song, clap-song-mono. Independent real fixture thread/callback/deinit evidence plus main-owner graph and song executable tests on Linux and actual 3BandEQ native state PCM error 6.51e-8, Nekobi RMS .0164532. Both connected devices run Linux. Remaining production prerequisite: cancellation-safe main-thread dispatch, source teardown/async future joins, graph control-lock interactions and deferred plugin retirement; avoid blocking UI invocation behind worker joins. Mac bundles, native-platform qualification, STUB-14b/c, LV2/VST3 remain.

Portable lifecycle verification: 17 focused regressions passed against the rebuilt Linux module and core tests. The final inventory check found two pre-existing Opus OBS tests missing from the exact-name CI list; both are now included, and all 109 configured test names match the required inventory. Full-suite and native Windows/macOS qualification remain outstanding.

- Installation checkpoint: local main and origin/main synchronized at 406fd58 (18 commits pushed). OBS 32.2 legacy user plugin installed and matched staged package; previous installation archived on Windows drive. Full 109-test run had only an outdated Bass Finger engine-count assertion, fixed and passed against the installed module; all 109 cases passed across the full run and retest. No live OBS session interrupted. SafeShip guard retained with exact upstream miniaudio hash and reviewed match tuples.
- STUB-14b POSIX checkpoint: speech subprocess runner uses absolute trusted executable, literal argv, private input workspace, child-only working directory and voice-data environment, bounded stdout, monitored EchoTalk output file, four-second deadline and process-group cancellation/reap. Native POSIX path handles eSpeak PCM, phoneme-only tract and EchoTalk; Windows retains its Qt backend. Runtime package no longer depends on Builder availability on POSIX. Three focused cases passed in standard Qt build and independently in fresh HYPERDSP_BUILD_BUILDER=OFF Release build on Windows-drive cache; actual non-Qt OBS speech capture 1,091,227 frames, 461,206 nonzero, zero invalid, with no direct Qt or OBS frontend dependency in ELF. Exact standard inventory 110 tests, CI includes new POSIX subprocess test on Linux/macOS. No macOS build/runtime proof, Windows DSP-only support or authentic EchoTalk firmware test. Full new suite not rerun. Remaining Windows/macOS live CLAP integration, Windows non-Qt speech, custom ONNX qualification, LV2/VST3. No new live install or push.

- LV2 initial checkpoint: Linux-only Lv2Engine with dynamically resolved Lilv 0.24 public API using existing runtime loader (system liblilv-0.so.0 or explicit trusted runtime). Vendored only ISC public headers from Ubuntu Noble packages with exact SHA-256 provenance. Exact absolute .lv2 bundle plus URI; hardRTCapable metadata or explicit legacy SWH hardRtCapable property; reject required extensions, unsupported ports/scaled/enumerated controls, reported latency; unknown latency otherwise. Matching 1–8 audio channels, independent mono instances, preconnected private 256-frame buffers, finite range/default/toggle checks, atomic latched fault for nonfinite output. Separate list/inspect/check helper and bounded per-descriptor scanner, atomic catalog, retain on missing runtime/all failed bundles, partial failure diagnostics. Four focused tests passed; installed SWH amp -6.0206 dB actual 16384-frame RMS .0698807858→.0349403904, representative 14 bundles 52 descriptors 10 qualified, 42 rejected; catalog in Windows cache hyperdsp-lv2-qualification/qualified-catalog.json, no user catalog overwritten. Staged installed tool/notice/fixture tests passed; exact Linux CI inventory 112. No live graph or Builder integration yet, full library/full suite/cross-platform unqualified. Next wire catalog-approved lv2:<bundle> TAB <URI> identity, PreparedGraph branch, unknown latency/rack guards, Preview/Audition, actual libobs fixture, Builder scan and metadata-generated controls. Do not claim offline finite PCM establishes RT safety. No normal install/push.
- LV2 live graph checkpoint: locally qualified exact bundle/URI identity, runtime revalidation, mono replication/matching layout, numeric graph parameters and continuous macro bindings, direct parameter edits require Apply. Unknown latency is propagated through Preview/Audition/status; reject fixed latency budget and latency-aligned rack bypass, preserve old graph on invalid candidate. Latched fault reports LV2 and Apply recovers. Effect Builder scan/reload/search and generated inspector wired, fresh draft-only Preview and Audition. Local catalog requires finite qualification record and validated metadata; no arbitrary scene plugin authorization. Scanner probe now shares scanner process group for OBS shutdown; timeout kills direct helper. Eleven focused cases passed, final four-case rerun after added actual UI scan/reload and unknown latency assertions passed. Real fixture OBS half RMS .141421, gain .424264, invalid retained .424264, fault 0, recovered .141421, budget rejection .141421, restored .282843; installed SWH amplifier at -6.0206 dB actual OBS L .141421 R .0565685. Exact CI inventory 115. Full suite not rerun; no real-time guarantee or native crash isolation, no required-feature/atom/MIDI/state/GUI/latency-reporting support yet. Next extend bounded block/options/URID support to qualify a broader plugin set, then latency, instruments/state/UI and VST3. No installation/push, no user catalog overwritten.
- LV2 extended feature checkpoint: per-instance preallocated URI map/unmap table (512 URIs, 1023 bytes each, stable addresses, atomic published count and non-waiting writer claim); typed options for min 1/max 256/nominal 256 frame block and actual sample rate; boundedBlockLength, no fixed/power-of-two promises. Required features/options validated individually, diagnostics name missing URI. Host-designated freewheel control held zero and excluded from editor. Fixture now requires new features, verifies exact options at 48/44.1 kHz, odd blocks, new mapping during processing/stable unmap, hidden freewheel, unknown required options and fixed blocks rejected. Same 14-bundle 52-descriptor scan: 13 qualified vs 10, newly DISTRHO 3 Band EQ and Carla Audio Gain mono/stereo. Real live OBS capture EQ master -6.0206 dB L .141085 R .0564341, Carla stereo gain .5 L .14142 R .0565681, both passed. All 11 focused LV2/CLAP/Builder/Preview/Audition tests passed after rebuild; full 115 suite not rerun. Additional ISC headers extracted from cached Ubuntu LV2 SDK; hashes verified, license/provenance updated. Scratch catalog feature-catalog.json on Windows drive, user catalog untouched. Runtime mapping is bounded, not a hard-real-time guarantee. Remaining scaled/enumerated controls, extended ports, latency/state/instruments/native UI, VST3; no install/push.
- LV2 scaled/enum checkpoint: continuous sampleRate controls persist unscaled metadata values in graph parameters and macro endpoints, multiply by actual instance sample rate on native port writes; Builder displays scaled units at current OBS rate and converts edits back. Named finite unique enumerations retain exact float identities (including negative/fractional choices), reject invalid/default-missing values and continuous bindings. Catalog remains backward compatible; scaled discrete combinations excluded. Fixture checks 48/44.1 kHz, independent voices, enum and scaled invalid values; Builder tests generated dropdown and scaled value conversion through draft/Apply. Representative 14-bundle scan now 15/52 qualified (Glame Bandpass Analog Filter and Glame Bandpass Filter added); real offline PCM passed. Rebuilt module and 9/9 focused tests passed, including actual OBS fixture and Builder. Full suite not rerun, new third-party bandpass effects not live OBS qualified. Scratch control-catalog.json on Windows drive, user catalog untouched. Next extend port contract, latency/state/instruments/UI, VST3. No install/push.
- LV2 extended port checkpoint: CV input ports with valid metadata become block-rate controls backed by distinct preallocated 256-frame buffers; continuous macros fill each chunk, CV outputs have separate discard buffers and never mix to audio. Explicitly optional sidechain and unsupported optional ports connect NULL; required sidechain rejects, no pretend audio routing. Advertise inPlaceBroken using separate buffers, retain isLive rejection (offline qualification cannot promise wall-clock execution). Catalog diagnostics count disconnected ports and unrouted CV outputs; Builder labels CV controls. Fixture checks required feature, distinct storage, NULL connection, odd-block CV PCM, macro response, invalid/required sidechain rejection and Builder draft editing. Same 14-bundle sample now 16/52 qualified, newly CS Phaser 1; out_mix .75 offline RMS .0698807858→.0631355229, live OBS in_gain -6.0206 dB L .141419 R .0565677 pass. Rebuilt module, 9/9 focused tests passed. Full suite not rerun; mandatory atom ports, actual sidechain audio, asymmetric layouts, malformed scaled metadata, latency, state/instruments/UI remain; no install/push, user catalog untouched. Scratch port-catalog.json on Windows drive. Next latency reporting with explicit dynamic-latency invalidation policy, no unsafe compensation claims.
- LV2 latency checkpoint: accept exactly one valid scalar output latency designation or legacy reportsLatency. After params and initial macro values, exclusive prepared instance calls run(0), requires same finite integer 0–16384 samples per voice; missing report means unknown. Report feeds existing graph parallel alignment, fixed budget and Audition alignment. Changes/invalid report during processing latch failure and silence affected node; no callback resizing, no automatic latency reconfiguration. LV2 rack bypass deliberately remains excluded. Test fixture delay 23 cancels compensated dry branch exactly across odd blocks; Audition wet==dry; dynamic drift faults; OBS fixed 256-sample budget and fault/recovery passed. Separate real 9-bundle/10-descriptor scan qualified 5: DJ EQ mono/stereo 3, Fast Lookahead Limiter 240, AM Pitchshifter 256, fixed Lookahead Limiter 8191. Actual installed Fast Lookahead Limiter OBS capture input gain -6.0206 dB L .141421 R .0565685 passed. Rebuilt module and 10/10 focused tests passed; full suite not rerun. Catalog metadata records scan settings/48kHz, Apply revalidates at actual settings/rate. Scratch latency-catalog.json Windows drive; user catalog untouched. No native state/instruments/atom/sidechain/GUI or VST3 yet; no install/push.
- LV2 native state checkpoint: direct LV2_State_Interface save/restore on exclusively owned instances, URI-keyed portable POD scalar Atom Float/Double/Int/Long/Bool only, bounded 256 entries/24 KiB, canonical little-endian encoding with plugin URI, identical state required for replicated mono voices. Graph schema1 optional lv2_state hex field coexists with numeric params; restore before parameter/macro/latency setup; malformed, incompatible or failed state rejects candidate. Builder capture fresh draft, Clear retains numeric values, existing graph preset storage/Preview/Audition/Apply. Catalog metadata signals declared interface only, not successful state qualification. Fixture hidden latch roundtrip, independent numeric control, remapped URIDs, truncated and path state rejection, actual libobs output .0707107 (quarter amplitude), invalid retains, clear .141421, Builder capture/preset/reload/Apply passed. 11/11 focused tests passed after module rebuild. Separate 95-descriptor scan 64 audio-qualified; Stereo Phase Scope declares state but save rejected unsupported types; no third-party native state success claimed. File-backed/compound values, Turtle preset import/export, native GUI/live capture remain unsupported. SDK state header provenance/license verified. Full suite not rerun; no install/push. Next atom/event MIDI support and instruments, real sidechain routing, broader state/UI, VST3.
