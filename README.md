# HyperDSP

![HyperDSP audio effects and DSP hosting](docs/banner.gif)

[Project site](https://myrqyry.github.io/hyperdsp/) · [Effect Builder guide](docs/effect-builder.md) · [CI qualification](docs/ci.md)

HyperDSP is a standalone deterministic audio effects and DSP hosting plugin for OBS Studio, the audio counterpart to HyperShader. It provides native DSP filters, an Effect Graph runtime with a Qt Effect Builder dock, external plugin hosting (LADSPA, CLAP, LV2, Faust, Csound/Cabbage), MIDI and chip-emulation instruments, a Song Composer and Sequencer, a Sound Pad sampler, and a retro speech synthesizer. It is not part of Live Latent Lab.

## Table of Contents

- [Plugin Family](#plugin-family)
- [Build and Test (Linux)](#build-and-test-linux)
  - [Shared CI Packages](#shared-ci-packages)
- [Sources and Filters](#sources-and-filters)
  - [Input Sources (6)](#input-sources-6)
  - [Audio Filters (25)](#audio-filters-25)
- [Native DSP Filter Families and Graph IDs](#native-dsp-filter-families-and-graph-ids)
- [Effect Graph and Effect Builder Dock](#effect-graph-and-effect-builder-dock)
  - [Schema 1 Format and Limits](#schema-1-format-and-limits)
  - [Supported Graph Node Prefixes](#supported-graph-node-prefixes)
  - [Modulation Matrix and Custom Formula Waveforms](#modulation-matrix-and-custom-formula-waveforms)
  - [Effect Builder UI and Storage](#effect-builder-ui-and-storage)
- [Instruments, Composition, and Audio Tools](#instruments-composition-and-audio-tools)
  - [MIDI Instrument, Chip Lab, and MIDI Keyboard](#midi-instrument-chip-lab-and-midi-keyboard)
  - [Song Composer and Sequencer](#song-composer-and-sequencer)
  - [Sound Pad](#sound-pad)
  - [Retro Speech](#retro-speech)
- [External Plugins, Runtimes, and Tools](#external-plugins-runtimes-and-tools)
  - [Environment Variables](#environment-variables)
  - [Runtime Library Root and Expected Filenames](#runtime-library-root-and-expected-filenames)
  - [Config Paths and Helper Executables](#config-paths-and-helper-executables)
  - [CLI Inventory and Discovery](#cli-inventory-and-discovery)
- [Compile-Time Feature Flags](#compile-time-feature-flags)
- [OBS Procedure Handlers, Hotkeys, and Docks](#obs-procedure-handlers-hotkeys-and-docks)
  - [Procedure Handlers](#procedure-handlers)
  - [Hotkeys](#hotkeys)
  - [Frontend Docks](#frontend-docks)
- [Cross-Plugin Interoperability ABIs](#cross-plugin-interoperability-abis)
- [Architecture and File Layout](#architecture-and-file-layout)
- [Migration Status, Direction, and Provenance](#migration-status-direction-and-provenance)

## Plugin Family

| Plugin | Responsibility |
| --- | --- |
| HyperDSP | Deterministic audio effects |
| HyperShader | Deterministic video effects |
| Live Latent Lab.Sound | Audio AI/ML and derived signals |
| Live Latent Lab.Sight | Video AI/ML and derived signals |

Both deterministic effect plugins may optionally consume data published by either Lab plugin without owning inference or requiring its installation. HyperDSP must keep working independently.

## Build and Test (Linux)

Requires a C/C++ toolchain with C++20 support, CMake 3.20 or later, OBS development headers, libobs, Jansson and libsamplerate development headers/libraries, and LADSPA SDK headers (on Mint: `libjansson-dev`, `libsamplerate0-dev`, and `ladspa-sdk`). Convolution requires libsamplerate even with Clock Sync disabled. Run `tests/verify.sh` for a fresh Debug build and the configured CTest suite, including numerical DSP checks and real libobs audio capture. Qt widget tests require Qt 6 Widgets and the OBS frontend development library, not a separate Qt Test module. The LADSPA SDK `amp.so` fixture enables the LADSPA integration cases; the scanner and CLI fixture tests also require Python 3. No physical audio device is needed.

On Linux and macOS (including DSP-only builds), and Windows with the Qt frontend enabled, the default build uses Python 3 to fetch and build the pinned eSpeak NG renderer. For an offline build, configure CMake with `-DHYPERDSP_RETRO_RUNTIME_ARCHIVE=/path/to/espeak-ng-1.52.0.tar.gz` or omit the renderer with `-DHYPERDSP_BUILD_RETRO_RUNTIME=OFF`. These are direct CMake options; `tests/verify.sh` uses the defaults. See [Retro Speech](docs/retro-speech.md#computer-voice-families).

Uncompressed VGM extraction is built in; optional zlib development headers enable compressed VGZ import. See [runtime setup](docs/runtime-setup.md#optional-vgz-decompression).

On a headless Linux host with Xvfb available, run `xvfb-run -a tests/verify.sh` to provide a display for libobs.

Key CMake build toggles:

- `-DHYPERDSP_BUILD_BUILDER=OFF` — DSP-only module without Qt 6 Widgets / OBS frontend
- `-DHYPERDSP_BUILD_CLOCK_SYNC=OFF` — omit `hyperdsp_clock_sync_filter`
- `-DHYPERDSP_BUILD_RETRO_RUNTIME=OFF` — omit the bundled eSpeak NG renderer
- `-DHYPERDSP_RETRO_RUNTIME_ARCHIVE=/path/to/espeak-ng-1.52.0.tar.gz` — offline eSpeak NG build
- `-DHYPERDSP_PACKAGE_LAYOUT=legacy|modern` — `legacy` (default) for OBS 32 (`bin/64bit/hyperdsp.so`), `modern` for OBS 33 (`hyperdsp.so` at plugin root)

### Shared CI Packages

[Shared OBS plugin CI](.github/workflows/ci.yml) targets Linux x86-64, Windows x64, macOS Intel, and Apple Silicon with pinned OBS 32.2.0 and 33.0.3 SDKs. The versioned packages include the plugin, graph presets, licensing, the bundled speech renderer, and the effect-library/scanner tools. See [CI qualification](docs/ci.md) for the required test inventory and package checks. The exact hosted inventory contains 130 Linux, 119 Windows, and 120 macOS cases per SDK target; optional local external-runtime fixtures increase the configured count. See the [December 15 checkpoint](docs/ci.md#hosted-inventory-and-package-checkpoint-2026-12-15) for its historical verified local package correction.

At the December 25 source checkpoint `5fda0e0`, the [shared CI run](https://github.com/myrqyry/hyperdsp/actions/runs/51961727868) passed all four engine producers and the Linux x86-64 OBS 32.2.0 caller package. The seven remaining caller package verification jobs failed; the collector was skipped. The isolated [documentation site deployment](https://github.com/myrqyry/hyperdsp/actions/runs/51961727146) passed. Neither successful deployment nor the Linux package result qualifies the other platform/SDK targets.

Do not install two plugin layouts together. Windows packages use the corresponding native DLL layout; macOS packages use a signed-for-testing plugin bundle. Use the archive matching the installed OBS version and architecture.

## Sources and Filters

`src/plugin-main.cpp` registers 6 input sources and 23 unconditional audio filters, plus 2 optional audio filters gated by compile-time flags (`HYPERDSP_WITH_OPUS_LAB` and `HYPERDSP_WITH_CLOCK_SYNC`).

### Input Sources (6)

| OBS Source ID | Display Name | Output Flags | Default Engine / State | Sample Rate and Notes |
| --- | --- | --- | --- | --- |
| `hyperdsp_retro_speech` | HyperDSP Retro Speech | `OBS_SOURCE_AUDIO` | `klatt1` (`HYPERDSP_WITH_RETRO_RUNTIME`) or `sam` | 16 voice engines across 8 kHz, 10 kHz, 20 kHz, and 22.05 kHz native rates |
| `hyperdsp_midi_instrument` | HyperDSP MIDI Instrument / Chip Lab | `OBS_SOURCE_AUDIO` | `engine=1000` (Bass Finger), `gain=0.3` | 8–96 kHz stereo float planar; optional ALSA MIDI (`HYPERDSP_WITH_ALSA_MIDI`) |
| `hyperdsp_midi_keyboard` | HyperDSP MIDI Keyboard | `OBS_SOURCE_VIDEO \| OBS_SOURCE_INTERACTION` | `octave=4`, `octaves=2`, `height=160`, `channel=1`, `velocity=100` | Video-only interactive keyboard targeting a `hyperdsp_midi_instrument` UUID |
| `hyperdsp_song_composer` | HyperDSP Song Composer | `OBS_SOURCE_AUDIO` | `bpm=120`, `bars=4`, `swing=0`, 4 default tracks | 8–96 kHz stereo float planar; arranges 8 patterns across up to 32 bars |
| `hyperdsp_sequencer` | HyperDSP Sequencer | `OBS_SOURCE_AUDIO` | Same `Song` schema default as Song Composer | Pattern-focused workflow; importable into Song Composer |
| `hyperdsp_sound_pad` | HyperDSP Sound Pad | `OBS_SOURCE_AUDIO` | `pad_bank=0`, `pad_quantize=0` | 8–192 kHz stereo float planar; 4 banks × 16 pads (64 slots) |

### Audio Filters (25)

| OBS Filter ID | Display Name | Default Mode | Supported Format | Build Guard / Key Limits |
| --- | --- | --- | --- | --- |
| `hyperdsp_mic_filter` | HyperDSP Microphone DSP | `mic_type=1` (Dynamic) | 8–192 kHz, 1–8 ch | 6 procedural tone profiles + vibe/resonance sweep |
| `hyperdsp_native_filter` | HyperDSP Filter | `mode=1` (Low-pass) | 8–192 kHz, 1–8 ch | TPT SVF + feedforward comb; 1–4 stages (12–48 dB/oct), Resonant or Butterworth; 4 mod routes |
| `hyperdsp_dynamics_filter` | HyperDSP Dynamics | `mode=1` (Compressor) | 8–192 kHz, 1–8 ch | Linked peak detector; optional audio-rate `sidechain_source`; 4 mod routes; telemetry |
| `hyperdsp_dynamic_eq_filter` | HyperDSP Dynamic EQ | `mode=1` (Dynamic EQ / de-esser) | 8–192 kHz, 1–8 ch | Constant-Q bandpass detector; optional audio-rate `sidechain_source`; telemetry |
| `hyperdsp_transient_filter` | HyperDSP Transient | `mode=1` (Transient shaper) | 8–192 kHz, 1–8 ch | Broadband and 3-band Linkwitz-Riley onset/decay shaping; telemetry |
| `hyperdsp_stereo_filter` | HyperDSP Stereo | `mode=1` (Stereo imaging) | 8–192 kHz, **2 ch only** | Mid/side gain, width, balance; 250 ms correlation/fold-down meter |
| `hyperdsp_surround_filter` | HyperDSP Surround | `mode=0` (Bypass) | 8–192 kHz, **5.1 (6 ch) / 7.1 (8 ch)** | Stereo-safe upmix, immersive upmix, direct speaker trim; default `output_db=-3` |
| `hyperdsp_multiband_filter` | HyperDSP Multiband | `mode=1` (Three-band compressor) | 8–192 kHz, 1–8 ch | 4th-order Linkwitz-Riley crossover (60–500 Hz, 1000–8000 Hz, clamped to `0.45 × rate`); telemetry |
| `hyperdsp_color_filter` | HyperDSP Color (Distortion / Bitcrusher) | `mode=1` (Tanh saturation) | 8–192 kHz, 1–8 ch | 1×/2×/4× linear-phase FIR oversampling (24-sample latency when >1×, disabled for Bypass/Crush); 4 mod routes |
| `hyperdsp_pedal_filter` | HyperDSP Pedals | `mode=1` (Classic overdrive) | 8–192 kHz, 1–8 ch | 8 guitar pedal models (CV_DSP); native rate, no oversampling |
| `hyperdsp_amp_filter` | HyperDSP Amplifier | `mode=1` (American clean) | 8–192 kHz, 1–8 ch | 13 amp/tone-stack/preamp/power-stage combinations (CV_DSP) |
| `hyperdsp_neural_filter` | HyperDSP Neural Audio | `mode=0` (Bypass) | **48 kHz only**, 1–8 ch | Built-in NNComp RNN/GRU/LSTM (8 units, 1 layer) or `HNN1` files (≤1 MiB, 1–32 hidden, 1–4 layers) |
| `hyperdsp_time_filter` | HyperDSP Time (Delay / Chorus / Pitch) | `mode=1` (Echo / delay) | 8–192 kHz, 1–8 ch | Echo/Ping-pong/Beat repeat support optional Timeline BPM divisions; 4 mod routes |
| `hyperdsp_space_filter` | HyperDSP Space (Phaser / Reverb) | `mode=1` (Phaser) | 8–192 kHz, 1–8 ch | 2–12-stage phaser or 4-line Hadamard FDN reverb; 4 mod routes |
| `hyperdsp_spectral_filter` | HyperDSP Spectral | `mode=1` (Spectral gate) | 8–192 kHz, 1–8 ch | 1024-pt FFT (256 hop, 1024-sample latency when active); 4 mod routes |
| `hyperdsp_formant_filter` | HyperDSP Formant | `mode=1` (Vowel morph) | 8–192 kHz, 1–8 ch | 5 vowel targets (`A`, `E`, `I`, `O`, `U`) or 3 custom bands; 4 mod routes |
| `hyperdsp_vocoder_filter` | HyperDSP Vocoder | `bands=16`, `carrier=0` (Saw) | 8–192 kHz, 1–8 ch | 4–32 bands; saw/pulse/triangle/noise carriers; YIN pitch tracking, harmony, vibrato, consonant blend |
| `hyperdsp_convolution_filter` | HyperDSP Convolution | `ir_path=""`, `mix=1`, `gain_db=0` | 8–192 kHz, 1–8 ch | Partitioned FFT IR (128/1024); WAV ≤32 MiB, ≤4 s, PCM16/24/32 or float32; true-stereo 4-ch IR for stereo; 0–200 ms pre-delay; 0–1000 ms crossfade |
| `hyperdsp_retro_space_filter` | HyperDSP Retro Space (SC-55) | `character=4` (Hall 2), `mix=0.35` | 8–192 kHz, **1–2 ch** | EmuSC reverb + chorus at native 32 kHz (0-sample latency at 32 kHz; sinc resampled otherwise); 8 ms character fade |
| `hyperdsp_ladspa_filter` | HyperDSP LADSPA | `mix=1`, `lfo_target=0` | 8–192 kHz, mono-per-ch or 2-ch stereo | Hard-RT LADSPA only; max 256 ports; 4 mod routes + `legacy_lfo` group; unknown latency |
| `hyperdsp_faust_filter` | HyperDSP Faust (trusted DSP) | `trusted=false`, `path=""` | 8–192 kHz, 1–8 ch | Dynamic `libfaust` 2.x interpreter; `.dsp` ≤256 KiB; ≤64 controls; trusted opt-in required |
| `hyperdsp_csound_filter` | HyperDSP Csound / Cabbage (trusted DSP) | `trusted=false`, `path=""` | 8–192 kHz, 1–8 ch | Dynamic Csound 6 (matching `MYFLT`); `.csd` ≤256 KiB; `ksmps` 1–256; ≤64 controls; Cabbage 3 JSON metadata; trusted opt-in required |
| `hyperdsp_graph_filter` | HyperDSP Graph | Empty passthrough graph | 8–192 kHz, 1–8 ch | Schema 1 DAG; A/B snapshots + hotkeys; live parameter patching; fixed latency budget 0–16384 samples |
| `hyperdsp_opus_lab_filter` | HyperDSP Opus Lab | `bitrate=32`, `voice=true`, `mix=1` | **48 kHz only, 1–2 ch** | `HYPERDSP_WITH_OPUS_LAB`; 20 ms frames; simulated loss, FEC, LACE/NoLACE neural PLC, DRED (+40 ms), BWE, optional worker mode (+40 ms) |
| `hyperdsp_clock_sync_filter` | HyperDSP Clock Sync | `clock=0`, `quality=1`, `limit_ppm=1000` | 8–192 kHz, 1–8 ch | `HYPERDSP_WITH_CLOCK_SYNC`; libsamplerate PI clock-drift adapter; ±50–2000 ppm limit; max 8192 input frames/packet |

*Note on `hyperdsp_mic_filter`*: Unrecognized `mic_type` values (including saved value `7`) resolve to `0` (Bypass) rather than mapping to another preset.

*Note on `hyperdsp_opus_lab_filter`*: Nominal delay is `2 × 960 + lookahead` samples (~46.5 ms) in synchronous mode, `4 × 960 + lookahead` with `dred=true` (+40 ms), and an extra `2 × 960` samples (1920 samples, 40 ms) when `async_codec=true`.

## Native DSP Filter Families and Graph IDs

`src/effect-library.hpp` exposes 15 native families (70 active modes) for catalog search and Effect Builder node IDs. Node IDs follow `native:<source_id>:<mode>` except Microphone DSP, which uses `native:mic_modeler_filter:<mode>`.

| Filter Source ID | Graph Node ID Pattern | Active Modes |
| --- | --- | --- |
| `hyperdsp_mic_filter` | `native:mic_modeler_filter:<1..6>` | 1 Dynamic, 2 Condenser, 3 Ribbon, 4 Telephone, 5 Vintage radio, 6 Tape |
| `hyperdsp_native_filter` | `native:hyperdsp_native_filter:<1..9>` | 1 Low-pass, 2 High-pass, 3 Band-pass, 4 Notch, 5 Peaking EQ, 6 Low shelf, 7 High shelf, 8 Comb, 9 All-pass |
| `hyperdsp_dynamics_filter` | `native:hyperdsp_dynamics_filter:<1..4>` | 1 Compressor, 2 Downward expander, 3 Noise gate, 4 Sample-peak limiter |
| `hyperdsp_dynamic_eq_filter` | `native:hyperdsp_dynamic_eq_filter:1` | 1 Dynamic EQ / de-esser |
| `hyperdsp_transient_filter` | `native:hyperdsp_transient_filter:<1..2>` | 1 Transient shaper, 2 Three-band transient shaper |
| `hyperdsp_stereo_filter` | `native:hyperdsp_stereo_filter:1` | 1 Stereo imaging (2 ch only) |
| `hyperdsp_multiband_filter` | `native:hyperdsp_multiband_filter:1` | 1 Three-band compressor |
| `hyperdsp_color_filter` | `native:hyperdsp_color_filter:<1..6>` | 1 Tanh saturation, 2 Cubic soft clipping, 3 Hard clipping, 4 Wavefolding, 5 Bitcrusher / sample hold, 6 Damped wavefolding |
| `hyperdsp_time_filter` | `native:hyperdsp_time_filter:<1..7>` | 1 Echo / delay, 2 Ping-pong delay, 3 Chorus, 4 Flanger, 5 Vibrato, 6 Retro pitch shifter, 7 Beat repeat / stutter |
| `hyperdsp_space_filter` | `native:hyperdsp_space_filter:<1..2>` | 1 Phaser, 2 Algorithmic reverb |
| `hyperdsp_spectral_filter` | `native:hyperdsp_spectral_filter:<1..5>` | 1 Spectral gate, 2 Spectral freeze, 3 Spectral smear, 4 Pitch shift, 5 Frequency shift |
| `hyperdsp_formant_filter` | `native:hyperdsp_formant_filter:<1..2>` | 1 Vowel morph, 2 Custom resonator bank |
| `hyperdsp_pedal_filter` | `native:hyperdsp_pedal_filter:<1..8>` | 1 Classic overdrive, 2 Vintage hard distortion, 3 Vintage fuzz, 4 Chainsaw metal, 5 Sustainer, 6 Pedal phaser, 7 Manual wah, 8 Performance wah |
| `hyperdsp_amp_filter` | `native:hyperdsp_amp_filter:<1..13>` | 1 American clean, 2 British crunch, 3 Modern high gain, 4 British chime, 5–8 tone stacks, 9 Triode preamp, 10–13 power amps (EL34/6L6/KT88/EL84) |
| `hyperdsp_neural_filter` | `native:hyperdsp_neural_filter:<1..3>` | 1 NNComp RNN 8, 2 NNComp GRU 8, 3 NNComp LSTM 8 (48 kHz only) |

## Effect Graph and Effect Builder Dock

### Schema 1 Format and Limits

`src/framework/dsp/graph_json.hpp` parses strict JSON (duplicate keys rejected) with a **64 KiB** (65,536-byte) document limit:

```json
{
  "schema": 1,
  "nodes": [
    {
      "effect": "gain",
      "params": { "gain_db": 0.0 },
      "inputs": [{ "source": -1, "weight": 1.0 }]
    }
  ],
  "output": 0,
  "controls": [],
  "routes": [],
  "bypass_racks": []
}
```

- **Top-level allowed keys:** `schema` (must equal `1`), `nodes`, `output` (`-1` for empty passthrough or node index), `controls`, `routes`, `bypass_racks`.
- **Node allowed keys:** `effect` (≤4096 chars), `inputs` (1–8 edges), `params`, `clap_state`, `lv2_state`, `bypass` (bool soft crossfade), `trusted` (bool; required exclusively for `faust:` and `csound:` nodes).
- **Edge allowed keys:** `source` (`-1` for graph input or node index), `weight` (finite, `|weight| ≤ 4`). Graphs must be acyclic with every node contributing to `output`.
- **Control allowed keys:** `id` (`[A-Za-z0-9_]{1,32}`, unique), `name` (1–80 bytes), `default` (`0..1`), `bindings` (1–16 per control, each with `node`, `parameter`, `low`, `high`).
- **Route allowed keys:** `control`, `source` (`1..20`), `shape` (`0..4`), `rate` (`0.05..20`), `amount` (`-1..1`), `attack` (`1..200`), `release` (`10..2000`), `sensitivity` (`-24..24`), `channel` (≤160), `category` (≤256), `formula` (≤256).
- **Structural limits:**

| Item | Maximum |
| --- | --- |
| Nodes | 16 |
| Edges (total / per node) | 32 / 8 |
| Exposed controls | 8 |
| Control bindings (total / per control) | 32 / 16 |
| Modulation routes | 4 |
| Bypass rack groups | 31 (connected, single upstream input and single output node; `ladspa:` and `lv2:` excluded) |
| Params per node | 259 (`ladspa:` / `clap:` / `lv2:`), 64 (`faust:` / `csound:`), 24 (native) |
| Native state payload | 24 KiB raw (`clap_state` requires empty `params`; `lv2_state` uses `HDLV2S1` POD scalar format) |

Filter-level settings (`src/graph-filter.cpp`): `graph_json` (default `{"schema":1,"nodes":[],"output":-1}`), `graph_transition_ms` (`0..10000`, default `0`), `graph_crossfade_ms` (`0..10000`, default `0`; normally requires equal known output latency), `graph_elastic_transition` (default false; experimental native-latency handoff with a bounded adjustment), and `graph_latency_samples` (`0..16384`, default `0` = native). A/B snapshots reside in `graph_preset_a` / `graph_preset_b`, and the last accepted graph persists in `graph_last_good` / `graph_last_good_latency_samples` for startup recovery. Bundled presets live in [examples/graphs](examples/graphs/) and install under `data/graphs/`; see [Effect Graph](docs/effect-graph.md) and [Presets](docs/presets.md).

### Supported Graph Node Prefixes

Beyond the 15 families above, `src/framework/dsp/effect_graph.hpp` supports:

| Effect String / Prefix | Build Guard / Platform | Notes |
| --- | --- | --- |
| `gain` | Always | `gain_db` in `-24..24` (step `0.1`) |
| `native:hyperdsp_vocoder_filter:1` | Always | Vocoder node (`bands`, `carrier`, `pitch_mode`, and continuous `vocoder_parameters`) |
| `native:hyperdsp_retro_space_filter:1` | `HYPERDSP_RETRO_SPACE_GRAPH` | 1–2 ch; SC-55 character/reverb/chorus params + send/mix/gain |
| `native:hyperdsp_convolution_filter:1` | `HYPERDSP_CONVOLUTION_GRAPH` | Synthetic damped-noise IR (`decay_ms` 20–3000 default 250, `predelay_ms` 0–200 default 0, `damping` 0–1 default 0.5, `mix` default 0.5, `gain` 0–4 default 1.0) |
| `faust:<absolute .dsp path>` | `HYPERDSP_FAUST_GRAPH` | Requires `"trusted": true`; max 256 KiB; ≤64 controls; `libfaust` 2.x interpreter |
| `csound:<absolute .csd path>` | `HYPERDSP_CSOUND_GRAPH` | Requires `"trusted": true`; max 256 KiB; ≤64 controls; Csound 6 double-precision |
| `ladspa:<path>\t<label>` | Always | Must exist in scanned LADSPA catalog; latency marked unknown |
| `clap:<path>\t<id>` | Linux or `HYPERDSP_CLAP_MAIN_OWNER` | Must exist in scanned CLAP catalog; max latency 16,384 samples; optional `clap_state` (≤24 KiB) |
| `lv2:<bundle.lv2>\t<uri>` | Linux (`__linux__`) | Must exist in qualified LV2 catalog (16,384-frame PCM qualification); max latency 16,384 samples; optional `lv2_state` (≤24 KiB) |

Standalone `hyperdsp_ladspa_filter` hosts LADSPA libraries only; CLAP and LV2 effects run in `hyperdsp_graph_filter`, and CLAP instruments run in MIDI Instrument, Song Composer, and Sequencer.

### Modulation Matrix and Custom Formula Waveforms

Up to 4 modulation slots (`modulation_slots = 4`) are shared across `native`, `color`, `dynamics`, `time`, `space`, `spectral`, `formant`, `ladspa`, and `graph` filters. Source IDs `0..20`:

| ID | Source | Notes |
| --- | --- | --- |
| `0` | Off | Inactive |
| `1` | LFO | Shapes: `0` Sine, `1` Triangle, `2` Square, `3` Saw, `4` Custom formula; rate `0.05..20` Hz |
| `2` | Input envelope | Attack `1..200` ms, release `10..2000` ms |
| `3–5` | Bass / Mid / Treble energy | Linked Butterworth edges at 250 Hz and 2500 Hz; sensitivity `-24..24` dB |
| `6` | Sound category / pitch | Polls `lll.sound.yamnet_classifier_source`, `lll.sound.micro_vad` (`sound_signal_read_v1`), or `lll.sound.crepe_pitch` (`sound_signal_pitch_v1`: `Pitch confidence`, `Pitch height`, `Pitch voiced`) |
| `7` | Sight motion energy | Polls `lll.sight.u2net_filter` via `sight_motion_read_v1` (500 ms max age) |
| `8–10` | Sight hand X / Y / pinch closeness | Private `lll.sight.tracking_receiver_filter` calling `sight_tracking_list_v1` / `sight_tracking_read_v1` (first reported hand, 500 ms max age) |
| `11` | Sidechain audio peak | Weak audio capture tap on an eligible audio input source (150 ms freshness; 8192-sample `SidechainRing` for audio-rate Dynamics/Dynamic EQ) |
| `12` | Audience participation (Synapse) | Calls `timeline_audience_envelope_v1` on module `timeline` (750 ms freshness) |
| `13–20` | Music intent (8 lanes) | Beat, Accent, Vocal phrase, Lyric emphasis, Chorus power, Breakdown relief, Transition fill, Silence tension via `timeline_music_intent_v1` (100 ms freshness) |

Custom formula waveforms (`shape = 4`) compile off the audio thread via `src/formula-curve.cpp` (TinyExpr) into a 256-point periodic curve clamped to `[-1, 1]`. Expressions are limited to 256 ASCII characters using digits, whitespace, `.+-*/%^()`, and identifiers: `p`, `pi`, `e`, `sin`, `cos`, `abs`, `sqrt`, `floor`, `ceil`, `exp`, `ln`, `log`, `tan`, `atan`, `tanh`. See [Formula modulation](docs/formula-modulation.md).

### Effect Builder UI and Storage

With `HYPERDSP_WITH_BUILDER`, `src/ui/effect_builder.cpp` registers the **HyperDSP Effect Builder** dock (`hyperdsp.effect_builder`) on `OBS_FRONTEND_EVENT_FINISHED_LOADING` with 9 tabs: **Effects**, **Inspector**, **Controls**, **Modulation**, **Monitor**, **Preview**, **Audition**, **Presets**, and **Racks**.

- **Editing:** The graph library includes Vocoder, RetroSpace and Convolution modes, and opens native Faust / Csound script pickers when compiled with those graph engines. Scripts require explicit local-code trust in the Inspector; changing a script path clears that trust. Up to 64 undo/redo steps, auto-layout, cable splicing, rack group collapse/bypass, and opt-in **Live parameters** mode calling `hyperdsp_graph_patch_v1`.
- **Monitor:** Reads `hyperdsp_graph_monitor_v3` (1024-sample window, 1 s lease / 500 ms freshness) for waveform/spectrum, stereo vectorscope, observed spectrum difference, and per-node telemetry/profiling.
- **Preview:** Off-thread 0.5 s synthetic tone render passing `draft_external_allowlist(raw)` (scanned CLAP and qualified LV2 on Linux; excludes `ladspa:` nodes). Linear stationary graphs (`gain` and `hyperdsp_native_filter` with no routes) also compute a 32,768-point impulse FFT magnitude curve.
- **Audition:** Off-thread 3 s synthetic tone (Sine, Pink noise, Log sweep) or local PCM16 WAV (≤32 MiB, truncated to 8 s) passing `draft_external_allowlist(raw)` (scanned CLAP and qualified LV2 on Linux; excludes `ladspa:` nodes), rendered for latency-aligned A/B playback through `hyperdsp-audition-playback` (5 s device-list timeout, 15 s playback timeout, −12 dBFS digital peak ceiling).
- **Persistence (`src/ui/builder_storage.hpp`):** Editor documents (`version: 1`, or `version: 2` with `groups`), 96 KiB file limit, 500 ms autosave to `recovery.json`, plus `previous.json` and `presets/<32-hex-id>.json`.

## Instruments, Composition, and Audio Tools

### MIDI Instrument, Chip Lab, and MIDI Keyboard

`hyperdsp_midi_instrument` hosts:

- **Bass Finger (`engine=1000`, default):** Monophonic last-note-priority bass synth with 9 presets (`Finger Bass`, `Round Sub`, `Pick Attack`, `Warm Motown`, `Driven Bass`, `Soft Fretless`, `Palm Mute Thump`, `Slap Clank`, `Synth Sub Lock`) and 11 override fields (`-1` inherits preset). See [Bass Finger](docs/bass-finger.md).
- **Chip Lab (`engine=1..36`):** 36 emulated sound chips across YMFM, emu76489, emu2212, reSID, GME, and Stella TIA (`YM2612`, `YM2151`, `YMF262 (OPL3)`, `YM3438`, `YMF276`, `YM2164`, `YM3526`, `YM3812`, `Y8950`, `YMF289B`, `YM2203`, `YM2608`, `YM2610`, `YM2610B`, `YMF288`, `YM2149`, `SN76489`, `NES (2A03 APU)`, `Game Boy (DMG APU)`, `PC Engine (HuC6280 PSG)`, `SID 6581/8580 (PAL/NTSC)`, `Konami SCC/SCC+`, `YM2413`, `YM2423`, `YMF281`, `VRC7`, `YM2414 (OPZ)`, `VRC6`, `POKEY`, `Namco 163`, `Sunsoft 5B`, `Atari TIA`). Supports optional monophonic mode (`chip_mono`), 66 hardware register override keys (`chip_*`, `-1` inherits preset), and 32-sample custom wave RAM hex keys (`chip_custom_gb`, `chip_custom_hes`, `chip_custom_scc`, `chip_custom_sccplus`, `chip_custom_n163`). See [Chip Lab](docs/chip-lab.md).
- **Impulse exciter (`engine=1003`):** Velocity-scaled impulse generator for external resonator filters (note-ons sum per 10 ms render block).
- **SoundFont (`engine=0`):** Dynamic FluidSynth 2.x (`fluid_version` major `== 2`), `.sf2`/`.sf3` files up to 512 MiB, 128 polyphony, 16 MIDI channels.
- **CLAP synthesizer (`engine=1002`):** Linux (or `HYPERDSP_CLAP_MAIN_OWNER`); zero-latency mono/stereo CLAP instruments from the scanned catalog.

With `HYPERDSP_WITH_BUILDER`, **Play / edit instrument** opens the 24-key momentary piano keyboard with `InstrumentVisuals` (FM algorithm diagram and operator ADSR, SID waveform/ADSR, 32-sample wave RAM painter, and local FM patch import for `.opm`, `.tfi`, `.vgi`, `.vgm`, `.vgz`). Patch files cap at 2 MiB (`.opm`/`.tfi`/`.vgi`) or 16 MiB (`.vgm`/`.vgz`, with `.vgz` requiring `HYPERDSP_VGM_ZLIB`). VGM/VGZ extraction targets `YM2612`, `YM3438`, `YMF276`, `YM2151`, and `YM2164`. The local patch library (`patches-v1.json`) stores up to 20,000 entries, 100,000 origin aliases, and 64 MiB. See [MIDI Instrument](docs/midi-instrument.md) and [keyboard and instrument controls](docs/instrument-controls.md).

### Song Composer and Sequencer

Both `hyperdsp_song_composer` and `hyperdsp_sequencer` share `src/framework/dsp/song_composer.hpp` (4 tracks, 8 patterns, 16 steps/pattern, up to 32 bars, 40–300 BPM, 0–100% swing, 480 PPQN rational clock). Default tracks are SN76489 (`17`), NES (`19`), YM2612 (`1`), and Bass Finger (`1000`). Chords support `Single`, `Fifth`, `Major`, `Minor`, `Sus2`, `Sus4`, `Diminished`, and `Augmented` (capped by hardware voice limits). See [Sequencer and Song Composer](docs/song-composer.md).

- **Serialization:** Decodes JSON schemas `1..11` (≤1 MiB); encodes schema `6`, `7` (shapes), `8` (CLAP tracks), `9` (CLAP parameter overrides), `10` (CLAP binary state ≤64 KiB hex-encoded), or `11` (sample duration warp `50..200%`).
- **Editor UI (`src/ui/song_composer_dialog.cpp`):** Mounts directly inside OBS Properties for matching sources (or standalone dialog) with 4 tabs: **Channel rack** (including Euclidean rhythm generator and WAV drag/drop), **Piano roll**, **Mixer** (live fader/pan/mute/solo + peak meters), and **Shape sequencer** (polygon-to-melody generator with 6 scales).
- **Sampler and CLAP patch dialogs:** Non-destructive WAV trim/root/transpose/duration (50–200% pitch-preserving via DSPark)/ADSR/reverse/loop/gate editor; reusable CLAP presets (`clap-presets/<32-hex-id>.json`, ≤196,608 bytes) and isolated native editor launch (`hyperdsp-clap-editor` on Linux/X11).
- **Import/Export and Analysis:** Standard MIDI File format 1 export (`.mid`/`.midi`) and format 0/1 import (≤4 MiB, ≤64 tracks, ≤4096 notes, excludes percussion channel 9); optional audio transcription via FFmpeg (22.05 kHz mono, ≤600.1 s) + local Sound Basic Pitch worker (5-minute timeout); 48 kHz stereo PCM16 WAV export; offline visualization via local `tools/songsee` (1200×900 PNG, 9 views, `GOMEMLIMIT=256MiB`, `GOMAXPROCS=2`, 60 s timeout).

### Sound Pad

`hyperdsp_sound_pad` provides 4 banks × 16 pads (64 slots) with a 64 MiB shared decoded PCM cache. See [Sound Pad](docs/sound-pad.md) and [DSPark integration](docs/dspark-integration.md).

- **WAV constraints (`src/framework/dsp/wav_audio.hpp`):** ≤32 MiB, ≤10 s (≤4 s for convolution IRs), PCM8/16/24/32 or float32 (IRs exclude PCM8), 8–192 kHz resampled offline via libsamplerate.
- **Per-pad controls:** Gain (`0..2`), trim (`0..999` / `1..1000‰`), pitch-preserving duration (`50..200%` via DSPark), choke group (`0..16`), playback mode (`0` One-shot, `1` Gate, `2` Toggle, `3` Loop), MIDI note (`-1..127`) and channel (`0` any, `1..16`), 15 s MIDI learn, optional Timeline launch quantization (`0` Immediate, `1` Sixteenth, `2` Beat, `3` Bar).
- **Analysis and loop tools:** Peak-onset slicing (`pad_slices.hpp`), spectral attack slicing at 3 sensitivities and tempo estimation (`pad_spectral.cpp`, 32 MiB budget), crossfade loop finder and exact beat-period loop region preparation (`pad_loop.cpp`).
- **Appearance (`src/ui/sound_pad_panel.cpp`, `src/ui/pad_svg.hpp`):** 11 built-in vector icons, `#RRGGBB` color override, custom raster icon import (≤8 MiB, ≤4096 px/side, scaled to 64×64 PNG ≤64 KiB), optional static SVG subset (`HYPERDSP_WITH_PAD_SVG`, ≤64 KiB, optional text-color tinting).
- **Soundcn browser (`HYPERDSP_WITH_SOUNDCN`):** Fetches Kenney CC0 MP3 samples from commit `7cbfbb3f56e8548b81fb26410bdcea657447d087` of `kapishdima/soundcn` (catalog ≤2 MiB, asset ≤512 KiB, decoded MP3 ≤256 KiB) and converts them via local `ffmpeg` to 48 kHz stereo PCM16 WAV under `<config>/samples/soundcn/<revision>/`.

### Retro Speech

`hyperdsp_retro_speech` exposes 16 voice engines (`src/retro-speech-source.cpp`). See [Retro Speech](docs/retro-speech.md).

| Engine ID | Native Rate | Backend and Input Constraints |
| --- | --- | --- |
| `sam` | 22.05 kHz | User-supplied ABI-v1 bridge (`sam/` runtime folder); 1–80 ASCII chars; supports `sing` and `phonetic` |
| `klatt1`..`klatt5`, `espeak`, `espeak_robot` | 22.05 kHz | Packaged `retro-runtime/espeak-ng` + `espeak-ng-data` (non-Windows, or Windows with `HYPERDSP_WITH_BUILDER`); `espeak_range` `0..99`, `espeak_gap` `0..30` |
| `echo_ii` | 8 kHz | Local `echotalk/say` helper + user-supplied `textalker.dsk` (≤4 MiB) |
| `tms5220_lpc` | 8 kHz | Built-in native TMS5220 core; LSB-first hex stream (≤8192 chars, ≤380 frames, stop frame `15`, <10 s) |
| `tms5220_text` | 8 kHz | eSpeak NG analysis → built-in Levinson-Durbin LPC encoder → native TMS5220 core |
| `kelly_lochbaum` | 20 kHz | Built-in oral/nasal waveguide (`PHONE:ms:Hz` or `PHONE:ms:startHz:endHz`, 34 phones, ≤64 cues, ≤9 s); 10-section 20 kHz or 40-section 80 kHz internal (`measured_high_resolution`) |
| `kelly_lochbaum_text` | 20 kHz | eSpeak NG phoneme frontend (`-q -x --sep=_`) → waveguide (`tract_expression` `0..100%`) |
| `klatt80` | 10 kHz | Built-in clean-room cascade/parallel formant frames; up to 256 frames / 9 s, pitch/rate and breathiness controls |
| `sc01_style` | 10 kHz | Built-in clean-room analog formants; up to 128 phoneme tokens / 9 s, inflection and formant controls |
| `sp0256_style` | 10 kHz | Built-in clean-room 12-pole LPC allophones; up to 128 tokens / 9 s, formant/bandwidth and noise controls |

Text sequence mode (`sequence_mode=true`, ≤2048 bytes, ≤32 lines, ≤8 total phrases, ≤20 s output) supports `@voice PITCH SPEED MOUTH THROAT`, `@pause MS` (`0..5000`), `@tempo BPM` (`40..300`), `@rest TICKS` (`1..32` sixteenths), and `@repeat N` (`1..8`). Playback shaping applies `dac_bits` (`2..16`), `sample_hold` (`1..16`), `volume` (`0..1`), `repeat_count` (`1..16`), and `repeat_gap` (`0..5000` ms).

## External Plugins, Runtimes, and Tools

See [external effects](docs/external-effects.md), [CLAP qualification](docs/clap-qualification.md), [LV2 qualification](docs/lv2-qualification.md), [Faust](docs/faust.md), [Csound](docs/csound.md), and [runtime setup](docs/runtime-setup.md).

### Environment Variables

| Variable | Effect | Source |
| --- | --- | --- |
| `HYPERDSP_RUNTIME_ROOT` | Absolute override directory for `fluidsynth`, `csound`, `faust`, `sam`, and `echotalk`. When set and non-empty, disables system library search and packaged fallbacks (`exclusive_runtime_root()`). | `src/platform/runtime_library.hpp` |
| `HYPERDSP_CATALOG` | Overrides `<config>/ladspa-catalog.json` | `src/ladspa-catalog.hpp` |
| `HYPERDSP_CLAP_CATALOG` | Overrides `<config>/clap-catalog.json` | `src/clap-catalog.hpp` |
| `HYPERDSP_LV2_CATALOG` | Overrides `<config>/lv2-catalog.json` | `src/lv2-catalog.hpp` |
| `HYPERDSP_CHIP_LIBRARY_ROOT` | Overrides `<config>/chip-patch-library` | `src/ui/chip_patch_library.hpp` |
| `HYPERDSP_CLAP_PRESET_ROOT` | Overrides `<config>/clap-presets` | `src/ui/clap_preset_storage.hpp` |

### Runtime Library Root and Expected Filenames

By default, `src/plugin-main.cpp` sets the runtime root to `obs_module_config_path("runtimes")`. When `HYPERDSP_RUNTIME_ROOT` is unset, `RuntimeLibrary` checks `<runtime_root>/<id>/` first and then falls back to OS library loading (checking `/opt/homebrew/lib` and `/usr/local/lib` on macOS, `LOAD_LIBRARY_SEARCH_SYSTEM32 | LOAD_LIBRARY_SEARCH_USER_DIRS` on Windows).

| Subdirectory (`<id>`) | Linux | Windows | macOS |
| --- | --- | --- | --- |
| `fluidsynth` (FluidSynth 2.x API) | `libfluidsynth.so.3` | `libfluidsynth-3.dll`, `libfluidsynth.dll`, `fluidsynth.dll` | `libfluidsynth.3.dylib`, `libfluidsynth.dylib` |
| `csound` (Csound 6 double) | `libcsound64.so.6.0`, `libcsound64.so.6` | `csound64.dll`, `libcsound64.dll` | `libcsound64.6.0.dylib`, `libcsound64.dylib` |
| `faust` (Faust 2.x interpreter) | `libfaust.so.2` | `libfaust.dll`, `faust.dll` | `libfaust.2.dylib`, `libfaust.dylib` |
| `sam` (ABI v1) | `libvoice_sam_experimental.so` | `voice_sam_experimental.dll` | `libvoice_sam_experimental.dylib` |
| `echotalk` | `say`, `textalker.dsk`, `LICENSE`, `THIRD_PARTY_LICENSES.md` | `say.exe`, `textalker.dsk`, `LICENSE`, `THIRD_PARTY_LICENSES.md` | `say`, `textalker.dsk`, `LICENSE`, `THIRD_PARTY_LICENSES.md` |

### Config Paths and Helper Executables

Paths resolved via `obs_module_config_path(...)`:

- `runtimes/` — external runtime libraries and EchoTalk assets
- `ladspa-catalog.json`, `clap-catalog.json`, `lv2-catalog.json` — local plugin scan catalogs (admission authority for graph and instrument loading)
- `effect-builder/` — `recovery.json`, `previous.json`, `presets/<32-hex-id>.json`
- `chip-patch-library/patches-v1.json` — imported FM patch bank library
- `clap-presets/<32-hex-id>.json` — reusable CLAP parameter/state presets
- `samples/soundcn/<revision>/` — cached WAV samples and provenance JSON
- `retro-historical/echotalk/textalker.dsk` — fallback disk path when `HYPERDSP_RUNTIME_ROOT` is unset
- `tools/songsee` (`tools/songsee.exe` on Windows) — optional Song Analysis helper

Paths resolved via `obs_module_file(...)` or adjacent to the module binary (`tools/`, `../../tools/`, `../Resources/tools/`):

- `graphs/` — bundled Effect Builder preset graphs
- `retro-runtime/espeak-ng` (`.exe` on Windows) + `espeak-ng-data/`
- `retro-historical/echotalk/say` (`.exe` on Windows) — fallback helper when `HYPERDSP_RUNTIME_ROOT` is unset
- `scan-ladspa.py` + `hyperdsp-ladspa-probe` (`.exe`), `scan-clap.py` + `hyperdsp-clap-probe` (`.exe`), `scan-lv2.py` + `hyperdsp-lv2-probe` (invoked with `python3` on POSIX, `python` on Windows)
- `hyperdsp-audition-playback` (`.exe`) — Audition tab audio playback helper
- `hyperdsp-clap-editor` — Linux/X11 (`DISPLAY` required, `QT_QPA_PLATFORM=xcb`) out-of-process CLAP plugin GUI host

### CLI Inventory and Discovery

```sh
build/hyperdsp-effects --search "pitch"
build/hyperdsp-effects --format ladspa --channels 1 --json
python3 tools/scan-ladspa.py --probe build/hyperdsp-ladspa-probe
python3 tools/scan-clap.py --inspect --probe build/hyperdsp-clap-probe
build/hyperdsp-clap-probe list /usr/lib/clap/3BandEQ.clap
build/hyperdsp-clap-probe inspect /usr/lib/clap/3BandEQ.clap studio.kx.distrho.MVerb
build/hyperdsp-clap-probe check /usr/lib/clap/3BandEQ.clap studio.kx.distrho.MVerb 3 -6
```

## Compile-Time Feature Flags

| Macro | Effect |
| --- | --- |
| `HYPERDSP_WITH_BUILDER` | Enables Qt UI components: Effect Builder dock, Filter Analysis dialogs, Vocoder Pitch keyboard, MIDI Instrument keyboard/visuals, Song Composer/Sequencer editors, Sound Pad docks, runtime file import/download/folder buttons, and Windows QProcess speech launchers |
| `HYPERDSP_WITH_OPUS_LAB` | Registers `hyperdsp_opus_lab_filter` |
| `HYPERDSP_WITH_CLOCK_SYNC` | Registers `hyperdsp_clock_sync_filter` |
| `HYPERDSP_WITH_ALSA_MIDI` | Enables direct ALSA sequencer MIDI input in `hyperdsp_midi_instrument` |
| `HYPERDSP_WITH_RETRO_RUNTIME` | Sets `hyperdsp_retro_speech` default engine to `klatt1` instead of `sam` |
| `HYPERDSP_WITH_PAD_SVG` | Enables validated static SVG icons (≤64 KiB) with optional tinting on Sound Pad buttons |
| `HYPERDSP_WITH_SOUNDCN` | Enables the Soundcn sample browser action in Sound Pad context menus |
| `HYPERDSP_VGM_ZLIB` | Enables `.vgz` gzip decompression in Chip Lab FM patch import (requires zlib) |
| `HYPERDSP_RETRO_SPACE_GRAPH` | Enables `native:hyperdsp_retro_space_filter:1` nodes in `PreparedGraph` |
| `HYPERDSP_CONVOLUTION_GRAPH` | Enables `native:hyperdsp_convolution_filter:1` (synthetic damped-noise IR) nodes in `PreparedGraph` |
| `HYPERDSP_FAUST_GRAPH` | Enables `faust:<path>` nodes in `PreparedGraph` (requires `"trusted": true`) |
| `HYPERDSP_CSOUND_GRAPH` | Enables `csound:<path>` nodes in `PreparedGraph` (requires `"trusted": true`) |
| `HYPERDSP_CLAP_MAIN_OWNER` | Enables `HYPERDSP_CLAP_ENGINE_AVAILABLE` outside Linux using explicit main-thread binding/pumping (`Service::bind_main_thread` / `Service::pump`) |

## OBS Procedure Handlers, Hotkeys, and Docks

### Procedure Handlers

| Source / Filter | Signature |
| --- | --- |
| `hyperdsp_dynamics_filter`, `hyperdsp_dynamic_eq_filter`, `hyperdsp_multiband_filter`, `hyperdsp_transient_filter` | `void hyperdsp_filter_telemetry_v1(in ptr frame, out bool available)` |
| `hyperdsp_graph_filter` | `void hyperdsp_graph_status_v1(out bool available, out bool has_graph, out bool saved_differs, out bool enabled, out bool format_matches, out bool audio_adopted, out bool crossfade_pending, out bool latency_known, out int sample_rate, out int latency_samples, out string accepted_graph, out string last_error)` |
| `hyperdsp_graph_filter` | `void hyperdsp_graph_apply_v1(in string graph, in bool validate_only, out bool ok, out string status)` |
| `hyperdsp_graph_filter` | `void hyperdsp_graph_patch_v1(in string expected_graph, in string graph, out bool ok, out string status)` |
| `hyperdsp_graph_filter` | `void hyperdsp_graph_monitor_v1(in ptr frame, out bool available)` / `v2` / `v3` |
| `hyperdsp_graph_filter`, `hyperdsp_midi_instrument`, `hyperdsp_retro_speech`, `hyperdsp_song_composer`, `hyperdsp_sequencer`, `hyperdsp_sound_pad` | `void mqr_source_actions_v1(out string json)` / `void mqr_source_action_v1(string id, out bool accepted)` |
| `hyperdsp_clock_sync_filter` | `void hyperdsp_clock_sync_status_v1(out bool available, out bool locked, out bool limited, out float drift_ppm, out float correction_ppm, out float ratio, out float error_ms, out int relocks)` |
| `hyperdsp_clock_sync_filter` | `void hyperdsp_clock_sync_status_v2(out bool available, out bool fresh, out string state, out string last_reset, out bool locked, out bool limited, out bool reference_valid, out float reference_ppm, out float drift_ppm, out float correction_ppm, out float ratio, out float error_ms, out float interval_error_ms, out float peak_interval_error_ms, out int input_frames, out int output_frames, out int relocks, out int invalid_packets, out int converter_failures)` |
| `hyperdsp_opus_lab_filter` | `void hyperdsp_opus_lab_status_v1(out string state, out string status, out int sample_rate, out int channels, out int prepared_latency_samples, out int observed_latency_samples, out bool block_seen, out bool settings_rejected)` |
| `hyperdsp_opus_lab_filter` | `void hyperdsp_opus_lab_stats_v1(out int encoded, out int lost, out int plc, out int fec, out int errors, out int bytes, out int latency_samples)` |
| `hyperdsp_opus_lab_filter` | `void hyperdsp_opus_lab_recovery_v1(out int dred)` |
| `hyperdsp_opus_lab_filter` | `void hyperdsp_opus_lab_timing_v1(out bool async_active, out int worker_frames, out int missed, out int dropped, out int result_drops, out int worker_max_ns, out int callback_max_ns, out int callback_count, out int callback_overruns)` |
| `hyperdsp_neural_filter` | `void hyperdsp_neural_status_v1(out bool available, out string status, out float activity_left, out float activity_right)` |
| `hyperdsp_stereo_filter` | `void hyperdsp_stereo_status_v1(out bool available, out bool correlation_valid, out float correlation, out float mono_loss_db, out float side_fraction)` |
| `hyperdsp_surround_filter` | `void hyperdsp_surround_status_v1(out bool available, out int channels, out float peak_fl, out float peak_fr, out float peak_c, out float peak_lfe, out float peak_rl, out float peak_rr, out float peak_sl, out float peak_sr, out float rms_fl, out float rms_fr, out float rms_c, out float rms_lfe, out float rms_rl, out float rms_rr, out float rms_sl, out float rms_sr)` |
| `hyperdsp_vocoder_filter` | `void hyperdsp_vocoder_pitch_v1(out bool available, out bool voiced, out bool pitched, out float detected_hz, out float target_hz, out float carrier_hz)` |
| `hyperdsp_vocoder_filter` | `void hyperdsp_vocoder_excitation_v1(out bool available, out float consonant_mix)` |
| `hyperdsp_retro_speech` | `void hyperdsp_retro_speech_status_v1(out string status)` |
| `hyperdsp_midi_instrument` | `void hyperdsp_instrument_status_v1(out bool ready, out string status, out int midi_client, out int midi_port)` |
| `hyperdsp_midi_instrument`, `hyperdsp_sound_pad` | `void hyperdsp_instrument_midi_v1(int status, int data1, int data2, out bool accepted)` |
| `hyperdsp_midi_instrument` | `void hyperdsp_instrument_notes_v1(out string velocities)` |
| `hyperdsp_song_composer`, `hyperdsp_sequencer` | `void hyperdsp_composer_transport_v1(bool play, int pattern, bool loop, out bool accepted)` |
| `hyperdsp_song_composer`, `hyperdsp_sequencer` | `void hyperdsp_composer_status_v1(out bool ready, out bool playing, out int bar, out int step, out int pattern, out string status)` |
| `hyperdsp_song_composer`, `hyperdsp_sequencer` | `void hyperdsp_composer_meter_v1(int track, out bool valid, out float left, out float right)` |
| `hyperdsp_sound_pad` | `void hyperdsp_pad_trigger_v1(int pad, int velocity, out bool accepted)` |
| `hyperdsp_sound_pad` | `void hyperdsp_pad_event_v1(int slot, int velocity, out bool accepted)` |
| `hyperdsp_sound_pad` | `void hyperdsp_pad_status_v1(int pad, out bool ready)` |
| `hyperdsp_sound_pad` | `void hyperdsp_pad_learn_v1(int pad, out bool accepted)` / `void hyperdsp_pad_learning_v1(out int pad)` |
| `hyperdsp_sound_pad` | `void hyperdsp_pad_slices_v1(int slot, out string path, out string cuts)` / `void hyperdsp_pad_spectral_slices_v1(int slot, int sensitivity, out string path, out string cuts)` |
| `hyperdsp_sound_pad` | `void hyperdsp_pad_tempo_v1(int slot, out float bpm, out float secondary, out float confidence, out int intervals, out string path, out int revision)` |
| `hyperdsp_sound_pad` | `void hyperdsp_pad_loop_preview_v1(int slot, out bool available, out bool enabled, out int frames, out int end, out int fade, out int rate, out int source_frames, out float cost, out string path, out int revision)` |
| `hyperdsp_sound_pad` | `void hyperdsp_pad_quantize_status_v1(out bool clock_ready, out int queued)` / `void hyperdsp_pad_stop_v1()` |

### Hotkeys

| Source / Filter | Hotkey ID | Label |
| --- | --- | --- |
| `hyperdsp_graph_filter` | `hyperdsp_graph_recall_a` | `HyperDSP Graph: Recall Preset A` |
| `hyperdsp_graph_filter` | `hyperdsp_graph_recall_b` | `HyperDSP Graph: Recall Preset B` |
| `hyperdsp_graph_filter` | `hyperdsp_graph_toggle_ab` | `HyperDSP Graph: Toggle Preset A/B` |
| `hyperdsp_song_composer` / `hyperdsp_sequencer` | `hyperdsp_composer_play_pause` | `HyperDSP Composer: Play/Pause` / `HyperDSP Sequencer: Play/Pause` |
| `hyperdsp_song_composer` / `hyperdsp_sequencer` | `hyperdsp_composer_stop` | `HyperDSP Composer: Stop` / `HyperDSP Sequencer: Stop` |
| `hyperdsp_song_composer` / `hyperdsp_sequencer` | `hyperdsp_composer_restart` | `HyperDSP Composer: Restart` / `HyperDSP Sequencer: Restart` |
| `hyperdsp_sound_pad` | `hyperdsp_pad_trigger_1`..`hyperdsp_pad_trigger_8` | `HyperDSP Sound Pad: Trigger Pad 1`..`8` |
| `hyperdsp_sound_pad` | `hyperdsp_pad_stop` | `HyperDSP Sound Pad: Stop All Pads` |

### Frontend Docks

| Dock ID | Title | Registered By |
| --- | --- | --- |
| `hyperdsp.effect_builder` | `HyperDSP Effect Builder` | `src/ui/effect_builder.cpp` (on `OBS_FRONTEND_EVENT_FINISHED_LOADING`) |
| `hyperdsp.sound_pad.<source_uuid>` | `Sound Pad · <source_name>` | `src/ui/sound_pad_panel.cpp` (on demand; removed on scene collection change or exit) |

## Cross-Plugin Interoperability ABIs

- **Timeline module (`obs_get_module("timeline")` + `os_dlsym`):**
  - `timeline_musical_transport_v1` (`src/interop/musical-transport-v1.h`): `mqr_musical_transport_v1`, 100 ms max age, BPM `10..300`. Used by `hyperdsp_time_filter`, `hyperdsp_graph_filter`, and `hyperdsp_sound_pad` launch quantization / loop region BPM lookup.
  - `timeline_music_intent_v1` (`src/interop/music-intent-v1.h`): `synapse_music_intent_v1` (56 bytes, 8 fields, 100 ms max age). Polled every 20 ms when active.
  - `timeline_audience_envelope_v1` (`src/interop/audience_envelope_v1.hpp`): `AudienceEnvelopeV1` (32 bytes, 750 ms freshness, ≤256 participants).
- **Sound plugin:** `lll.sound.yamnet_classifier_source`, `lll.sound.micro_vad` (`sound_signal_read_v1`), and `lll.sound.crepe_pitch` (`sound_signal_pitch_v1`). See [Sound interop](docs/sound-interop.md).
- **Sight plugin:** `lll.sight.u2net_filter` (`sight_motion_read_v1`, `src/interop/sight/sight_motion_v1.h`) and private `lll.sight.tracking_receiver_filter` (`sight_tracking_list_v1`, `sight_tracking_read_v1`, `src/interop/sight/sight_snapshot_v1.h`). See [Sight interop](docs/sight-interop.md).

## Architecture and File Layout

Real-time handoff primitives are vendored from `https://github.com/myrqyry/obs-plugin` (tracked in `src/runtime/origin.json`): `posix-child.hpp`, `realtime-handoff.hpp`, `realtime-snapshot.hpp`, `spsc-ring.hpp`, and `weak-audio-tap.hpp`. Audio callbacks consume lock-free `RealtimeHandoff` packets without allocating, waiting, or opening files/libraries; property refreshes, external polling, plugin scanning, WAV/model preparation, and deferred graph destruction run on dedicated non-audio worker threads. See [real-time profiling](docs/realtime-profiling.md).

| Path | Files | Role |
| --- | --- | --- |
| `src/` (root) | 43 | `plugin-main.cpp`, OBS filter/source adapters, catalog loaders, `effect-library.hpp`, `effect-metadata.hpp`, `formula-curve.cpp`, `retro-lpc.*`, `retro-tract.*`, `runtime-properties.cpp` |
| `src/engines/` | 1 | `mic_dsp_engine.hpp` (pure DSP microphone coloration profiles) |
| `src/framework/dsp/` | 82 | Native DSP processors, `PreparedGraph`/`graph_json`, external engine wrappers (LADSPA, CLAP, LV2, Faust, Csound, FluidSynth, Opus), chip/bass/sample/impulse instruments, Song Composer/MIDI/WAV, Pad stretch/loop/spectral helpers |
| `src/framework/obs/` | 9 | Deferred property refresh worker, parameter/route/runtime property helpers, filter telemetry, source audio pacing, `RealtimeSettings` |
| `src/interop/` + `src/interop/sight/` | 10 | Timeline tempo/intent/audience ABIs, Sight motion/snapshot ABIs, `ExternalInputs` polling worker, `SidechainRing` |
| `src/platform/` | 4 | Cross-platform shared library loader, runtime root resolver, process launchers (`ScanProcess`, POSIX `run_speech_process`) |
| `src/runtime/` | 6 | Vendored lock-free/process/audio-tap primitives and `origin.json` |
| `src/ui/` + `src/ui/controls/` | 35 | Qt Effect Builder dock, monitor/preview/audition panels, Filter Analysis, Chip Lab visuals and patch library, CLAP editor/preset helpers, Song Composer/Sampler/MIDI import/Songsee dialogs, Sound Pad dock/SVG/Soundcn browser, Vocoder Pitch dialog |

## Migration Status, Direction, and Provenance

HyperDSP registers its own standalone microphone source ID `hyperdsp_mic_filter`, retaining the settings keys and existing graph effect IDs so Sound can keep `mic_modeler_filter` without registration collisions. Run `tests/verify-coexist.sh /path/to/live-latent-lab-sound-public` to verify both module load orders and stereo processing.

Separate [DPF exports](exports/dpf/README.md) expose the Time engine in LADSPA, LV2, CLAP, and VST3 formats, and the optional [RtAudio audition tool](docs/rtaudio.md) reuses convolution outside OBS. See the [development roadmap](docs/roadmap.md) for current implementation boundaries.

Mic filter and DSP helpers extracted from `myrqyry/live-latent-lab.sound` at `f2e18dc`, including the original verification tests. GPL-2.0 license retained.
