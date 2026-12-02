# December 1, 2026 — Architecture audit candidate inventory

Source: user-supplied HyperDSP architecture audit (100 candidates, ten curated recommendations). These are investigation candidates, not claims of missing or completed functionality. Reconcile each with current source, roadmap and measured behavior before implementation. Preserve standalone deterministic DSP, optional producer contracts, graph draft/apply safety, bounded callback ownership, known-latency alignment and native-platform packaging.

## Order and acceptance

1. Measured performance and safe worker lifecycle (41–50): avoid speculative approximations and verify actual callback output, allocation and time distributions.
2. Transactional graph authoring and live parameters (1–12, 51–65): separate structural settings from callback-safe scalar changes; validate invalid edits, state retention and UI undo/redo.
3. Audio-rate routing and flagship studio DSP (13–26): timestamp-aware multi-consumer transport, explicit discontinuity/underrun policy, independently verified standards and latency.
4. Creative processing (27–40, 94–100): preserve existing timbres by default; measure aliasing, latency, stability, intelligibility and numerical error.
5. Native audition/telemetry (66–75): actual playback and A/B alignment on each supported platform, not merely backend compilation.
6. Optional automation and ecosystem interop (76–86): reuse existing versioned source actions and musical transport; optional MIDI provider rather than duplicated routing.
7. External host expansion (87–93): existing optional third-party host first where suitable; validate licensing, plugin lifecycle, scan isolation, package and callback contracts.

## Numbered candidate index

- 1–12 Graph: live parameter patches, nonlinear bindings, node bypass/mute/solo, M/S and crossover/router utilities, vocoder node, internal modulation taps, selectable equal-power blend, named A–H snapshots, integer latency delay, declared LADSPA latency, per-node peak/clip, sum guard.
- 13–26 Studio: true-peak lookahead limiter, BS.1770 loudness, audio-rate sidechain/carrier, multiband static/dynamic EQ, detector filters, peak/RMS and automatic release/makeup, upward/per-band dynamics, mono bass/polarity, saturation compensation/asymmetry/DC blocking, half-band oversampling, mic TPT migration, transient lookahead/detector, sidechain listen, channel topology.
- 27–40 Creative: learned spectral noise floor, formant/phase-linked pitch shift, real FFT and selectable STFT, modulated 8-line FDN/freeze/duck, Hermite delay and feedback filters, musical modulation sync, external/polyphonic vocoder, voice-pitch/confidence modulation, pitch range/hysteresis, five-formant topology, vowel pad, sibilance bleed, vectorized vocoder, spectral freeze/morph.
- 41–50 Performance: idle-ramp caching, bounded transcendental approximations, channel-outer graph mixing and active-span clear, persistent Sight reader and batched polling, optional node timing, Clock Sync holdover/diagnostics, audio format cache, bounded graph snapshot pool, sidechain self-feedback, denormal audit.
- 51–65 Builder: undo/redo, arbitrary deletion/cable splice, live edit, topological layout, macro deck, quick-add/splice palette, node status/controls, multi-select/subgraphs, preset lifecycle/bundles, inspector controls/reset, modulation indication, draft/live diff, JSON validation, grid/shortcuts/minimap, focused UI decomposition.
- 66–75 Audition: native A/B playback, short dry mic capture, transfer/THD/phase curves, live pre/post FFT, interactive dynamics curve, peak-hold/RTA/spectrogram, latency-aligned comparison, global rack, isolated LADSPA preview, wet WAV export.
- 76–86 Automation: native hotkeys, graph control proc (separate WebSocket adapter where needed), scene morph, expanded Sight fields, transport phase/quantized recall, shared legacy route UI, MIDI learn/notes, modulation conditioning, outbound events, source actions, gain calibration.
- 87–93 Hosting: native scanner, CLAP, LADSPA smoothing, scan quarantine/watchdog, custom directories, dual-mono/M/S wrapper, catalog-backed properties.
- 94–100 Retro Speech: dynamic text proc/file trigger, live LPC voice, cached sinc kernel, chunked synthesis/cache, repeat frames/rates, tract visualizer/sculptor, WAV/LPC export.

## Reconciliation and checkpoints

- #44 partial: one worker-owned tracking receiver, one inventory per tick, one snapshot per channel for X/Y/pinch, release on unsubscribe/shutdown. Keep 100 ms cadence until measured producer overhead and independent polling cadence justify faster reads. See [Sight interop](sight-interop.md). Actual installed Sight producer timing remains unqualified.
- Current FFT already has measured optimized complex butterflies; compare against that baseline before adopting real FFT. No claimed 2x speedup. Preserve the existing 24-sample Color alignment and aliasing floor until alternate oversampling qualifies.
- Existing source actions, retro speech, tempo-aware echo/ping-pong, shared subscriptions and custom search directories may satisfy parts of proposals; verify and extend rather than duplicate.
- A scalar peak subscription is not a timestamp-aligned PCM bus. Do not increase polling rate globally or confuse modulation snapshot freshness with waveform alignment.
- Equal-power crossfade is optional for uncorrelated paths, not a replacement for correlated unity-preserving transitions. CLAP scanning isolation does not guarantee arbitrary third-party audio callback safety.

- #43 implemented: channel-major mixing, active-span clears and direct copy for single unity-weight inputs; maintain finite input handling and ordered accumulation. #9 partial: exact preallocated integer branch delay, with fixed-output padding still to migrate. See [graph runtime](effect-graph.md).
- #41 partial: memoize the exact effective cutoff/Q and gain conversions in Native Filter, Dynamic EQ and Dynamics. No approximate math or changes to ramp timing. Formant already caches its derived coefficients. Color drive caching was tried and removed after repeat measured 4× slowdown. Remaining engines require workload-specific profiling. See [realtime profiling](realtime-profiling.md).

- #51 implemented: bounded session-local undo/redo across draft graph/layout, controls/routes/parameters and document replacement; single history step per node drag; no implicit Apply. Existing persistent previous-draft recovery retained.
- #52 implemented for safe interior bypass and cable insertion: signed weight products, overlap summation, binding/route cleanup and position/index remap. Mixed or weighted final output requires inserting a neutral Gain mixer first. Invalid/over-limit rewrites are atomic refusals; no automatic live updates.
- #54 implemented: explicit dependency-ranked DAG Layout, undoable without affecting DSP graph JSON. Existing manually placed nodes are preserved during insertion/removal; no minimap or crossing-minimization claim.

- #1 implemented for compatible native base-parameter edits: complete typed targets with per-node versions in the existing latest-wins handoff. Preserve node, alignment, graph modulation, and external subscription state. Fixed configuration, topology, bindings/routes and third-party parameter changes still require replacement. Different-definition preset recall remains on the existing replacement path.
- #53 implemented: opt-in Inspector Live parameters with 75 ms coalescing, exact expected-graph conflict check, no implicit structural Apply, disarm on other edits/target changes/undo, and unchanged draft recovery behavior. See [runtime contract](effect-graph.md#state-preserving-parameter-patches) and [widget behavior](effect-builder.md#live-parameters). Actual echo, reverb, spectral and modulation continuity verified; Linux stress benchmark audited the real callback under 73,279 control writes.

Next: audio-rate sidechain and carrier routing (#15/#33), beginning with the external PCM lifetime, sample-clock alignment, and bounded ring handoff contract. The existing peak subscription is not an audio bus. Alternatively the fixed output integer padding (#9) is a small independent follow-up. Keep true peak/LUFS and richer detector controls high in the roadmap; do not trade safety/latency for feature count.


### Surround topology checkpoint (#4/#20/#26, partial)

Standalone explicit 5.1/7.1 topology, stereo-safe fold compensation,
immersive panning, channel trims, independent LFE low-pass send, exact
15 ms delay and block peak/RMS telemetry. The shared engine does not change
OBS's master layout or assume silent channels are absent. Graph routing,
full crossover bass management, independent polarity, channel audition,
and global mix processing remain separate work. See [surround](surround.md).
