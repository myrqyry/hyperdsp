# HyperDSP Amplifier

AUDIO_DSP's actual tube preamp, power amp and four tone stack models,
pinned to the same MIT revision as [Pedals](pedals.md). These are
procedural models inspired by guitar amplifier topologies, not measured
circuit captures or exact brand replicas.

## Modes

| ID | Mode | Signal path |
|---|---|---|
| 1 | American clean | 1 triode → Fender-inspired tone stack → 6L6 |
| 2 | British crunch | 2 triodes → Marshall-inspired tone stack → EL34 |
| 3 | Modern high gain | 3 triodes → Mesa-inspired tone stack → KT88 |
| 4 | British chime | 1 triode → Vox-inspired tone stack → EL84 |
| 5–8 | American, British, Modern, Chime tone stacks | EQ only |
| 9 | Triode preamp | One independent triode |
| 10–13 | EL34, 6L6, KT88, EL84 power amps | Independent push-pull power stage |

Controls: preamp drive (0–36 dB), normalized bass/mid/treble/presence
(Fender-inspired stack does not implement presence), bias (-0.25 to
0.25), plate voltage (50–500 model volts), power stage input drive
(-12 to +24 dB), input/output trims and wet/dry. Gain controls and wet
mix ramp over 10 ms; upstream preamp uses its own 20 ms smoothing.
Tone-stack coefficient edits are immediate. Mode changes reset state.
Power-stage sag/compression follow the upstream model parameters.
The initial output trim is -6 dB, including the dry branch. For exact
unity dry, set input/output trims to 0 dB and mix to 0. Mode 0 bypasses
the entire processor.

The source ID is hyperdsp_amp_filter, with graph IDs
native:hyperdsp_amp_filter:1 through :13. All continuous controls use
the shared schema and support ordinary graph macro and route bindings.
Mode-irrelevant fields are ignored by the DSP and hidden in standalone
properties. The parser accepts canonical multi-digit mode IDs without
leading zeros; existing IDs are unchanged.

## Build a rig

Add an ordinary **HyperDSP Graph** filter and use Effect Builder to
chain a pedal, an amplifier and optional time effects. For measured
speaker coloration, attach the existing **HyperDSP Convolution**
filter after the graph and load a local cabinet WAV. The IR engine
already supports resampling, mono/stereo routing, normalization and
crossfaded replacement. No measured IR assets are bundled and no new
cabinet IR loader is implemented here. See [Convolution](convolution.md).
Keep room reverb after the cabinet if you want a conventional mic'd
speaker sound. Start with low drive and adjust output trim to avoid
clipping downstream.

Example graph, distortion into a British amp:
```json
{"schema":1,"nodes":[{"effect":"native:hyperdsp_pedal_filter:2","params":{"amount":0.3,"tone":0.6,"output_db":-9},"inputs":[{"source":-1,"weight":1}]},{"effect":"native:hyperdsp_amp_filter:2","params":{"drive":9,"bass":0.5,"mid":0.65,"treble":0.55,"output_db":-6},"inputs":[{"source":0,"weight":1}]}],"output":1}
```

## Native-rate adaptation

Use the upstream nonlinear transfer at host rate instead of the
upstream triode's fixed 4x short FIR path. Subtract the zero-input
operating point in the triode and pentode before DC removal, preserving
bias-dependent curvature without a startup transient on silent channels.
This retains the sag and compression envelope models. It is not exact
upstream sample parity. Fixed buffering latency is zero; filter phase
and nonlinear aliasing remain. Independent channel state and prepared
storage follow the existing realtime handoff. No new FFT or cabinet
algorithm. Oversampling, detailed cabinet model controls, full circuit
parameter modeling and listening/CPU qualification remain open.

## Verification

All 13 graph modes render finite, nonzero audio with exact 777/1-sample
partition equality and silent-channel isolation. The graph test first
rejected missing modes, then exposed the single-digit parser limitation;
canonical multi-digit IDs and rejection of padded/out-of-range IDs are
covered. Core fixture passes 65 sample-rate/mode pairs (8–192 kHz),
exact settled unity dry, distinct four complete voicings and four power
models, and silent nonzero bias. ASan/UBSan pass the same fixture.
Actual libobs capture passes all 13 modes, drive edit (0.265102 vs
0.922491 RMS) and unity dry. Existing Convolution regression passes;
the combined rig is a documented workflow, not a separate tested
cabinet model. Staged notices and dynamic dependencies verified.

Full Linux CTest: 87/88 initially; the unchanged chip-obs case reported
one SID8580 NTSC panic RMS 0.0729337 after 200 ms. Isolated chip-obs
rerun passed all 36 modes; direct diagnostic of 40 repeated note/panic
cycles each for PAL and NTSC 8580 passed with worst RMS below 0.00005
and reset below 0.005 ms. The intermittent native capture failure
remains unexplained, not fixed. All 88 registered cases have passing
evidence across full and isolated runs. The full suite was not wholly
green in one invocation. See the original full-run evidence and
isolated results in local temporary test logs.
The qualified module was installed with a rollback copy, retaining
existing runtime assets; restart OBS manually. No push or desktop
listening qualification.
