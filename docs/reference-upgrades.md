# Audio reference integrations — 2026-12-05

Six references informed the implementation. All work stays local until explicitly
published. The baseline OBS build keeps optional runtime dependencies disabled.

| Reference | Implemented | Verified checkpoint |
|---|---|---|
| FFTConvolver | Native bounded WAV IR convolution, wet/dry and gain | 1ee2489 |
| Soundpipe | Independently implemented beat repeat in Time and graph macros | 6d33a67 |
| Faust | Optional trusted interpreter, discovered controls, preserved accepted effect | 01a0f85 |
| Cabbage / Csound | Optional Csound 6 host, Cabbage 3 JSON slider subset and hinted control channels | 406dc95 |
| DPF | Independent Time export using existing engine and shared parameters | e57498e |
| RtAudio | Standalone convolution audition, explicit devices, xrun counts, callback self-test | 4e5c9c9 |

Qualification: isolated Linux Release build with Qt Builder and retro runtime
disabled and matching installed libfaust 2.70.3, Csound 6.18.1, RtAudio 5.2.0
runtime SDKs. Tests include real libobs audio routing; DPF exports compile all
four formats and LADSPA processing matches the native engine sample-for-sample.
RtAudio device enumeration and offline callback pass; physical duplex not run.

## Follow-up convolution upgrades

Offline bandlimited IR rate conversion, linked peak normalization, same-path reload,
true-stereo matrix processing, wet pre-delay, and extensible WAV support are now
implemented. Sample-clocked replacement/bypass crossfades and accepted/rejected
IR status are also implemented. Focused core, WAV, real OBS and RtAudio callback regressions pass.

## Continuation boundaries

- Convolution: graph integration, waveform preview, higher-rate/multi-source
  profiling. Full-length 48/96 kHz stereo steady-state and crossfade profiling
  is documented in realtime-profiling.md; staggered partition scheduling
  eliminated observed overruns in this measured matrix.
- Soundpipe: inspect other distinct algorithms and provenance before importing;
  prioritize granular effects, talkbox and physical resonators, rather than
  duplicate effects already present in HyperDSP.
- Faust/Csound: script editor, parameter state migration, graph integration,
  watching, latency handling, resource isolation, Faust native/JIT backend,
  Csound 7 API and broader Cabbage compatibility. Trusted-only is deliberate;
  arbitrary programs are not proven real-time-safe or sandboxed.
- DPF: qualify CLAP/LV2/VST3 in real hosts, export additional effect families,
  native editor/state/presets and platform builds; hosting is a separate task.
- RtAudio: explicitly supervised duplex qualification, selectable wet/dry and
  gain, standalone graph/effects audition, measured latency and xrun diagnostics.

No live plugin replacement, release, or push. Existing unrelated dirty edits
in package verification, surround tests and retro runtime were preserved.

## EmuSC follow-up

See [EmuSC integration decision and feasibility evidence](emusc-integration.md).
The pinned real chorus/reverb kernels passed a ROM-free extraction probe;
prefer a separate Retro Space adapter before an optional worker-owned MIDI
synthesizer. The [Retro Space filter](retro-space.md) is now implemented
and verified in isolated OBS tests; full ROM playback remains future work.

## Unified runtime policy

See [Runtime setup](runtime-setup.md). The standard module now registers
Retro Space, Faust, Csound and MIDI Instrument. Only external executable
runtimes and assets are installed separately; no feature build variants.
