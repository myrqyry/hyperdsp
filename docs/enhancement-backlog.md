# HyperDSP — December 11 ranked enhancement catalog

Source: user-supplied 100-candidate HyperDSP enhancement report (December 11, 2026). This is a separate catalog from the December 1 architecture audit; IDs are local to this catalog. Reconcile against current implementation and existing roadmap before coding. Preserve audio-thread ownership, bounded allocations and latency contracts; do not trust imported executable paths or scripts. The report's efficiency estimates are hypotheses, not measurements.

## Wave 1 — Foundations

| ID | Scope | Checkpoint / remaining work |
| --- | --- | --- |
| E-31 | Continuous parameter smoothing | Native slice implemented: Convolution wet/dry/output gain, Pedal mix/trims and continuous DSP controls, RetroSpace mix/trims and native-rate sends; 10 ms ramps retain history and fixed sample clocks. Existing Pedal mode reset and RetroSpace character fade retained. LADSPA continuous scalar ports and LV2 scalar/CV ports now use 10 ms ramps; startup/discrete controls and latency-reporting LV2 retain immediate values. Existing LADSPA route averaging is retained with smaller chunks during a ramp. Faust continuous sliders use the same 10 ms/16-sample cadence; Csound continuous channels use 10 ms ramps latched at the existing ksmps boundary. Buttons, integer-hinted channels and integral-grid sliders stay immediate. All seven scoped engines implemented; script semantics, arbitrary third-party real-time behavior and latency-reporting LV2 continuous controls remain qualification limits. Discrete/structural parameters must not be ramped. |
| E-02 | External graph live parameter patches | LADSPA slice implemented: fixed-size base port/mix/trim snapshot, validation against immutable prepared port metadata, live Builder and native patch transaction, current macro precedence and default restoration. Discrete controls remain draft-only; LV2 and CLAP remain pending with state and latency safeguards. |
| E-21 | Control-rate coefficient decimation | Pending. Existing DerivedScalar caching and block invariance must be retained; benchmark before approximation, compare reference output. |
| E-03 | Non-destructive Chip Lab register editing | Current source resets the engine and panics on any configuration revision. Separate structural resets from sound revisions and verify held notes. |

## Wave 2 — Core differentiators

| ID | Scope | Guardrail |
| --- | --- | --- |
| E-42 | M/S and LR4 crossover graph utility nodes | Verify stereo and parallel reconstruction; shared crossover controls. |
| E-41 | Native graph parity: Convolution, RetroSpace, Vocoder, Faust, Csound | Start with asset-free/IR cases; explicit trust for programmable effects, no audio-thread compilation. |
| E-61 | Musical transport for CLAP/LFO/Pedal/Composer | Current reader reduces the versioned transport to BPM and timestamp. Preserve stale fallback; no hardware clock claim. |
| E-53 | Native incremental external plugin scanner | Current orchestration uses Python scripts. Preserve out-of-process probe isolation, bounded traversal, atomic cache, full rescan. |

## Wave 3 — Compounding versatility

| ID | Scope | Guardrail |
| --- | --- | --- |
| E-43 | Internal node taps, direct parameter modulation, up to 16 graph routes | Validate target schema, bound state, document control delay for feedback. |
| E-01 | External audio carrier for Vocoder | Bounded PCM tap, safe lifecycle, explicit format/underrun policy and own-parent rejection. |

Remaining 90 candidates are exploratory; the user-supplied catalog is the reference for their scope. No automatic publication, installation, or expansion into unranked work.

## Local implementation checkpoints (unpushed, 2026-12-19)

The commits below use a separate local batch ID numbering from the December 11 table above:

- **`de84193`**: per-node soft bypass with ~10 ms crossfade and Effect Builder checkbox (`E-02`), live CLAP/LV2 continuous parameter patching (`E-04`), incremental Sound Pad loading (`E-08`), per-callback `obs_get_audio_info()` removal (`E-21`), 16-sample SVF control-rate decimation in `NativeFilter` and `Formant` (`E-22`), `HYPERDSP_CLAP_MAIN_OWNER` wiring (`E-41`), native OBS hotkeys for Graph, Sound Pad, and Sequencer/Composer (`E-66`), and demand-driven per-node CPU `µs` profiler in MonitorPanel (`E-81`).
- **`fa90532`**: lock-free audio-rate sidechain ring buffer bus wired into `Dynamics` and `DynamicEq` (`E-01`), automatic `bypass_racks` remapping and topology edits with bypassed racks (`E-05`), and event-driven `PropertyWatcher` dialog hook replacing the 150 ms `topLevelWidgets()` timer (`E-31`).
- **`6e6f04c`**: `Vocoder`, `RetroSpace`, `Convolution`, `Faust`, and `Csound` wired into `PreparedGraph` in both `hyperdsp` and `verify-graph` (`E-47`; `libfaust.so.2` and `libcsound64.so` loaded dynamically at runtime via `dlopen`).
