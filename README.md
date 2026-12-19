# HyperDSP

[Project site](https://myrqyry.github.io/hyperdsp/) · [Effect Builder guide](docs/effect-builder.md) · [CI qualification](docs/ci.md)

Standalone deterministic audio effects and DSP hosting for OBS Studio, the audio counterpart to HyperShader. It is not part of Live Latent Lab.

## Plugin family

| Plugin | Responsibility |
| --- | --- |
| HyperDSP | Deterministic audio effects |
| HyperShader | Deterministic video effects |
| Live Latent Lab.Sound | Audio AI/ML and derived signals |
| Live Latent Lab.Sight | Video AI/ML and derived signals |

Both deterministic effect plugins may optionally consume data published by either Lab plugin without owning inference or requiring its installation. HyperDSP must keep working independently. Future signal consumers should reuse the existing versioned OBS interfaces, read outside the real-time audio callback, and safely handle missing or stale inputs. HyperDSP already consumes optional Sound classification and Sight motion/hand signals via these versioned interfaces.

The first verified target is the microphone coloration filter: dynamic, condenser, ribbon, telephone, vintage radio, tape and dry bypass, with spectral sweep and resonance controls. These are procedural tones, not measured microphone reproductions. Profile stages use fixed-capacity storage and settings are adopted at block boundaries without a processing mutex.

See [CI qualification](docs/ci.md) for the required test and package gates,
local and hosted results by source checkpoint, and platform limitations.

## First run

The MIDI Instrument defaults to the built-in Bass Finger engine; select SoundFont or CLAP explicitly for external instruments. Advanced register overrides can be revealed without changing the sound; Bass Finger labels show recipe defaults and Chip Lab labels identify explicit preset values or inherited factory recipes. Open Play / edit instrument for visual editing. See [keyboard and instrument controls](docs/instrument-controls.md). Explicit saved settings take precedence over defaults. Microphone filters default to the dynamic coloration profile; Surround remains bypassed until explicitly enabled to preserve native multichannel inputs. Retro Speech includes starter text, but never speaks automatically. Native modulation controls are grouped under Modulation & sidechain routes.

## Build and test (Linux)

Requires a C/C++ toolchain with C++20 support, CMake 3.20 or later, OBS development headers, libobs, Jansson and libsamplerate development headers/libraries, and LADSPA SDK headers (on Mint: libjansson-dev, libsamplerate0-dev and ladspa-sdk). Convolution requires libsamplerate even with Clock Sync disabled. Run `tests/verify.sh` for a fresh Debug build and the configured CTest suite, including numerical DSP checks and real libobs audio capture. Qt widget tests require Qt 6 Widgets and the OBS frontend development library, not a separate Qt Test module. The LADSPA SDK `amp.so` fixture enables the LADSPA integration cases; the scanner and CLI fixture tests also require Python 3. No physical audio device is needed.

On Linux and macOS (including DSP-only builds), and Windows with the Qt frontend enabled, the default build uses Python 3 to fetch and build the pinned eSpeak NG renderer. For an offline build, configure CMake with `-DHYPERDSP_RETRO_RUNTIME_ARCHIVE=/path/to/espeak-ng-1.52.0.tar.gz` or omit the renderer with `-DHYPERDSP_BUILD_RETRO_RUNTIME=OFF`. These are direct CMake options; `tests/verify.sh` uses the defaults. See [Retro Speech](docs/retro-speech.md#computer-voice-families).

Uncompressed VGM extraction is built in; optional zlib development
headers enable compressed VGZ import. See [runtime setup](docs/runtime-setup.md#optional-vgz-decompression).

On a headless Linux host with Xvfb available, run `xvfb-run -a tests/verify.sh` to provide a display for libobs.

### Shared CI packages

[Shared OBS plugin CI](.github/workflows/ci.yml) targets Linux x86-64, Windows x64, macOS Intel and Apple Silicon
with pinned OBS 32.2.0 and 33.0.3 SDKs. The versioned packages include the
plugin, graph presets, licensing, the bundled speech renderer and the
effect-library/scanner tools. See [CI qualification](docs/ci.md) for the
required test inventory and package checks. The exact hosted inventory
contains 130 Linux, 119 Windows and 120 macOS cases per SDK target;
optional local external-runtime fixtures increase the configured count.
See the [December 15 checkpoint](docs/ci.md#hosted-inventory-and-package-checkpoint-2026-12-15)
for current failures and the verified local package correction.
OBS32 uses `bin/64bit/hyperdsp.so`; OBS33 uses `hyperdsp.so` at the
plugin root. For local CMake installs, choose
`-DHYPERDSP_PACKAGE_LAYOUT=legacy` (default) or `modern` for the
matching target SDK. Do not install two versions together.
Windows packages use the corresponding native DLL layout; macOS packages use a signed-for-testing plugin bundle. Use the archive matching the installed OBS version and architecture. See [CI qualification](docs/ci.md) for platform evidence and playback limitations.

## Real-time processing

The OBS adapters covered by the [real-time refactor and callback profiling](docs/realtime-profiling.md) adopt prepared settings or engines at block boundaries without a HyperDSP processing mutex or contention-induced dry fallback. Ordinary edits preserve DSP history; structural changes can reset state. Graph and Convolution offer explicit crossfades for compatible replacements. Control-side serialization, OBS host locks and third-party plugin behavior are separate. Graph/standalone telemetry publishes bounded snapshots without waiting on readers. The Linux profiling includes allocation auditing, multiple sample rates/layouts, concurrent updates and real OBS mixer capture; it does not establish a universal deadline guarantee.

## Clock Sync

**HyperDSP Clock Sync** is a standalone adaptive sample-rate filter for live hardware/network capture. It compensates small clock-rate differences before other DSP and neural filters; it is not a graph node because it changes packet length and timestamps. Choose source timestamps (default) or OBS arrival time, fast/medium/best sinc quality and a correction limit of 50–2000 ppm. Refresh diagnostics in the native OBS properties to distinguish observed reference-rate offset from applied correction, read packet interval error and its peak, actual input/output frame counts, freshness, relocks, invalid packets, converter failures and reset reason. The reference estimate requires five seconds of nominal input duration and describes the selected timestamps, not a separate hardware-clock measurement.

Clock Sync is built by default with libsamplerate; use -DHYPERDSP_BUILD_CLOCK_SYNC=OFF to omit it. Apply only to appropriate live sources, not local media files or sources whose clocks are already corrected. Independent monitoring-device clocks are not synchronized. See [Clock Sync design and verification](docs/clock-sync.md).

## Effect Builder dock

Build with Qt 6 Widgets and the OBS frontend development library available (the default CMake option is HYPERDSP_BUILD_BUILDER=ON). The DSP-only module remains available with -DHYPERDSP_BUILD_BUILDER=OFF or when those dependencies are absent. No browser engine is required.

The dock follows the active OBS theme, including palette-derived canvas colors and live theme updates. Open **Docks → HyperDSP Effect Builder** in OBS.

**HyperDSP Sound Pad** provides a native 64-slot sample source (four 16-pad banks) with optional Soundcn downloads, trim/gain/choke groups, gate/toggle/loop modes, Timeline launch quantization, pitch-preserving sample duration, BPM matching and prepared region crossfade loops, automatic envelope/spectral transient slicing, per-pad MIDI learn and velocity, plus source-specific docking. See [Sound Pad](docs/sound-pad.md). See [DSPark integration](docs/dspark-integration.md) for the shared preparation architecture and exact beat-period contract.

**HyperDSP Pedals** adds seven AUDIO_DSP guitar processors and an audio-reactive Performance Wah. The native filter and Effect Builder share their parameter schema. See [Pedals](docs/pedals.md).

**HyperDSP Amplifier** provides four tube-amplifier voicings, four independent tone stacks, a triode preamp, and four push-pull power-tube models. Combine it with Pedals and the existing Convolution filter for a guitar rig. See [Amplifier](docs/amplifier.md).

Add a **HyperDSP Graph** filter to the desired audio source, then click **Open Effect Builder** in its properties to select that exact filter. Alternatively refresh the dock targets and choose it. Load copies its saved draft into the editor; opening the builder preserves the current draft and disarms live editing. Graph JSON remains under Advanced. Browse native and scanned LADSPA effects, add nodes, select them in the graph, edit parameters and weighted inputs in Inspector, and choose the output. Validate checks the candidate without changing live audio. Apply patches compatible native and continuous LADSPA parameters in place or explicitly replaces the selected filter’s graph after successful preparation. Import/export operate on the versioned graph JSON; changes remain local drafts until Apply unless Live parameters is explicitly armed. External plugins execute trusted native code during preparation, including validation. Use the installed scan actions to discover more local effects. The catalog refreshes on scan completion; Reload is still available for manual updates.

Drag node bodies to arrange the canvas, and drag an output port to an input port to create a connection or reroute the final output. Select a cable and press Delete, or right-click and choose Disconnect. Connect another input before removing a node’s last cable. Insert an effect on a selected cable, or remove an interior node with weighted reconnection and automatic binding/index remapping. Ctrl+wheel zooms; Fit restores the view and Layout arranges dependencies left to right. Undo/Redo cover draft changes and layout without automatically applying them. In Inspector, enable **Live parameters** after Apply or Load to send compatible numeric edits in place; other edits disarm it and require Apply. The inspector still edits connection weights. Node positions are saved in a separate editor document alongside the draft; ordinary DSP graph JSON remains unchanged. In Controls, add a named macro, set its initial value, bind numeric parameters from any node, and set the endpoints at 0 and 1 (including reversed ranges). Apply generates native OBS filter sliders. In Modulation, add up to four routes from LFO, input envelope, bass/mid/treble energy or optional Sound/Sight signals to named controls. Set signed depth and source-specific parameters; external channels are discovered through the existing OBS signal inventory. Refresh inputs to rediscover producers. Apply activates the routes. The Monitor tab shows the selected applied graph’s real input/output waveforms, log-frequency spectrum, peak levels and manual/effective macro values. Waveforms and spectral difference use channel 1; the stereo vectorscope overlays paired input/output mid/side samples and reports output correlation and mono-fold loss. Node activity shows the applied graph’s actual compressor/gate/limiter detector and smoothed gain, multiband detector/gain meters, and the frozen wet Dynamic EQ response. All views clear stale data. The spectral difference is observed magnitude change, not an EQ transfer estimate. The Preview tab renders a synthetic test tone through a fresh native draft graph and measures the finite-impulse frequency response for stationary gain/filter graphs. Preview is silent, uses draft defaults, and does not touch the live filter; external LADSPA nodes are excluded. Audition renders dry and processed copies of a sine, pink noise, logarithmic sweep, or local PCM16 WAV, then plays either on an explicitly selected output through the packaged native playback helper (PulseAudio/PipeWire on Linux, WASAPI on Windows, CoreAudio on macOS; Linux playback verified, Windows/macOS qualification pending). It bypasses the OBS mixer, but desktop capture can still record that output; choose an uncaptured device. After the first explicit Render, edits debounce and refresh the isolated buffers automatically while the Audition tab is visible; playback always requires an explicit A/B click. Both versions use the same listening attenuation and digital peak ceiling. The Presets tab offers 28 bundled native graph presets (speech and production chains, parallel compression, radio and tape effects, reactive modulation, spectral textures, guitar, pitch layers and creative rhythmic effects), plus named local graph/layout presets. Use **Append rack** or **Insert on cable** to copy a saved or bundled effect chain into the current draft, retaining its routing, macros, modulation and plugin states. The Racks tab supports persistent nested groups, collapse/expand, rename and ungroup without changing DSP; double-click a collapsed card to expand. Bypass / enable rack provides latency-aligned dry routing after Apply for single-input/output racks with known effect latency. See the [preset guide](docs/presets.md) for controls and signal paths. Drafts and layouts autosave locally, recover when reopening the dock, and retain one previous draft on explicit replacement. Restored sessions require explicit target selection. Import/export of ordinary graph JSON remains compatible. There is no community download integration or external latency compensation. Last-good filter recovery continues to work through OBS scene saves. See [Effect Builder](docs/effect-builder.md).

## Effect graph runtime

**HyperDSP Graph** is an executable serial/parallel effect graph filter. Its versioned JSON definition is editable in OBS filter properties; the graphical Effect Builder is available through the optional Qt dock. The graph supports all 70 native processing modes across fifteen families, a gain/weighted-sum utility, `Vocoder`, `RetroSpace`, `Convolution`, `Faust`, and `Csound` nodes (with `libfaust.so.2` and `libcsound64.so` loaded dynamically at runtime via `dlopen`), plus scanned compatible LADSPA, CLAP, and LV2 effects with live continuous parameter patching. Nodes accept an optional `"bypass"` boolean for lock-free ~10 ms soft bypass, and the Monitor panel reports demand-driven per-node CPU `µs` timings. External native code is trusted code, not sandboxed. Native OBS hotkeys are registered for Graph (Recall Preset A/B, Toggle A/B), Sound Pad (Pads 1–8, Stop), and Sequencer/Composer (Play/Pause, Stop, Restart).

The graph has a single audio input (source index -1), up to 16 nodes and 32 weighted edges, and a selected output. It rejects cycles, disconnected nodes, unsupported effects, non-finite/out-of-range parameters and invalid connections. Parallel paths are aligned to the greatest fixed algorithmic latency at each merge, including Color oversampling and Spectral FFT buffering. Valid graphs are prepared off the audio callback and swapped in; an invalid edit retains the previous active graph; OBS saves its last accepted definition and base control values for recovery on reload. The callback processes bounded chunks with preallocated buffers. A structural replacement starts new graph state (optional latency-aligned crossfade); compatible native base-parameter edits and same-graph macro edits preserve the running DSP and modulation without a processing mutex. There is no scene-wide timestamp alignment.

Example: parallel saturated and dry branches. Paste the JSON into the graph filter's properties:

```json
{
  "schema": 1,
  "nodes": [
    {"effect": "native:hyperdsp_color_filter:1", "params": {"drive": 12, "oversample": 2},
     "inputs": [{"source": -1, "weight": 1}]},
    {"effect": "gain", "params": {"gain_db": 0},
     "inputs": [{"source": 0, "weight": 0.5}, {"source": -1, "weight": 0.5}]}
  ],
  "output": 1
}
```

### Exposed graph controls

An effect author can expose up to eight named sliders (0–1), each mapping to one or more continuous internal parameters. Add a top-level controls array to the graph JSON, for example:

```json
"controls": [
  {"id": "color", "name": "Color", "default": 0.25,
   "bindings": [
     {"node": 0, "parameter": "drive", "low": 0, "high": 24},
     {"node": 1, "parameter": "gain_db", "low": 0, "high": -6}
   ]}
]
```

HyperDSP generates native OBS sliders from the accepted graph. Moving a slider updates the existing engines without resetting the graph, preserves delay/reverb history, and does not change fixed branch alignment. Endpoints may be reversed. Control values persist with OBS settings under graph_control_<id>; use stable IDs for the same semantic control. Native continuous settings use their existing smoothing where applicable, gain uses a 10 ms ramp, and live continuous LADSPA ports use a 10 ms ramp on a fixed 16-sample control clock. See the [graph contract](docs/effect-graph.md#state-preserving-parameter-patches) for admission and other backend boundaries. Up to four graph modulation routes can drive macros from LFO, input envelope, band energy, Sound confidence or Sight motion/hand signals. Detectors advance per sample; control mappings update on a fixed 64-sample clock. Load a [bundled preset](docs/presets.md) in the Effect Builder's Presets tab, or copy its JSON from [examples/graphs](examples/graphs/) into the graph filter. The definitions are installed under `data/graphs/`.

Shared native parameter definitions drive OBS controls, graph validation and the effect-library JSON metadata. LADSPA nodes use the same host engine as the standalone filter and validate live port hints before activation. Use the catalog ID from the JSON inventory, with numeric port_N parameters and optional mix/input_db/output_db. Only locally scanned IDs are accepted. LADSPA latency is unknown and not compensated; native fixed-latency alignment remains active. See [graph contract and verification](docs/effect-graph.md) for limitations and schema.

## Vocoder filter

Classic 4–32-band channel vocoder for microphone, media or Retro Speech
audio. Internal saw/pulse/triangle/noise carrier, pitch, noise blend, band
range/width, formant shift, envelope attack/release/sensitivity and wet
mix/gain controls. No inference model or optional historical engine
required. Fixed, voice-following and nearest-note carrier modes support all twelve keys, five scale presets plus custom note selection and a native live pitch keyboard (Qt builds), correction strength, reference tuning and glide, two chromatic or scale-aware harmony voices, vibrato and optional adaptive consonant excitation. See [Vocoder](docs/vocoder.md). External PCM carrier and graph
integration are follow-ups.

## Retro Speech source

Offline speech input supporting the optional native Voice Synth Lab SAM C-port
reference and five actual Klatt variants plus Classic and Anika Robot voices through a package-owned eSpeak NG renderer
(Linux/macOS including DSP-only builds, or Qt-enabled Windows builds; source-built, offline, no user setup). Native TI TMS5220 LPC frame synthesis is included, with no external engine or ROM required for raw LPC. A new text encoder analyzes the bundled eSpeak voice and renders speech through the native chip. An experimental native Kelly–Lochbaum oral/nasal waveguide renders timed phoneme and pitch scores with 34 tokens including nasal consonants, voiced fricatives and stop releases. The experimental typed-text mode uses the bundled pronunciation helper only for phoneme symbols, with all audible output generated by the tract. An optional MRI-derived geometry profile uses published measurements for three anchor vowels, preserving the original voice as the default. Text/phonetic input, pitch, speed, mouth, throat, singing,
scripted phrase sequences with voice changes, tempo-relative rests and retriggers, DAC resolution, sample hold, volume, bounded repeat/pause, Speak/Stop/Replay and explicit status are native OBS properties. Optional
trusted local v1 backend configured at build time; standard packages contain no
private SAM reference code and clearly report unavailable rather than substituting
another voice. The native tract text voice also offers optional punctuation-aware expression, and the bundled Klatt/eSpeak voices offer independent pitch range and word spacing. See [Retro Speech](docs/retro-speech.md) for limitations and setup.

## Native filter

Add **HyperDSP Filter** to an OBS audio source. The native topology-preserving state-variable engine provides low-pass, high-pass, band-pass, notch, peaking EQ, low/high shelves and all-pass, plus a fractional-delay feedforward comb and bypass. It has independent state per channel and shares parameter changes across channels. Low/high-pass cascades offer 12, 24, 36 and 48 dB/octave asymptotic slopes with two response alignments. Resonant cascade (existing default) uses adjustable Q per identical stage. Butterworth uses fixed stage-specific Q and a maximally flat passband with a −3.01 dB cutoff at every slope. Q controls and Q modulation do not affect Butterworth; shelves use fixed slope. Changing alignment resets filter state. Comb frequency sets notch spacing, depth controls cancellation.

Frequency (20–20,000 Hz, capped at 45% of sample rate), Q (0.25–12), EQ gain (±24 dB) and comb depth ramp over 10 ms. Input/output gain and wet/dry use the shared mixer; bypass is unprocessed audio. Mode and stage changes reset filter state, not crossfade. Supported sample rates are 8–192 kHz; unsupported or changed OBS audio formats bypass until reconfigured. This is conventional deterministic DSP with no inference dependencies.

Standalone Filter (EQ), LADSPA, Color, Dynamics, Formant, Space, Spectral and Time and Effect Builder graph routes additionally offer [custom formula LFOs](docs/formula-modulation.md): editable mathematical curves baked off the audio thread. Invalid formulas disable the route.

Native modulation supports sine, triangle, square and saw LFOs (0.05–20 Hz), and a linked pre-trim peak-envelope follower with independent attack/release. Four independently configurable routes can bind to cutoff (±4 octaves per route), Q (±2 octaves), EQ gain (±12 dB), wet/dry or output amplitude. Same-destination contributions sum before destination bounds. Envelope signals are positive-only, but signed route depths allow upward or downward modulation. Amount edits on the same route ramp over 10 ms; source or destination changes start the new amount from zero and disabling a route removes its contribution immediately. Source changes reset detector/oscillator state; waveform changes are not crossfaded. Route 1 retains the original settings keys; routes 2–4 default off. For auto-wah, select low-pass or band-pass, a low cutoff, input envelope as source, cutoff as destination and increase depth. Bass, mid and treble energy are additional positive-only sources, with fixed crossovers at 250 and 2500 Hz (24 dB/oct detector edges, not brick-wall bands). The detector takes the largest per-channel squared filtered sample, applies attack/release smoothing, then converts to amplitude and applies ±24 dB sensitivity, clamped to 0–1. Opposite-phase stereo does not cancel. The detector is pre-trim and does not filter the audible signal itself. All five existing destinations work with it, subject to the selected filter's applicable parameters. Filter effects can be chained using OBS's ordinary filter stack. The standalone native filter does not expose arbitrary internal routing or oversampling. HyperDSP Graph provides parallel chains; Color offers oversampling, and the Builder Preview measures stationary native filter responses.

The numerical suite measures all nine processing modes (plus channel isolation, bounded modulation and envelope response). The OBS suite measures actual low-pass/high-pass, notch, steep cascade, dry bypass, blend and envelope-driven cutoff. It does not qualify all possible settings or measure real-time CPU budgets.

## Native dynamics

Add **HyperDSP Dynamics** to an OBS audio source for compressor, downward expander, noise gate, sample-peak limiter or unprocessed bypass. The reusable DSP engine links channels through their maximum absolute input sample, with instantaneous detector rise and exponential decay, and applies a common smoothed gain to preserve stereo balance. Compressor and expander have adjustable ratio (1:1–20:1), threshold (−80–0 dBFS), soft knee (0–24 dB), attack and release. Expander and gate offer attenuation range; gate additionally has hold and hysteresis. Makeup, input/output trim and wet/dry mixing are included.

The limiter uses immediate attenuation and release smoothing, with a final wet-branch sample ceiling even with makeup applied. It has no lookahead or true-peak/intersample protection; dry mixing and output trim can exceed its ceiling, and the OBS adapter bypasses unsupported audio formats. Ordinary settings updates no longer contend on a HyperDSP processing mutex. Do not use this as a guaranteed broadcast safety limiter. There is no RMS detector. **Sidechain audio source** can drive the standalone detector from a different OBS audio input; see [external detector input](docs/sidechain.md#external-detector-input).

All four shared modulation routes are available, including optional Sound and Sight signals. Destinations are threshold, ratio, makeup, attenuation range, mix and output amplitude, with signed amounts in destination units and per-destination bounds. Only parameters used by the current dynamics mode affect processing. A reusable OBS route-property helper supports future native effect adapters.

Numerical and real libobs tests cover static curves, stereo linkage, soft knee, gate hold/hysteresis, sample ceiling across 44.1/48/96 kHz, nonfinite sample handling, bypass and Sound-driven attenuation using the versioned contract fixture. See [dynamics verification](docs/dynamics.md).

## Standalone live analysis

The native **HyperDSP Dynamics**, **Multiband**, **Transient**, and **Dynamic EQ** filter properties include **Open live analysis** when the optional Qt frontend is built. The modeless window follows that exact filter and uses the same plots as the Effect Builder. Dynamic EQ additionally supports a draggable frequency/gain-limit handle, scroll-to-adjust Q, and numeric parameter editing directly in the window. Multiband adds a draggable crossover map and per-band threshold, ratio and makeup editing. Transient shares that map in its three-band mode and adds signed contour/gain meters, independent attack/sustain gains and shared timing controls in both modes. Visualizations include: actual detector peaks and smoothed gain reduction, independent band meters, or a frozen wet Dynamic EQ curve. It stops polling when hidden and closes when its source is destroyed. DSP-only builds retain the telemetry procedure without a GUI dependency. See [standalone analysis](docs/filter-analysis.md).

## Dynamic EQ / de-essing

**HyperDSP Dynamic EQ** uses a frequency-selective peak detector to attenuate or boost loud components around an adjustable center frequency. Set the Q, threshold, ratio, signed dynamic gain limit, knee and attack/release; input/output trim and wet/dry are shared with the other native effects. The same engine is available as a graph node with eleven macro-bindable parameters. The bundled Vocal De Esser preset starts at 6.5 kHz, with a −9 dB dynamic cut limit and adjustable depth, sensitivity and frequency. The standalone filter can use **Sidechain audio source** for its detector without mixing that source into the output. There is no lookahead, fixed buffering latency or internal peak limiter. See [dynamic EQ design and tests](docs/dynamic-eq.md).

## Transient shaping

**HyperDSP Transient** changes attack and decay contours independently with signed gain controls (−12 to +12 dB), adjustable contour times, input/output trim and wet/dry. Its linked-channel peak-envelope contrast detector preserves channel balance, responds immediately to onsets, and tends toward neutral on stationary input. Broadband mode retains its seven macro-bindable parameters. Three-band mode adds independent low, mid and high attack/sustain gains and adjustable crossovers, using the same phase-matched processing bank as Multiband compression. No lookahead, fixed buffering latency or peak limiter. See [transient design and tests](docs/transient.md).

## Surround processing

**HyperDSP Surround** provides explicit stereo-to-5.1/7.1 upmix, independent
speaker trims, LFE send/cutoff, adjustable center extraction and surround
ambience, and an immersive left/right/front/back panner. Defaults to bypass;
select a processing mode after configuring OBS Settings > Audio for 5.1 or
7.1. Stereo-safe reconstructs FL/FR with a stated fold-down matrix at unity
trim; other playback downmix coefficients may differ. Use Direct for existing
multichannel content. Upmix deliberately replaces existing non-FL/FR planes.
The source-local peak/RMS status is available to optional frontend consumers.
See [surround design and tests](docs/surround.md).

## Stereo imaging

**HyperDSP Stereo** provides width (0–2×), mid and side gains, balance, wet/dry and trim. Width zero folds stereo to its mono sum; widening changes the side component without changing the mid component unless other controls are adjusted. The native filter and graph node use the same ramped, zero-buffer-latency engine. Stereo-only: standalone bypasses other layouts; graphs reject them. Refresh diagnostics in native OBS properties to inspect output correlation, mono-fold power loss and side energy. These measurements are not a guarantee of mono compatibility or a limiter. See [stereo design and tests](docs/stereo.md).

## Multiband compression

**HyperDSP Multiband** provides independent low/mid/high compression with adjustable crossovers, per-band threshold, ratio and makeup, common attack, release and knee, plus wet/dry and input/output trim. The same engine is available as a graph node; its dynamics parameters can be bound to reactive macros. The crossover is a phase-matched fourth-order Linkwitz–Riley network, with no fixed sample-buffer latency. The internal dry blend uses the recombined reference to avoid phase cancellation. It does not remove the crossover's frequency-dependent phase shift; use bypass for untouched audio. Crossovers are fixed during graph modulation and changing them in standalone properties resets state. See [multiband design and tests](docs/multiband.md).

## Native color and digital degradation

Add **HyperDSP Color** for tanh saturation, cubic soft clipping, hard clipping, triangle and damped wavefolding, bitcrushing/sample hold or unprocessed bypass. Drive spans −24 to +36 dB; the signed quantizer provides 2–16 bits and sample hold repeats each quantized value for 1–64 samples. No dithering is applied. Each channel has independent state.

Nonlinear modes offer optional 2× or 4× filtered oversampling using windowed-sinc FIR interpolation and decimation. Both modes delay the signal by 24 base-rate samples; the parallel dry path is aligned internally. This is not OBS-wide latency compensation. Bitcrushing intentionally preserves aliasing and does not oversample. Changing effect type or oversampling resets state rather than crossfading.

Four shared modulation routes control drive, bit depth, sample hold, wet/dry and output amplitude in destination units, including optional Sight and Sound inputs. The standalone filter and graph nodes share the same Color engine. See [color verification](docs/color.md).

## Native time effects

Add **HyperDSP Time** for delay/echo, stereo ping-pong, two-tap chorus, flanger, vibrato, creative retro pitch shifting, triggered beat repeat or unprocessed bypass. Echo supports up to two seconds of fractional delay per channel, signed feedback (−0.95 to +0.95) and one-pole feedback damping. Ping-pong crosses adjacent channel pairs, with ordinary delay for unpaired channels. Chorus averages two phase-offset moving taps without feedback; flanger uses a short moving tap with signed feedback; vibrato uses a moving tap without feedback (set wet/dry to 100% for pure vibrato). Chorus/vibrato center and excursion are bounded to 40 ms, flanger to 10 ms. Stereo phase spread offsets odd-channel oscillators by up to half a cycle. The mode change picker substitutes an appropriate short-delay center when the existing delay exceeds that mode's range. Retro pitch shifting offers ±24 semitones and a 10–120 ms window (40 ms default), with crossfaded live window edits; use Spectral Pitch for more precise musical transposition.

Four shared modulation routes target delay, feedback, depth, rate, wet/dry and output amplitude, including optional Sound and Sight. Continuous settings ramp over 10 ms; changing mode clears delay history and oscillator phase. Standalone and graph Echo and Ping-pong can optionally follow Timeline BPM with **Delay timing** (quarter, eighth, sixteenth, dotted eighth, quarter triplet or half note); the saved manual delay is used when Timeline is missing, stale or the note exceeds the two-second buffer. Echo/Ping-pong **Delay changes** offers Automatic (crossfade synchronized changes, glide manual edits), Tape-style glide, and Crossfade taps. A 10 ms dual-read-head blend avoids sweeping the base delay through intermediate times; intentional modulation can still shift pitch, and crossfades can briefly color the signal. The reusable fractional-delay primitive allocates storage for the actual configured channel count and sample rate on reset, not inside audio processing. See [time effects verification](docs/time-effects.md).

## Native spatial effects

**HyperDSP Faust (trusted DSP)** compiles local Faust scripts with a separately installed libfaust interpreter and exposes their declared controls. No separate build is required; only load reviewed code; see [Faust setup and limits](docs/faust.md). **HyperDSP Csound / Cabbage (trusted DSP)** runs Csound 6 effects with a separately installed runtime, with supported Cabbage 3 JSON slider metadata and native control-channel hints; see [Csound setup and limits](docs/csound.md).

Add **HyperDSP Convolution** to apply a local WAV impulse response (mono or matching channel layout, automatic rate conversion, up to four seconds). Optional linked peak normalization, same-path reload, 0–200 ms wet pre-delay and explicit four-channel true-stereo IR routing are supported. IR replacement has an adjustable 0–1000 ms crossfade and accepted/rejected IR status. Wet/dry and output gain are adjustable; a rejected replacement leaves the last valid processor active. See [convolution setup and limitations](docs/convolution.md).

Add **HyperDSP Space** for a swept 2–12-stage all-pass phaser or stereo algorithmic reverb. The phaser has adjustable center, octave sweep depth, rate, signed feedback and stereo phase spread. Use a parallel wet/dry blend for the characteristic notches. Reverb uses independent input diffusion and a normalized four-line Hadamard feedback delay network for each channel pair, with pre-delay, nominal decay (0.1–10 s), damping, room size and stereo width. The nominal decay is a per-line attenuation target before damping, not a calibrated acoustic measurement. Width zero gives a common wet signal for each pair; mono uses the common projection.

Both modes support the four shared reactive routes, input/output gain and wet/dry mixing. Modulation destinations include phaser center/depth/rate/feedback and reverb decay/damping/pre-delay/size, plus width, mix and output amplitude. Only destinations applicable to the selected mode affect processing. Changing mode or stage count clears state; room-size changes retime integer taps and can produce audible discontinuities. Continuous base controls ramp over 10 ms. A separate convolution filter is available; measured room presets, tail-preserving bypass and live CPU qualification remain open. See [space effects verification](docs/space-effects.md).

## Native spectral effects

Add **HyperDSP Spectral** for frequency-bin gating, phase-advancing spectral freeze, temporal spectral smearing, pitch shifting and frequency shifting. The shared FFT engine uses 1024-sample periodic Hann analysis/synthesis windows with 75% overlap and normalized overlap-add. Active modes have 1024 samples of latency (about 21.33 ms at 48 kHz), including the internally aligned dry branch. Unprocessed bypass is undelayed; OBS-wide compensation is not implemented.

The gate attenuates bins below a peak-amplitude threshold calibrated for bin-centered sine waves, with adjustable attenuation and opening/closing time constants. It is not a learned noise suppressor or adaptive noise profile. Freeze captures the next analysis frame when hold crosses 0.5, preserving magnitudes and measured inter-frame phase advances until release. Smear averages spectral magnitudes over time, using live phase while a bin is significant and continuing its last estimated phase advance when quiet. It creates spectral trails, not an ordinary echo. Stereo channels have independent spectral state.

Pitch shift (±24 semitones) multiplies partial frequencies; frequency shift (±5000 Hz) adds a fixed offset. Both use peak-region phase locking and estimated inter-frame frequency rather than simple FFT-bin relabeling. Output duration and analysis hop remain unchanged, and components whose shifted peak is outside the positive-frequency range are discarded. At zero shift the original spectrum is reconstructed. Nonzero shifts can change partial amplitudes and introduce artifacts on transients and complex signals; no formant preservation or adaptive analysis resolution yet.

Four reactive routes target threshold, attenuation, freeze hold, spectral memory time, mix, output amplitude, pitch and frequency shift. Spectral parameters are sampled at analysis hops; the shared mixer runs per sample. Optional Sound and Sight inputs remain supported. Mode changes reset spectral history; no crossfade or tail preservation. See [spectral verification](docs/spectral-effects.md).

## Native formants and resonators

**HyperDSP Formant** provides vowel morphing between five illustrative A/E/I/O/U resonance profiles or a custom three-band resonator bank. Each custom band has an independent center frequency (40–16000 Hz), nominal bandwidth (20–4000 Hz) and gain (−36 to +6 dB). The vowel morph interpolates centers and bandwidths logarithmically and gains in dB. Resonance shift (±24 semitones) scales the entire bank without transposing input frequencies; bandwidth scale (0.25–4×) changes resonance sharpness. Actual center/Q are bounded at the current sample rate.

The bank uses three parallel normalized TPT band-pass sections, with independent channel state and shared coefficients, and adds no fixed sample-buffer delay. The wet output is a weighted sum divided by three. Four reactive routes can drive morph, resonance shift, width, each band's frequency offset and gain, wet/dry and output amplitude. Optional Sight/Sound signals use the existing adapter. Continuous controls ramp over 10 ms; switching between bypass, vowel and custom modes resets filter state. This is creative resonance shaping, not a measured vocal-tract model or automatic formant-preserving pitch correction. See [formant verification](docs/formant-effects.md).

## LADSPA filter

Add **HyperDSP LADSPA** to an audio source. Search the effect catalog using any combination of name, label, maker, category, library filename, or mono/stereo (word order does not matter), narrow by category, and choose an effect from the native OBS properties. Switching catalog effects clears the previous effect's port values so the new effect starts at its own defaults. Manual trusted library path and exact label (for example, `/usr/lib/ladspa/amp.so` and `amp_stereo`) remain available. The filter generates numeric and toggle controls from port metadata. Mono effects use independent instances per OBS audio channel; stereo effects require a stereo OBS layout. Only equal-input/output mono or stereo effects declaring hard-real-time capability are accepted. Unsupported configurations, missing libraries and invalid labels bypass audio.

Use `analyseplugin /path/to/plugin.so` to see available labels. Only load trusted plugins: this backend executes native code in the OBS process, not a sandbox. The initial host does not provide preset import/export, latency compensation, sample-aligned sidechain audio, control-output meters or custom plugin interfaces. Categories are inferred from descriptor names/labels, not authoritative plugin metadata.

### Mix and gain staging

Each LADSPA filter also exposes input gain and output gain (−24 to +24 dB) and a linear wet/dry blend (0–1, default 1). Input gain precedes both the dry branch and the plugin, and output gain follows the blend. With a valid effect, zero wet still applies both trims; an invalid or unavailable effect instead passes the original audio unchanged. Nonfinite processed samples fall back to dry audio. The mixer is backend-independent code shared by LADSPA and the native filter. Input/output gain and wet/dry changes use a 10 ms linear sample ramp. Live continuous LADSPA input ports use a 10 ms target ramp with fixed 16-sample control cadence; integer and toggle ports remain immediate. See [external effects](docs/external-effects.md). Latency compensation and parallel alignment for delayed effects remain future work.

### Modulation

The LADSPA filter includes a sine LFO (0.05–20 Hz) with adjustable depth and destination: wet/dry or output amplitude (tremolo). Wet/dry modulation adds the bipolar LFO to the base value and clamps to 0–1; output amplitude is multiplied by 1 + depth × sine. Destination/depth changes ramp over 10 ms, and all channels share the same sample-clocked phase. Disabling modulation leaves the unmodulated effect settings intact. The phase freezes when both modulation depths are zero and resets on a new effect instance. This dedicated LFO is separate from the reactive routes, which can also consume Sight and Sound signals.

### Reactive parameter routing

The LADSPA filter additionally provides four independently configurable reactive routes, each with a source (sine, triangle, square or saw LFO, linked input envelope, or bass/mid/treble energy) and a destination: wet/dry, output amplitude, or an eligible continuous input control port of the selected effect. The signed amount is in the parameter's own units (up to ±10000), clamped to the host range; mix/output use ±1. Band sensitivity is ±24 dB. Detection is pre-trim. Native plugin ports are updated using the mean modulation value over sub-blocks of at most 64 samples; mixer destinations are sample-clocked. All channels receive the same modulation. Existing LFO settings remain independent and retain their previous behavior.

Port bindings include the library path, effect label and port index, so changing effects does not silently redirect a saved route. Incompatible destinations are inactive and shown as unavailable when inspecting a valid replacement effect. Integer/toggle controls are excluded. An amount edit on the same route ramps over 10 ms; disabling or replacing the route restores the base value immediately. Routes targeting the same destination are summed before clamping. Output amplitude contributions are summed before multiplying the base output gain; wet/dry contributions are additive. Each route has independent oscillator and detector state. The first route retains its original saved settings keys, and new routes default to off. Native filters and LADSPA now share the same fixed-capacity four-slot modulation matrix (source state, signed amount ramps, sparse destination contributions). Backend-specific bounds and LADSPA sub-block averaging remain in their respective adapters. Third-party effects may introduce their own parameter smoothing or latency.

### Cross-source sidechain modulation

Select **Sidechain audio peak** in Native Filter, LADSPA, Dynamics, Color, Time, Space, Spectral or Formant routes, or the Effect Builder Modulation tab. Choose another OBS audio input by its persistent source UUID and map its linked peak to an effect parameter or graph macro. For voice-controlled ducking, select Output amplitude with a negative amount. Muted, removed or stale producers contribute zero. This is block-rate peak modulation, not a separate sample-aligned compressor detector. Native properties show the named controlling source → destination and direction. In the Builder, **Lower volume when…** appends an ordinary editable gain stage, macro and sidechain route to the current draft, with reduction range, attack and release controls. **+ Sidechain** creates a draft route for an existing macro, and its quiet-to-loud illustration explains the effect on each bound parameter. Apply explicitly to activate. See [sidechain guide](docs/sidechain.md) for setup, supported adapters and timing.

### Optional Sound classification input

Both native filters and LADSPA routes can select **Sound category confidence** as a modulation source. Choose the attached Sound classifier by its parent/filter UUID (shown with its display name), enter the exact category label, choose a destination and set signed depth/amount. A negative depth can attenuate or close an effect when the selected category becomes active. Sound must already be producing category scores; HyperDSP neither starts inference nor loads a model. Without Sound, an unavailable category, a disabled/detached source or a stale snapshot, the external contribution returns to zero and the underlying effect stays active at its base settings.

For a compatible Sound Micro VAD producer, select its channel and use the `Voice activity` category. See [Sound interop](docs/sound-interop.md#micro-vad-producer-2026-12-06) for the picker and fallback behavior.

The adapter reads the existing `sound_signal_read_v1` category stream via libobs on a single shared external-signal background polling thread (nominally every 100 ms). The audio path consumes a timestamped atomic score snapshot and ramps changes over 10 ms. Snapshots older than 500 ms on the consumer side are discarded, in addition to Sound's own availability/expiry checks. Polling is serial; a stalled producer can delay other subscribers, whose snapshots then also expire. No required Sound dependency, shared C++ ABI, model execution or producer call from the audio callback. The category entry is currently exact-label text, not a category browser. See [interop verification](docs/sound-interop.md).

### Optional Sight visual signals

Both backends accept Sight motion energy, hand X, hand Y and pinch closeness through the same four modulation routes. Motion is selected by the attached U2Net producer's parent/filter UUID and reads the source-local normalized luma-change energy, not physical velocity. Hand routes select a named hand publisher from Sight's tracking inventory. X/Y are the first reported hand's wrist coordinates in the producer's normalized video space; pinch is the producer's existing 0=open, 1=pinched signal. A first reported hand is not a persistent handedness identity. Motion and tracking can coexist with Sound category confidence and conventional audio modulation.

The adapter validates procedure version, buffer size, sequence, dimensions, kind, bounds and availability as appropriate to each contract. Duplicate, disabled, missing or unavailable tracking channels contribute zero. Sight snapshots are requested with a 500 ms maximum age; the shared worker also expires local snapshots after 500 ms and the matrix smooths changes over 10 ms. Named tracking channels follow Sight's own naming semantics (not UUIDs). No producer is rendered or started by HyperDSP. See [Sight interop verification](docs/sight-interop.md).

### Unified effect inventory

The shared native mode registry drives the selectors for the fifteen [effect library](docs/effect-library.md) families. The `hyperdsp-effects` tool combines this registry with the local scanned LADSPA catalog, without opening any plugin or starting OBS:

```sh
build/hyperdsp-effects --search "pitch"
build/hyperdsp-effects --format ladspa --channels 1 --json
```

Search accepts multiple words in any order, and the versioned JSON inventory includes native source/mode keys or local LADSPA path/label, category, description, format, maker and layout/path eligibility. A missing external catalog still leaves native effects discoverable. The tool is installed under `tools/`. It reports metadata only: eligibility is not audio qualification, and a local library path is not a portable effect identifier. The Effect Builder dock uses the same unified graphical library. The graph runtime supports native modes, gain and scanned LADSPA effects. JSON includes graph support flags, parameter metadata, and external latency/metadata completeness flags. Use --rate to resolve sample-rate-dependent port hints (default 48000). Rescan older catalogs to populate port metadata. See [effect library contract](docs/effect-library.md).

### Find and scan external effects

In **HyperDSP LADSPA** properties, choose **Scan installed effects**. The catalog refreshes automatically when the scan completes; **Reload catalog** remains available for manual refresh. Search and category filters are retained; scanning does not change the active effect. A separate Python 3 scanner runs the native probe in a child process for each library, with a three-second timeout per probe. The scan is explicit because native libraries execute code during discovery and again when selected. This is process isolation, not a security sandbox.

For more effects, the properties include package suggestions and links to external collections. On Mint/Ubuntu/Debian, search your normal package manager for these collections:

| Collection | Package |
|---|---|
| [Linux Studio Plugins](https://lsp-plug.in/) | `lsp-plugins-ladspa` |
| Steve Harris plugins | `swh-plugins` |
| C* Audio Plugin Suite | `caps` |
| [Tom's Audio Processing](https://tap-plugins.sourceforge.io/) | `tap-plugins` |
| Invada Studio | `invada-studio-plugins-ladspa` |
| [DISTRHO](https://github.com/DISTRHO/DPF-Plugins) | `dpf-plugins-ladspa` |

Install the desired packages yourself and scan/reload. Not every plugin in a package qualifies for this host; the catalog lists eligible LADSPA descriptors, not CLAP/LV2/VST variants or guarantees of audio quality. Availability varies by distribution. No package install or download is performed by HyperDSP.

For custom installs, set the platform-separated `LADSPA_PATH` (colon on POSIX, semicolon on Windows) before launching OBS, or use the CLI below with explicit trusted paths. When LADSPA_PATH is set, it replaces default search locations. Otherwise the scanner checks platform-specific user and system LADSPA directories (see [discovery paths](docs/external-effects.md)). Symlinked libraries are deduplicated by resolved path.

```sh
python3 tools/scan-ladspa.py --probe build/hyperdsp-ladspa-probe
```

A failed probe launch, missing explicit path, entirely inaccessible nonempty LADSPA_PATH, or all-failed probe scan preserves the previous catalog. Mixed-success scans retain only successful descriptors and record failed paths. The scanner atomically writes `ladspa-catalog.json` in the OBS plugin configuration directory; the CLI follows the platform defaults described in [external effect discovery](docs/external-effects.md). The installed script and probe are under the plugin's tools directory. The build tree copies the script next to the module for development. Python 3 is needed for discovery, not for audio processing. See [external effect discovery](docs/external-effects.md).

### CLAP effects and instruments (Linux)

The installed `hyperdsp-clap-probe` and `scan-clap.py` tools discover CLAP descriptors, inspect audio buses and parameter ranges, and test real audio processing in a separate process. For example, using a locally installed Linux plugin:

```sh
python3 tools/scan-clap.py --inspect --probe build/hyperdsp-clap-probe
build/hyperdsp-clap-probe list /usr/lib/clap/3BandEQ.clap
build/hyperdsp-clap-probe inspect /usr/lib/clap/3BandEQ.clap studio.kx.distrho.MVerb
build/hyperdsp-clap-probe check /usr/lib/clap/3BandEQ.clap studio.kx.distrho.MVerb 3 -6
```

On Linux, open **Effect Builder → Effects → Scan CLAP**; the catalog refreshes on completion. Search the catalog, add a compatible effect, edit its generated controls, and Apply to the target Graph filter. CLAP supports serial/parallel routing, reported fixed latency, and continuous automatable macro bindings. Direct parameter edits require Apply; macro controls can change while running. Preview and A/B Audition render fresh catalog-approved CLAP instances without replacing the live graph. Capture native snapshot in the effect inspector saves a separate draft effect’s state into graph JSON and presets (24 KiB per node, 64 KiB total graph). This initial headless backend runs trusted plugin code inside OBS; it is not crash-sandboxed. For sequenced instruments, use **Channel rack → Scan CLAP** (automatic refresh on completion) and select a compatible synth in the track instrument dropdown. The piano roll, shape sequencer and Song Composer use the same note playback and WAV export path. Initial synth support is mono/stereo, zero reported latency, one note input, no audio input, and a bounded, editable patch. Use the track **Patch** button to filter, edit and reset plain parameter overrides; Apply to draft and Save or Play. Rescan older CLAP catalogs to expose parameters. Name and save reusable patches in the local preset library; load them into any track using the same installed plugin. Use Capture native snapshot for plugins implementing CLAP state: a fresh draft synth saves its native state, which can be stored in the song or preset library (64 KiB per snapshot). The existing MIDI Instrument / Chip Lab source also hosts compatible CLAP synths via its keyboard, source MIDI procedure or optional ALSA port. **Open native plugin editor** in the Effect Builder inspector or song Patch dialog opens a separate Linux/X11 process with the plugin’s own interface. Edit and Capture to draft; the running graph or song is unchanged until Apply or Save/Play. Native live-instance GUIs, live-source patch editing, dynamic restart, Windows/macOS live hosting and macOS bundles remain pending. See [CLAP qualification](docs/clap-qualification.md).

## Migration status

HyperDSP registers its own standalone microphone source ID `hyperdsp_mic_filter`, retaining the settings keys and existing graph effect IDs. Sound can keep its historical `mic_modeler_filter` while existing scenes remain unchanged. This avoids a registration collision irrespective of load order.

Run `tests/verify-coexist.sh /path/to/live-latent-lab-sound-public` to build a committed Sound snapshot with only YAMNet enabled, then verify both module load orders and real stereo processing with the original filter ID. This tests coexistence, not the entire expanded neural stack.

Removing the old Mic DSP implementation from Sound still requires coordinated scene migration and Sound verification. Do not replace running modules.

## Direction

An OBS DSP host with optional Faust and Csound programmable filters and native audio plugin hosting (LADSPA and initial Linux CLAP effects and sequenced instruments, and LV2 effect graph nodes implemented; other platforms and LV2 instruments pending). JSFX integration needs a license compatibility review before linking YSFX (Apache-2.0) to the inherited GPL-2.0 code. Separate [DPF exports](exports/dpf/README.md) expose the Time engine in LADSPA, LV2, CLAP and VST3 formats; export does not imply hosting support. The optional [RtAudio audition tool](docs/rtaudio.md) reuses convolution outside OBS. See [the development roadmap](docs/roadmap.md) for the agreed broader direction and current implementation boundary.

## Provenance

Mic filter and DSP helpers extracted from myrqyry/live-latent-lab.sound at f2e18dc, including the original verification tests. GPL-2.0 license retained.

### HyperDSP Opus Lab
A real Opus 1.6.1 round-trip effect with bandwidth/bitrate controls,
repeatable loss bursts, FEC, optional DRED recovery, and independent
neural bandwidth extension or LACE/NoLACE speech enhancement. Optional
worker processing keeps codec calls off the audio callback, with bounded
queues, same-time delayed-dry fallback and deadline telemetry. Nominal
latency is 46.5 ms synchronous or 86.5 ms on the worker; DRED adds 40 ms.
Built by default from the checksum-verified vendored source archive. See
[Opus Lab](docs/opus-lab.md) for paired recorded-speech quality measurements. This is not a capture synchronization filter or a network receiver.

### Retro Space (SC-55)

ROM-free EmuSC chorus and eight reverb characters using the actual 32 kHz
upstream kernels. Included in the standard build. See [Retro Space](docs/retro-space.md).

### MIDI Instrument and external programmable DSP

**HyperDSP MIDI Keyboard** is a native video source, separate from the instrument's audio. Add both sources to an active scene, select the MIDI Instrument / Chip Lab in the keyboard properties, and right-click the keyboard → **Interact** to play or drag across the keys. Set octave range, height, MIDI channel, velocity and colors; incoming notes accepted by the linked instrument highlight the corresponding keys. The source is included without Qt or browser dependencies. See [MIDI Instrument](docs/midi-instrument.md#midi-keyboard-video-source).

Worker-owned SoundFont instrument, Faust interpreter and Csound/Cabbage
filters are included in the same HyperDSP module. Third-party executable
runtimes are separately installed, not built into or bundled with HyperDSP.
Use the engine-specific **Download**, **Add file** and **Open folder** controls in the source properties.
See [Runtime setup](docs/runtime-setup.md) and [MIDI instrument](docs/midi-instrument.md).

### Sequencer and Song Composer

**HyperDSP Sequencer** and **HyperDSP Song Composer** are separate audio sources
with editors in native OBS Properties. Save patterns in the sequencer, then
import them into the composer for arrangement. Existing songs remain editable.

The sequencer includes a 16-step channel rack, piano roll, geometric Shape sequencer, four
chip/Bass Finger or WAV sampler tracks, eight patterns, swing, chord
stacks and a live mixer. The composer arranges imported patterns in a
32-bar playlist and exports MIDI or WAV. Both sources persist their own
settings and play through the actual instrument engines. Imports are
snapshots, not live links. The Shape sequencer tab turns drawn polygons
into scale-constrained notes and proportional rhythms in a selected one-bar
pattern lane. Write notes to track, then Save or Play; generated notes
remain editable in the rack and piano roll and transfer to the composer.
Save also preserves editable polygon sketches and their controls independently of notes.
WAV sampler tracks support independent pitch-preserving duration preparation through the existing sampler editor.
See [Sequencer and Song Composer](docs/song-composer.md).

### Bass Finger

The MIDI Instrument source also offers a procedural monophonic electric
bass based on AUDIO_DSP, with nine instrument presets, legato, sustain,
pitch bend, velocity response, EQ, compression and finger noise. No
SoundFont or external runtime is required. See [Bass Finger](docs/bass-finger.md).

### Chip Lab

The MIDI Instrument source includes 36 selectable hardware-modeled FM, PSG and console audio
engines, including YM2612, YM2151, OPL3, OPN/OPNA/OPNB, YM2149 and
SN76489, NES, Game Boy and PC Engine via the built-in ymfm, emu76489
Game Music Emu, reSID, emu2212 and Stella TIA emulation cores (including SID 6581/8580
PAL/NTSC and Konami SCC/SCC+). No SoundFont,
external SDK or alternate build required in chip mode. Select the
synthesis engine and a register-programmed instrument preset in OBS.
See [Chip Lab](docs/chip-lab.md). All chip modes support an optional monophonic last-note-priority voice mode; the default is polyphonic.
The chip-specific library offers 521 mode/preset combinations, including all OPLL instrument-table selections and original FM, SID, pulse, wavetable and noise patches. Native register overrides include FM operator envelopes and levels, SID filter/ADSR, pulse duty, waveform and noise controls. Successful sound edits preserve the enabled ALSA input port, although held notes are released.

The local FM patch importer in the instrument keyboard accepts VOPM
(.opm), TFM Music Maker (.tfi) and VGM Music Maker (.vgi) files for
compatible four-operator chips. Filter, stage, apply and audition patches
using native registers; unsupported modulation fields are flagged.
VGM/VGZ logs yield partial OPN2/OPM instrument snapshots at note-on. The bank loader and library require the Qt editor; VGZ additionally requires build-time zlib. A persistent local patch library supports folder import, exact register deduplication, game/category tags, search and favorites. No third-party game bank is bundled. See
[local FM patch banks](docs/chip-lab.md#local-fm-patch-banks), [VGM extraction](docs/chip-lab.md#extract-fm-instruments-from-vgmvgz-logs), and [persistent library](docs/chip-lab.md#persistent-local-patch-library).

### LV2 qualification (Linux)

Open **Effect Builder → Effects → Scan LV2**; the catalog refreshes after qualification completes. Search for qualified effects, add a compatible node, edit its generated controls, and Apply. The Linux host uses your installed Lilv runtime, independent mono instances or matching multichannel layouts, and exact catalog-approved bundle/URI identities. Continuous controls can be bound to macros; direct parameter edits require Apply. Preview and A/B Audition use fresh instances. LV2 effects with a valid explicit latency report participate in graph compensation, fixed output budgets and audition alignment. Missing reports remain unknown; changes during processing stop the affected node until Apply. LV2 rack bypass remains excluded. URID map/unmap, bounded variable-size blocks, basic instantiation options, continuous sample-rate-scaled controls, named enumerations and block-rate CV inputs are supported. CV outputs are not routed; optional sidechain ports remain disconnected. Effects declaring native state can capture bounded self-contained scalar properties into graph presets; numeric controls remain editable. File-backed/compound state, other required extensions, instruments and plugin GUIs remain limited or unsupported. Only trust native plugins you intend to run inside OBS. See [LV2 qualification](docs/lv2-qualification.md).

See [Sound interop](docs/sound-interop.md) for MIDI excitation of the neural resonator.

### Neural Audio Lab

[Neural Audio](docs/neural-audio.md) provides native recurrent processing, local model import and training, and an interoperable ONNX export for LLL.Sound.
