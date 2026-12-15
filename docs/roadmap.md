# HyperDSP development direction

Standalone conventional audio effects and hosting for OBS, with optional inputs from Sight and Sound. The following captures the agreed direction; planned items are not shipped features.

## Verified foundation

- Chip Lab: 36 modes and 521 factory chip/program combinations, nine Bass Finger programs, native quantized custom wave memory, expanded FM operator registers, and a persistent local FM library with exact recipe deduplication, retained origins, tags and favorites. Local OPM/TFI/VGI and partial OPN2/OPM VGM/VGZ key-on snapshots are supported; see [Chip Lab](chip-lab.md).
- Interactive MIDI Keyboard video source: links to the audio instrument by UUID, mirrors accepted MIDI note activity and sends mouse-played notes through the existing bounded MIDI queue. Native OBS interaction, texture readback and installed audio capture verified on Linux; see [MIDI Instrument](midi-instrument.md).

- Mic DSP extraction (coordinated production migration still pending).
- Native low/high/band-pass, notch, peak, shelves, comb, all-pass; 12–48 dB/oct resonant and normalized Butterworth cascades for low/high-pass.
- Native filter LFO, peak-envelope and bass/mid/treble energy cutoff/Q/gain/mix/output bindings (four independent routes).
- LADSPA hosting, searchable categorized catalog and parameter controls; explicit in-OBS asynchronous scanning/reload, user and custom search paths, package guidance and upstream links.
- Shared wet/dry, input/output gain and smoothing for mixer controls.
- LADSPA sine LFO for mix/output; four independent reactive routes (four LFO shapes, envelope, bass/mid/treble) to mix/output or continuous plugin input ports; existing OBS serial filter stack.

- Shared fixed-capacity modulation matrix across native filters and LADSPA.

- Optional Sound classification confidence inputs on both effect backends, via the shared matrix and versioned producer procedure.

- Optional Sight motion and hand signals (X/Y and pinch closeness) on both backends through the shared external adapter.

- Native compressor, downward expander, gate and sample-peak limiter with four shared modulation routes.

- Native tanh saturation, cubic soft clip, hard clip, wavefolding and bitcrusher/sample hold; optional 2×/4× filtered oversampling and aligned parallel mix.

- Native delay/echo, ping-pong, two-tap chorus, flanger and vibrato with shared fractional-delay primitive and four reactive routes.

- Native 2–12-stage phaser and stereo four-line feedback-network reverb with input diffusion, nominal decay, damping, pre-delay, room size and width.

- Native FFT spectral gate, phase-advancing freeze and temporal magnitude smear, with normalized overlap-add and internally aligned dry path.

- Native peak-region phase-vocoder pitch shift and additive frequency shift within the spectral processor; shared modulation destinations and fixed latency.

- Native three-band resonator bank, five illustrative vowel targets, logarithmic morphing and independent resonance offsets/gains via the four shared routes.

- Unified metadata inventory covering 38 native processing modes and scanned LADSPA descriptors; shared native OBS selectors, token search and versioned CLI JSON.

- Initial executable serial/parallel graph: bounded DAG, gain/weighted sum, all ten Color/Spectral modes, fixed-latency branch alignment, shared parameter metadata, actual OBS filter and invalid-edit retention.

- Graph runtime now supports all 38 native modes with shared float parameter definitions and validated discrete choices; actual mixed-family OBS capture and all-mode core tests.

- Shared LADSPA host engine for standalone and graph nodes; scanned input-port metadata and rate-aware CLI export, explicit local catalog admission, live parameter validation and unknown external latency disclosure.

- Author-defined graph macro controls, bounded validated multi-parameter mappings, in-place engine updates preserving DSP state, generated OBS sliders and two tested reusable JSON examples.

- Sample-clocked graph reactive routes to exposed macros with 64-sample control updates; existing Sound/Sight subscription integration and fallback.

- Per-filter accepted graph recovery using OBS source saves; revalidation on creation, rejected draft retention, explicit restoration and actual libobs serialization/audio regression.

- Optional native Qt Effect Builder dock: visual graph, searchable native/LADSPA library, generated parameter inspector, weighted input editing, JSON import/export and validated explicit apply. Widget and isolated desktop registration verified.

- Direct canvas manipulation: draggable nodes, port-to-port cables, selectable/disconnectable edges, cycle/duplicate/limit checks, output rerouting, zoom and layout reset; Qt viewport gestures verified against the real graph filter.

- Theme-aware builder and Controls tab: OBS-inherited widget styles, live palette-derived graph colors, stable-ID macro authoring, cross-node parameter bindings and editable ranges, production apply verification.

- Standalone adaptive Clock Sync utility with bounded correction, variable-frame resampling, timestamp continuity, diagnostics and synthetic-drift/real-libobs filter-chain tests.

- Theme-inheriting Modulation tab for all ten graph reactive sources, shared external channel discovery, signed macro routing and validated explicit application. Qt interaction and narrow-layout checks.

- Live applied-graph Monitor: channel-1 input/output waveforms, log-frequency FFT magnitude, peak dBFS and base/effective macro readouts, demand-leased bounded audio snapshots; actual libobs and widget verification.

- Isolated draft Preview with worker-rendered native test tone, waveform/spectrum, peak/RMS and finite-impulse magnitude response for stationary gain/filter graphs. Shared strict graph parser, live settings untouched; external nodes rejected before loading.

- Native draft A/B audition: deterministic synthetic signals and bounded local PCM16 WAV, matched latency and shared attenuation, explicitly selected output via packaged native miniaudio helper (PulseAudio/PipeWire, WASAPI, CoreAudio); Linux null-sink PCM delivery verified. Desktop capture caveat surfaced.

- Persistent local draft and layout recovery, previous-draft slot, bundled examples and named local presets; atomic individual document writes and corrupt recovery archival; Qt restart/layout regression.

- 28 bundled native graph presets with practical voice, production and creative reactive chains, independently tested macro endpoints, six sample-format combinations and actual OBS apply/monitor integration. See [preset guide](presets.md).

- Three-band Linkwitz–Riley compressor with phase-matched internal wet/dry, independent band dynamics and reusable crossover, standalone filter and graph metadata.

- Stereo imaging with mid/side gain, width/balance, shared graph parameters and standalone output correlation/mono-fold diagnostics.

- Linked-channel transient attack/decay shaping, independent signed gains and adjustable contour timing; shared standalone/graph engine and actual OBS audio verification.

- Three-band transient mode with six independent contour gains, shared phase-matched crossover/processing bank, graph macros and native mode-aware properties.

- Frequency-selective Dynamic EQ / de-essing, linked peak detection, signed dynamic gain, eleven graph-bindable parameters and a qualified Vocal De Esser preset.

- Live graph stereo vectorscope and observed spectrum difference, backwards-compatible V2 paired windows, theme-aware plots and stale clearing. Per-node gain/response/band telemetry added in the next slice.

- Applied graph Node activity: actual dynamics gain/detector state, three-band compressor detector and reduction meters, frozen wet Dynamic EQ response, backward-compatible V3 snapshot.

- Standalone live analysis for Dynamics, Multiband and Dynamic EQ, shared node plots, demand-driven telemetry, native property button and weak-source window lifecycle.

- Standalone Dynamic EQ interactive gain-limit curve with draggable center/limit, wheel Q, numeric controls and coalesced native settings edits; live response distinct from configured limit.

- Standalone multiband compressor crossover region editor, deferred topology changes, independent band threshold/ratio/makeup and native setting synchronization.

- Standalone broadband/three-band transient editor, shared crossover controls, live signed contour/gain telemetry in standalone and graph, shared contour timing.

- Bounded control-to-audio ownership handoff across all 15 filter adapters; audio-owned DSP state, constant-time delay resets, preserved ordinary-edit histories and lock-free telemetry snapshots. Clock Sync output lifetime verified with downstream capture and sanitizers.
- Stage-contiguous FFT optimization, all-adapter Linux allocation/timing audit, cold and structural transitions, multi-rate/channel and simultaneous-source tests; isolated actual OBS three-track mixer verification. See [profiling evidence](realtime-profiling.md).
- Full shared CI qualification across Linux, Windows and both macOS architectures for OBS 32.2.0/33.0.3: 59 required tests and verified packages on each of eight legs at the final PR #2 head. Post-merge Apple Silicon repeatability fixes passed all eight targets in run 46092205201. Native Windows/macOS audition playback is not included.

- Cross-source sidechain peak modulation (source ID 11) in the six shared-route adapters and graph macros, native and Qt source selection, weak producer lifetime and stale/mute/remove fallback. See [sidechain guide](sidechain.md).

- Sidechain connection summaries in shared native properties; direct + Sidechain action, named source → macro → selected graph, and per-binding quiet/loud illustrations with reversed endpoint direction and clamping in the Builder. Actual Qt widget regression and native property callback verification.

- Intent-first ducking shortcut appends a gain node, macro and sidechain to the existing draft, with editable gain reduction range and independent linear peak attack/release. All underlying graph controls remain exposed; no simplified-mode lockout.

- Native channel vocoder filter with internal oscillators/noise, 4–32 analysis/synthesis bands and full envelope/voice controls. Separate Retro Speech source retained; actual libobs combined chain verified locally.

- Vocoder voice-following and nearest-note carrier modes with bounded monophonic pitch detection, all keys and five scales, adjustable tuning, correction and glide. Core and actual OBS output tests verify note selection; dry vocal remains uncorrected.

- Vocoder two independent chromatic harmony intervals/levels and carrier vibrato; Retro Speech cached-PCM playback coloration (DAC resolution, sample hold, volume), bounded repeats and cancellable repeat gaps.

- Vocoder scale-step harmonies with independent signed scale degrees; Retro Speech phrase sequences with per-cue voice settings and pauses, validated and cached atomically before playback.

- Vocoder absolute custom note selection and fresh/stale pitch snapshots via native refresh and versioned OBS procedure; Retro Speech tempo-relative rests and bounded phrase retriggers.

- Native live vocoder pitch keyboard and custom note editing, applied DSP snapshots with stale/disabled clearing, host theme inheritance.

- Optional vocoder adaptive high-frequency noise excitation with independent channel detectors, attack/release/threshold controls and live diagnostic feedback.

- Retro Speech Klatt 1–5, Classic and Anika Robot via the automatically bundled eSpeak NG renderer; native SAM preserved, lossless common PCM16 cache and shared playback controls. No proprietary voice bank bundled; corresponding eSpeak source, build recipe and licenses included.

- Native TI TMS5220 raw LPC mode, MAME-derived reference core, exact synthetic PCM fixture and OBS playback. Original Textalker text front end and voice data remain separate targets.

- TMS5220 text analysis front end: bundled offline speech PCM -> native LPC encoding -> actual 8 kHz chip synthesis. Original Textalker data and listening qualification remain separate.

- Native experimental Kelly–Lochbaum ten-section oral waveguide with timed phoneme/pitch score, acoustic resonance verification and no required text helper. Added seven-section nasal cavity, interpolated velum coupling, voiced fricatives and timed plosive closure/release. Added experimental automatic English phoneme mapping (symbol-only eSpeak front end), stress-dependent duration and pitch, diphthongs/affricates, 34 native tokens. Measured historical tract parameters and listening qualification remain open; optional lateral branching is now described below.

- Selectable MRI-derived IY/AA/UW geometry from Story et al. (1996) with inertance-preserving 10-section reduction and native impulse-response comparison. Nine-peak mean relative error 13.01% → 10.46%; some peaks worsen. Higher-resolution measured tract and historical recording comparison remain open.
- Optional 40-section oral / 28-section nasal tract at 80 kHz with distance-normalized loss and antialiased 20 kHz output, shared solver, cooperative cancellation, and explicit phase-continuous per-phoneme pitch glides. Same measured three-vowel comparison: coarse 10.46%, high-resolution 10.92% mean error; AA improves, other peaks mixed. Measured speaker-specific lengths, further vowels, visual phoneme editor and listening remain open.
- Optional physical voice controls in native Retro Speech: global 14–22 cm tract length with pitch/duration-preserving fractional resampling, glottal open quotient and aspiration, nasal scale, aperture-dependent reflection, parallel lateral passage for L. Defaults preserve all three prior profiles byte-exact on representative scores. Acoustic tests and real manual/text playback passed; the experimental geometry is not measured anatomy or qualified historical identity. Further measured vocal geometries, automatic prosody, visual phoneme editor, text triggers, historical backends and listening remain open.



## Music composition: verified foundation and remaining work

The native [Sequencer and Song Composer](song-composer.md) are separate
OBS audio sources, sharing the same worker-owned player and schema-6
settings. The sequencer provides four tracks, eight one-bar patterns,
a step rack, piano roll, chord stacks, swing, Euclidean rhythm generation,
sample waveform editing and live stereo mixing. The composer provides
a 32-bar graphical arrangement and explicit saved-pattern import from a
sequencer. Existing composer sources retain local pattern editing.
Both use native Properties, with an inline sampler and native OK/Cancel
on the verified Linux frontend. MIDI/WAV export and optional local Songsee
analysis are available; the latter does not publish live musical signals.

Remaining instrument work includes timed register-sequence sound effects,
real commercial VGM corpus qualification, non-destructive live sound edits,
and using imported patches in sequencer/composer tracks. Static extraction
does not implement these features.

Composition remains the priority. Pending: adjustable channel/pattern
capacity, independent overlapping notes and finer onset timing, richer
clip placement/layering, sample audition/library/slicing/loop crossfades,
per-channel effect chains and automation, MIDI recording, optional
live sequencer linking and clock synchronization. These are not shipped
features. Preserve independent source state, local-first instruments,
native theme inheritance and backward compatibility.

At a9245a7, 96/96 configured Linux CTests, 10/10 actual isolated frontend
checks and installed audio fixture passed. Current hosted cross-platform
qualification is still pending.

## Optional audio ecosystem interoperability

Reference: [atkAudio Plugin for OBS](https://github.com/atkAudio/PluginForObsRelease/).
Prefer composition through ordinary OBS sources, filters and public procedures
over duplicating a competent installed third-party host. HyperDSP remains an
independent native deterministic graph/DSP engine; Aftermarket owns interface,
control and routing presentation. The initial Aftermarket Command Center
adapter opens existing atkAudio editors using reviewed OBS property buttons
(PluginHost2 on installed 0.36.1 runtime verified). No runtime requirement,
automatic installation, borrowed AGPL implementation or JUCE dependency.

Prioritized follow-on slices (not shipped):
- Characterize clock-drift compensation separately from callback starvation.
  Clock Sync v2 now separates observed reference-rate offset from
  bounded correction, with segment frame accounting, packet-interval
  errors, freshness and reset diagnostics. Discontinuity fades and jitter
  reserve still require measured packet-gap, callback-budget and hardware tests.
  Avoid unnecessary buffering on the native fixed-frame path.
- Establish one optional MIDI control contract with Aftermarket, Timeline and
  HyperDSP: stable source/filter/parameter identities, last-touched history,
  explicit learn, control feedback suppression, relative encoders, bank
  selection and safe missing-target handling. Prefer an existing compatible
  MIDI provider where it exposes a supported API; do not assume atkAudio's
  private C++ implementation is an ABI.
- Musical transport shared with HyperShader and Timeline: the optional Timeline v1 cue clock and standalone and graph beat-length Echo/Ping-pong are implemented. Follow-on: sample-clocked BPM,
  phase, time signature, play/stop/seek and optional MIDI Clock/SPP. Versioned
  producer/consumer interface, explicit authority and stale fallback; use
  audio-thread-safe snapshots, not GUI timers as audio clocks.
- Measure HyperDSP graph critical paths and independent branches before
  adding bounded dependency-aware scheduling. Preserve serial fallback,
  preallocation, latency alignment and real-time ownership invariants.
  Reusable preset racks can now be appended or inserted on a cable, expanded into independent nodes with remapped controls and routes. Persistent nested/collapsible editor rack groups now preserve membership and layout in local presets/recovery. Group-level latency-aligned dry bypass is implemented for single-input/output racks with known latency; live state-preserving bypass remains pending.
- Expose installed companion submix sources and host filters through ordinary
  source selection and routing where useful; never silently duplicate signal
  paths, assume unknown latency, or modify opaque third-party graph state.
  Consider additional native formats only when optional interoperability
  fails to meet a concrete user need.

## Audit-driven development

The December 1 architecture audit is tracked as a numbered candidate inventory in [audit-roadmap.md](audit-roadmap.md). This is an implementation queue for investigation, not a promise that every proposed mechanism or performance estimate is correct.

## Next layers

- Extend the vocoder with an external PCM carrier, explicit voice/carrier routing, band visualization and graph integration; qualify intelligibility, pitch jitter/octave handling, timing and allocation behavior.

- **Retro Speech next:** qualify additional historical engines (including Votrax, original Klatt, IBM 704 and Dandy fidelity research), private SAM parser/cancellation, dynamic text triggers, visual phoneme editing, and automatic prosody. Preserve existing native LPC, tract and bundled offline computer speech; fixed source actions, repeat, and manual glides are implemented. See [Retro Speech](retro-speech.md).

- Continue making sidechain setup understandable without prior routing knowledge: controlling source/affected source selection without requiring an existing graph filter, explicit control-vs-audio cable visualization, live peak/activity and resulting modulation meters, missing/inactive signal states. Preserve the existing draft/Apply boundary and avoid installing a second routing system.

- Legacy Native Filter and LADSPA now support sidechain peak, audience and music intent routes with original setting keys. Continue with sensitivity/threshold mapping and detector bands, then qualify independent sample-aligned dynamics sidechain audio. Profile capture and multi-consumer overhead.

- Finish live qualification: installed desktop/theme interactions, physical audio and actual Sound/Sight producers; measure realistic staggered high-load audio scheduling and native-platform performance. Windows/macOS native audition helper implementation is present; native build/device qualification remains pending.

- Unified discoverable effect library: favorites, native/installed external/community definitions, backend compatibility, descriptions, safe explicit acquisition and reusable presets. Reset/import/export and a compact native frequency-response view.
- Extend the shared modulation matrix with a destination registry, configurable detector bands, additional backends, external signals and native port smoothing.
- Extend optional interop to more Sight and Sound signals, handedness selection, Sound category picker and full live-producer qualification; retain versioned procedures, stable UUIDs and missing/stale-data fallback. No inference in HyperDSP and no producer calls on the audio callback.
- Expand the graph backend to additional qualified formats, modulation bindings, portable presets, and expanded Effect Builder dock, following HyperShader’s existing Shader Builder interaction and recovery patterns. See [Effect Builder direction](effect-builder.md). Latency compensation and alignment; sidechains and appropriate oversampling for nonlinear effects.
- Reverb quality enhancements (denser diffusion, smoother room retiming, richer convolution controls); additional creative filters/effects: general filter morphing, formant preservation, higher-quality pitch/transient processing and adaptive noise profiles; auto-wah can already be configured with the native envelope-controlled filter.
- Other hosting formats: JSFX (license compatibility review of YSFX), CLAP and LV2. CLAP discovery, port/parameter introspection, isolated PCM qualification and initial Linux live Effect Builder nodes and sequenced mono/stereo instruments are implemented ([contract](clap-qualification.md)); isolated native Linux/X11 draft GUI editing is implemented; live-instance GUI state capture, native factory-preset discovery, live-source patch editing, MIDI recording/clock routing, dynamic reconfiguration and non-Linux live hosting remain pending. Optional Faust/Csound script execution and separate DPF plugin exports are implemented; see the [reference integration status](reference-upgrades.md). Export does not imply hosting.
- Finish coordinated Sound Mic DSP ownership migration, isolated coexistence validation, installation and actual OBS UI/audio smoke tests.

- Portable CLAP headless main-owner mode and mandatory standalone CI qualification are implemented. Production Windows/macOS lifecycle integration still needs cancellation-safe main-thread dispatch, retirement and teardown; macOS bundles remain separate. Linux production continues to use its existing worker.

- Retro Speech uses the non-Qt native POSIX worker for eSpeak, phoneme text and EchoTalk; packaged eSpeak now also builds when the optional Builder is disabled. Windows DSP-only subprocess support and authentic EchoTalk firmware qualification remain pending.

- Linux LV2 offline backend, qualified catalog, live Graph filter, Effect Builder, macro controls, Preview and Audition implemented. Actual SWH amplifier PCM and fault/recovery/latency policy verified. URID map/unmap, bounded variable-size blocks and typed instance options now qualify additional real effects. Continuous sample-rate-scaled controls and named enumerations now supported. CV controls, separate CV buffers and optional disconnected ports implemented. Explicit LV2 latency reports now feed graph compensation; changing reports latch a fault. Bounded scalar native state snapshots now integrate with graph presets and draft capture. Next actual sidechain routing, atom/event ports, broader state types, instruments and UI. VST3 remains separate.
