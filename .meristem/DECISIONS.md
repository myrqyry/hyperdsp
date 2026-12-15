<!-- meristem-template:v1 -->
# Decisions

Record decisions only when the choice or its rationale is likely to matter later.

Use entries like:

## YYYY-MM-DD — Decision

- **Decision:**
- **Why:**
- **Alternatives considered:**
- **Constraints / consequences:**
- **Evidence / references:**
- **Supersedes:** none

## 2026-12-05 — Unified product / external runtime boundary

- **Decision:** Mat explicitly rejected per-feature opt-in builds. Build compatible DSP and all supported source IDs into the standard module. Externalize separately licensed executable runtimes and nonredistributable assets; provide official download and runtime-folder controls.
- **Why:** A missing dependency must be a recoverable user setup state, not a fragmented HyperDSP build or missing saved source.
- **Constraints:** No automatic download, arbitrary scene-controlled native library path, unlicensed ROM/asset bundling, or weakened trusted-script safeguards. Keep third-party notices and corresponding source.
- **Evidence:** docs/runtime-setup.md; native Retro Space; dynamic Faust/Csound/FluidSynth loader; missing-runtime and real-runtime tests.
- **Supersedes:** Earlier per-backend feature build gates for Retro Space, Faust, Csound and FluidSynth.

## 2026-12-05 — Finish SAM and Opus distribution consolidation

- SAM ABI-v1 bridge and EchoTalk helper/firmware resolve from the global runtime directory, never scene-selected code paths. No historical bridge or proprietary firmware is shipped. Keep the legacy EchoTalk paths for existing installations.
- The actual Opus 1.6.1 release source (10 MiB, pinned SHA256, no compiled libraries) is included offline so the default build has Opus Lab. Standard CI inventory adds the seven existing real Opus tests.
- No public SAM download is established; the UI must not promise a compatible redistributable bridge.

## 2026-12-05 — Native Chip Lab in shared MIDI source

- Use pinned BSD-3-Clause ymfm cores, real register writes and each chip's
  native clock; preserve the existing MIDI source ID, worker and SoundFont
  default. No new product build flags, ROMs or Furnace application code.
- First slice: YM2612, YM2151, YMF262 two-operator mode, original patches,
  bounded voice allocation, MIDI controls and shared sinc conversion.
- See docs/chip-lab.md for verified scope and remaining hardware/adapter
  limitations. Tracker macros, full patch editing and module playback are
  separate follow-up work.

## 2026-12-05 — Expand Chip Lab catalog

- Keep original source IDs and engine enum values stable; append models.
- Actual ymfm OPN/OPM/OPL cores (15 FM models) and the ymfm SSG plus
  MIT emu76489 PSG are built in. Mono hardware stays mono; expose only
  the synthesis sections implemented by the adapter. Native clocks,
  register controls and verified audio take precedence over a large
  selector of unimplemented engines.
- User's goal is broad chip coverage. Remaining families (NES/GB/SID,
  POKEY/TIA, SCC/PC Engine, SNES/Amiga, OPLL/OPZ, etc.) are follow-up
  adapters, not aliases of existing synthesis. See docs/chip-lab.md.

## 2026-12-05 — Cycle-clocked console instruments

- Append NES 2A03, Game Boy DMG and PC Engine HuC6280 to the existing
  selector. Use the actual selected LGPL-2.1-or-later GME APU sources
  and Blip_Buffer, not approximate oscillators.
- Clock the hardware cores at their own master clocks, output an explicit
  48 kHz band-limited intermediate, preserve stable IDs and the
  worker/MIDI protocol. Reserve a noise voice for MIDI channel 10.
- All twenty engines passed real OBS capture and the core sanitizer run.
  Remaining hardware capabilities and limitations in docs/chip-lab.md.

## 2026-12-06 — SID/SCC and clock qualification

- Append reSID 6581/8580 PAL/NTSC and emu2212 SCC/SCC+ to the stable
  MIDI engine enum; 26 selectable modes, 24 chip models. GPL-2.0-or-later
  and MIT code included with source and notices, no separate build.
- Keep actual hardware registers and timing. Standard SCC D/E share
  waveform RAM; retain a fixed shared wave rather than rewriting an
  active neighboring voice. SID filter dither is instance-local and
  reproducible; serialize upstream lookup table initialization.
- Interpolated pitch measurement exposed Blip_Buffer clock-ratio error.
  Use 20-bit fractional precision within the bounded 50 ms buffer.
  See docs/chip-lab.md for measured tuning and remaining controls.

## 2026-12-06 — OPLL/OPZ and expansion audio

- Append YM2413, YM2423, YMF281, VRC7, YM2414, VRC6 and POKEY.
  The OPLL user patch is shared; VRC7 has six melodic voices.
  OPZ uses the upstream channel select/preset reload semantics.
  Mono duplication is explicit where upstream routing is uncertain.
- Use the existing pinned ymfm/GME sources and worker. No new runtime
  downloads or product flags. VRC6/POKEY clock at 1789773 Hz with the
  existing 20-bit Blip conversion. Preserve register-quantized pitch.
- 33 selectable modes / 31 distinct models; chip-lab.md records
  supported sections and limitations. Namco 163, TIA, Sunsoft 5B and
  sample-based hardware remain unimplemented.

## 2026-12-06 — Namco 163, Sunsoft 5B and TIA

- Append three modes, preserving engine IDs. GME N163 has eight voices
  and four coexisting factory waves within shared RAM. Widen the
  period intermediate for 20-bit Blip precision. GME FME7 is explicitly
  tone-only, not a complete Sunsoft 5B noise/envelope emulation.
- Use the pinned Stella TIA audio channel state machine with native
  color-clock events, two hardware voices, four AUDC selections
  and nonlinear mono DAC sum. No ROM or CPU dependency.
- 36 selectable modes / 34 distinct chip models. Hardware-divider
  quantization and explicit limits are part of the instrument.

## 2026-12-06 — Register controls and chip program banks

- Preserve stable engine IDs and factory program IDs 0–3; provide
  46 bounded register overrides and 402 chip/program entries across
  36 modes. User overrides inherit with -1 and otherwise win over the
  per-voice captured program recipe. OPLL shares one custom patch and
  exposes all 15 existing core instrument tables; no fake per-voice
  patch RAM. Dedicated noise presets use the reserved hardware voice.
- Preserve successfully opened ALSA input across synth replacements.
  Sound edits currently release notes; do not claim gapless automation.
- Correct reSID instance-local voltage initialization before enabling
  filter use. Earlier mixed-instrumentation test failed output threshold;
  targeted sanitizer build with all reSID sources passed after correction.
- Evidence and limits in docs/chip-lab.md. Tests compare exact program
  render and native properties/OBS capture, not physical hardware or
  listening quality. Manual override keys are shared within chip families;
  named user patch banks and in-place editing remain follow-up.

## 2026-12-06 — AUDIO_DSP pedal integration

- Selectively vendor 34 MIT headers from AUDIO_DSP revision
  140ab06b36baf0ea354776583f719fca78af5331. Add seven real pedal
  processors plus Performance Wah using the upstream ExpressionEngine.
  Standalone and graph use the same parameter schema; 54 native modes.
- Native-rate-only processing, correct upstream hardcoded 8x preparation
  for this adapter, zero default fuzz bias for silent-channel behavior.
  Do not expose oversampling without proper filter/latency qualification.
  Independent channel state, 64-sample fixed analysis windows, local
  expression clock. No VST SDK import or replacement of existing host.
- Evidence and limits in docs/pedals.md. All 86 registered cases passed
  across full and focused runs; pedal-core also sanitized. Preserve
  existing unrelated working-tree edits and package test changes.

## 2026-12-06 — AUDIO_DSP modular amplifier

- Add 13 native amp/tone/preamp/power modes to standalone and graph,
  67 native modes in 14 families. Import 11 additional required MIT
  headers, not the upstream complete amp/cabinet wrapper. Cabinet WAV
  loading uses existing separate Convolution filter; no bundled IRs.
- Native-rate triode path and zero-input operating-point subtraction
  preserve bias curvature without silent-channel DC transients. Do not
  claim exact circuit or oversampled upstream parity. Canonical
  multi-digit mode IDs now accepted; leading zeros remain rejected.
- All new core/graph/libobs checks and targeted ASan/UBSan pass.
  Full run 87/88, existing SID8580 NTSC panic silence intermittently
  failed; isolated chip-obs and repeated direct core diagnosis pass.
  Root cause not established; preserve this uncertainty. See
  docs/amplifier.md for evidence and installation boundary.

## 2026-12-06 — Bass Finger instrument

- Add procedural monophonic AUDIO_DSP BassFingerVoice as engine 1000
  in the existing MIDI Instrument source. Reserve separate ID range
  from chip engines. Six original presets; eleven explicit overrides;
  per-channel program and sustain, last-note priority across channels,
  legato and pitch bend. Keep shared worker/procedures and healthy ALSA
  endpoint. No new runtime or separate routing system.
- Core, ASan/UBSan, actual OBS and virtual ALSA edit/engine-switch
  qualification passed. Full Linux suite 90/90. Installed with backup;
  physical listening/controller tests remain open. See docs/bass-finger.md.
- AUDIO_DSP RealtimeNoiseReducer is a candidate, not integrated here.
  Its learn/reduce transitions vary latency and Hann overlap-add
  uses maximum-window-sum normalization rather than exact phase-wise
  normalization. Qualify fixed-delay dry/learn/reduce, unity
  reconstruction, learn profile bounds and retention first; prefer
  existing spectral framework rather than another unqualified STFT.

## 2026-12-06 — Chip Lab monophonic voice mode

- Add per-source chip_mono (default false), available on all 36 chips.
  Last-note priority across MIDI channels, captured per-key programs,
  sustain and fallback to older held notes. Reuse one melodic slot or
  exclusive reserved noise slot. Retrigger, no portamento or legato;
  reset physical chip state on slot change while preserving key stack
  and controllers. Panic clears remembered keys. No engine/preset ID changes.
- 36-mode core, targeted sanitizer, actual OBS pitch separation and
  ALSA subscription preservation passed; full suite 91/91. Installed
  with rollback. Alternate melodic slot selection remains follow-up.

## 2026-12-06 — Instrument properties organization

- Keep native OBS properties and theme inheritance. Group engine/preset,
  performance, MIDI/status, and family-specific musical controls;
  split Bass Finger into string character, envelope, dynamics and EQ.
  Named discrete register selections preserve the existing integer keys
  and values, including -1 inheritance. No DSP or preset-ID changes.
- All 38 native property layouts checked; actual isolated OBS frontend
  exercised four engine families with active Colorway theme. Existing
  group-title contrast on textured backgrounds is a theme concern.
  91/91 regression tests before final group placement; final focused
  chip/bass native tests 2/2 and properties 38/38 passed. Installed with
  rollback. No theme edits or new UI framework.

## 2026-12-06 — Portable instrument UI controls

- Add self-contained native Qt PianoKeys with momentary and toggle modes.
  Reuse it in playable instrument keyboard and existing vocoder selector.
  Keep note ownership in the instrument dialog, use existing MIDI proc,
  release admitted notes on octave/channel changes, hide, focus loss and
  close. No mandatory shared runtime or global theme stylesheet.
- Timeline already has native relative dials, XY and action grids; avoid
  duplicate controls or coupling to one-shot actions for note release.
  Source-level reuse preferred; future curves use caller-owned models.
  Linux Qt/libobs 92/92 passed. See docs/instrument-controls.md.

## 2026-12-06 — Reusable curve and signal diagram controls

- Visual instrument editor uses existing keyboard and source settings:
  FM algorithm routing, SID schematic waveform/pulse and ADSR.
  Native exact values with inheritance; draft changes apply atomically
  through existing source update, and conflict against displayed
  fields/engine/preset refuses stale commits. No drag-time synth rebuild.
- Generic Qt-only CurveCanvas and SignalDiagram use palette and
  caller-owned models. Timeline reuses the same curve header for the
  actual rampValue easing preview, no required shared binary module.
- Full Linux 92/92, focused installed editor/playback test and isolated
  OBS theme probe 5/5. No claim of measured envelope or wave trace,
  FM feedback drawing or full instrument-family visual editor.

## 2026-12-06 — FM operator visual editing

- Add optional node selection/hit testing to reusable SignalDiagram.
  Select logical FM operators with a native dropdown alternative;
  preserve existing register ordering (logical middle operators
  map to reversed slots for four-operator Yamaha families).
- Operator-specific rate/attenuation/multiplier and feedback use
  bounded draft values, exact register spinboxes and schematic curve
  handles. No drag-time rebuild, no DSP changes or new routing.
- Full Linux suite 92/92 before spacing polish, focused native
  editor test after polish and on installed module, actual audio
  attenuation/restoration and themed OBS frontend probe 5/5.
  Installed with rollback. No Timeline edits or push.

## 2026-12-06 — Writable chip waveform memory

- Add a reusable Qt SampleCanvas with quantized freehand drawing
  and interpolated skipped cells. Exact sample controls, sine/flat
  seeds, preset fallback and conflict-checked draft Apply.
- Persist one bounded 32-sample wave per supported engine and
  source. Write native GB/HuC6280/SCC/SCC+/N163 RAM; custom GB mono
  selects wave voice. Preserve standard SCC shared D/E waveform,
  Namco register RAM and all existing default waveforms/IDs.
- Core playback for five chips, native OBS editor and audio tests,
  themed frontend probe pass. Constant-wave onset transient remains
  normal DAC/DC removal behavior. See docs/instrument-controls.md.

## 2026-12-06 — Pattern-first Song Composer

- Separate hyperdsp_song_composer source, four independent native
  chip/Bass Finger instruments, eight 16-step patterns and 32-bar
  playlist. Bounded schema-1 source settings, draft copy/paste,
  conflict-checked save, explicit transport, no autoplay.
- Worker-owned rational frame clock splits render blocks at note
  boundaries and fixed gates. Existing OBS audio routing/filters
  apply to the mixed source. Overrun stops and reanchors; deactivation
  stops. Reusable Qt StepGrid uses caller-owned state and callbacks.
- Scope remains fixed-size first slice; no sample loader, piano roll,
  external sync, chord editor or new Macro Strip runtime. See
  docs/song-composer.md for workflow and verification.

## 2026-12-06 — Composer sample channels

- Add WAV one-shot engine 1001 with per-track local path, preserving
  existing engine IDs, schema-1 reading and existing patterns.
- Reuse bounded WAV decoding and offline SRC; playback omits the
  impulse-response density correction. PCM8 support for samples only.
  Four tracks share original clock; retriggers restart a single
  sample, ignore note-off and honor velocity and Stop.
- Native file picker/drop button; no copying or embedded assets.
  Missing file preparation fails closed; Play retries. Preserve
  original synth and convolution behavior. See docs/song-composer.md.

## 2026-12-06 — Composer interoperability references

- Helio (GPL-3.0) and Nota (AGPL-3.0) are design/interoperability
  references, not runtime dependencies. Preserve inherited GPL-2.0.
- Add format-1 MIDI export of the current draft with conductor track,
  distinct channel tracks, exact grid/gate/tempo, levels, C4 sample
  triggers and muted-track omission. Native Qt atomic save; no changes
  to source settings, transport or schema.
- Songsee (MIT, Go) is a candidate for offline music analysis; next
  bridge is native WAV export, with native DSP for live features.
- Core and native composer export tests green; do not install this
  build with unrelated concurrent modulation changes. No push.

## 2026-12-06 — Offline song audio export

- Render the draft with a separate native SongPlayer, exact arrangement
  frame count, bounded stereo PCM16 blocks, and 48 kHz UI export.
  Owned cancelable worker and atomic output, no source/transport
  mutation. No external filters or tails added.
- Core PCM parity at three rates and actual Qt/libobs export tests
  passed. Songsee f8c8fe2646180d3565245fbf07ddc3932560b23e built
  temporarily on Windows drive; all nine visualizations produced
  from native rendered WAV, independently confirmed by ffprobe.
  No runtime integration or new dependency. Preserve concurrent work.

## 2026-12-07 — Offline composer analysis

- Separate native Songsee viewer for immutable draft snapshots,
  all nine views, private temporary render, explicit private helper
  location, fixed argument process, bounded image and deadline.
  No mandatory runtime, automatic downloads, source mutation, or
  real-time callback work. Pinned local helper installer with notices.
- 96/96 configured CTest before legend polish; focused real-helper
  fixture and installed binary passed afterward; native OBS frontend
  6/6 before legend. Offline visuals only, not live feature signals.
  See docs/song-composer.md.

## 2026-12-07 — Composition workflow priority

- Keep work on the FruityLoops-inspired core, not adjacent analysis or
  export features. Add piano roll and graphical playlist using the
  same existing pattern/arrangement state. Schema 3 note lengths use
  quarter-step units, default 3; preserve legacy schema 1/2. Sustain
  across empty steps, clip to next onset/bar, share gate with MIDI.
- Monophonic step lanes remain; no claim of chord editing or finished
  DAW. Next core gaps include polyphonic note model, swing, channel
  mixing and sample shaping. Full 96/96 before final UI changes,
  focused native tests and installed verification passed afterward.

## 2026-12-07 — Composer harmony and groove

- Schema 4 adds bounded chord shapes and global swing. Keep one
  root/onset and shared duration per stack; use native chip polyphony
  within hardware voice limits and preserve mono playback for old songs.
- Swing delays alternating sixteenths without moving bar endpoints.
  Use shared integer MIDI ticks for playback and export; WAV follows
  the player. Core and native OBS UI tests confirm actual chord audio,
  timing, and persistence. No arbitrary independent note polyphony.
- Remain focused on composing: channel mixer and sample shaping are
  still pending, as are independent overlapping notes and effects.

## 2026-12-07 — Composer channel mixer

- Schema 5 adds persisted balance, mute and solo alongside volume.
  Mixer-only updates preserve playback and pending notes, commit
  only the touched field, and use a 5 ms sample-counted ramp.
- All voices advance while muted; post-channel stereo peak telemetry
  is exposed through a bounded procedure. Native Qt strips follow
  the theme. MIDI/WAV export reflects saved mixer settings.
- Continue composition priorities: sample shaping, channel management
  and per-channel effects; no new unrelated analysis work.

## 2026-12-07 — Sequencer-integrated sampler

- User explicitly wants the sampler inside the sequencer, not a
  separate source. Add per-channel waveform trim, chromatic root,
  transpose, reverse, note gate, trimmed-region looping and ADSR.
- Schema 6 preserves old one-shot defaults. Reuse bounded local WAV
  decode; render worker uses one fractional-cursor voice per channel.
  Draft-only sample editor and conflict guard, no new runtime/source.
- Native core and OBS editing/audio tests pass. Remaining sampler
  limitations: monophonic retrigger, linear interpolation, no
  separate loop points/crossfade, slicing or sample library.

## 2026-12-07 — Separate native sequencing and arrangement

- User requests separate Sequencer and Song Composer sources and
  native OBS Properties rather than floating editors. Preserve the
  original composer ID and schema; register hyperdsp_sequencer using
  the same engine. Sequencer owns pattern/instrument editing and
  inline sampler; composer defaults to arrangement. Legacy local
  patterns remain editable. Explicit UUID-based saved-pattern
  snapshot import preserves the song's arrangement; no live link
  or automatic dual-source playback.
- Native Qt host recognition is guarded by localized title, unique
  source type and native property hint. Embed into the actual
  propertiesFrame; preserve original native controls. Native OK
  commits draft then invokes original OBS action, Cancel restores
  opening settings. Unsupported layouts retain the fallback button.
- Actual isolated frontend fixture checks both source types, inline
  sampler, native OK and Cancel, pattern transfer. Headless fixture
  checks new source playback/action discovery. No schema change.

## 2026-12-13 — Shared sample preparation and transport ownership

- Adopt useful YAWN mechanisms within the existing HyperDSP,
  Timeline and companion plugin architecture, not as a second DAW.
- Reuse pinned DSPark algorithms through bounded local adapters.
  Keep original WAVs immutable and preserve original-file
  coordinates for analysis and region selection.
- Prepare expensive audio transformations before playback.
  Keep musical launch scheduling, prepared period and continuous
  tempo synchronization distinct.
- Timeline remains the external musical-clock authority.
  Missing selected transport must not silently become an
  unrelated internal clock.
- Composer and Sequencer reuse the existing sampler and shared
  duration preparation target rather than introducing a new
  sampler source. Preserve older song formats and defaults.

Authority: [DSPark integration](../docs/dspark-integration.md),
[Sound Pad](../docs/sound-pad.md), [Composer](../docs/song-composer.md)
and [YAWN integration](../docs/yawn-integration.md).

Implementation evidence: 8458cfa, 39cb9ef, 027a3f6 and 6bc64b8.


## 2026-12-14 — Local FM library and scene MIDI keyboard

- Imported patches remain explicit source register overrides applied
  through the conflict-checked draft. Keep factory indices unchanged.
  Deduplicate exact supported register vectors per chip; retain distinct
  origin labels and partial flags rather than asserting original sound
  equivalence. Persist user-owned patch data atomically and fail closed
  on unreadable storage. No remote acquisition or bundled game banks.
- VGM extraction uses framed command parsing and note-on snapshots,
  not raw byte search or exact track playback. VGZ is build-time zlib
  optional. Dynamic registers, timing, clock and playback behavior are
  not reconstructed; label the snapshots partial.
- Keep the scene keyboard video-only. Link by source UUID to the existing
  instrument worker and its bounded MIDI procedure, rather than starting
  another engine. Publish bounded note-state readback; release mouse
  notes on focus loss/hide/target change. Keep controller activity
  distinct from voice/envelope state. See docs/midi-instrument.md.
