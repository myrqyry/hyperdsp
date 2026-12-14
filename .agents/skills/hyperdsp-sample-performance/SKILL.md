---
name: hyperdsp-sample-performance
description: Use when implementing or verifying HyperDSP sample preparation, Sound Pad slicing, pitch-preserving duration, prepared loops, shared musical transport launches, Composer/Sequencer sampler behavior, or their persistent settings. Not for ordinary effect graphs, neural audio inference, hardware MIDI drivers, visual shaders, or generic packaging and deployment.
---

# HyperDSP Sample Performance

## Recover the actual contract

Read AGENTS.md, relevant ACTIVE_WORK.md entries, and:

- docs/sound-pad.md
- docs/dspark-integration.md
- docs/song-composer.md
- docs/yawn-integration.md when the change concerns the roadmap.

Determine whether the task changes sample preparation, playback,
transport scheduling, persistent state, or native presentation.
Inspect the existing implementation and tests before adding another
engine, sampler, clock, source type, or dependency.

## 1. Select the existing owner

Reuse:

- Sound Pad: src/sound-pad-source.cpp
- Sampler: src/framework/dsp/sample_instrument.hpp
- Song model/player: src/framework/dsp/song_composer.hpp
- Preparation: src/framework/dsp/pad_stretch.*, pad_spectral.*,
  pad_loop.* and wav_audio.hpp
- Shared transport: src/interop/timeline_tempo.*
- Native editors: src/ui/sound_pad_panel.cpp and
  src/ui/song_sampler_dialog.hpp

Use the pinned DSPark source and third_party/dspark/PROVENANCE.md for
version-specific algorithm contracts. When extending the dependency,
pin the upstream revision, review its license and transitive includes,
retain only the needed unmodified files, and verify packaged notices.
Keep native intrinsics in a separate compilation unit from OBS/SIMDe
headers. Do not introduce another runtime merely because an upstream
application implements a similar feature.

## 2. Preserve preparation boundaries

Decode and analyze the original WAV. Keep trim coordinates relative
to that original, not to a previously processed buffer.

Perform expensive analysis, stretching and loop rendering on the
preparation worker or offline export path, not during note rendering
or an audio callback.

Validate rate, channels, interval, requested duration and retained PCM
budget before accepting a prepared result. Account separately for
temporary preparation memory.

Cache original analysis by source identity within a preparation pass.
Share prepared PCM only when all preparation-affecting inputs match.
Keep disabled and unity settings on the established playback path.
Do not silently replace a requested failed preparation with dry audio.

## 3. Preserve musical timing semantics

Use the existing validated Timeline transport for external timing.
Do not silently substitute an internal clock when the selected
transport is unavailable.

Distinguish launch boundary and clock phase, prepared sample duration,
repeating loop period, and continuous tempo synchronization.

For exact beat loops, calculate the target period at sample resolution.
Prepare period plus overlap, then remove the overlap through crossfade
rendering. Match the comparison window to the overlap when evaluating
a fixed-end seam. Verify the output period rather than assuming it.

See docs/dspark-integration.md for exact units and bounds.

## 4. Protect settings and user-owned audio

Use the existing source and song schemas. Preserve older defaults
and version new persistent fields when required.

Keep previews separate from accepted settings. Use the same preparation
path for preview and playback, and revalidate source identity, relevant
settings and preparation revision before applying.

Do not modify original WAV files. Keep absolute pad-slot identity
through bank changes. Preserve unrelated MIDI, appearance and
instrument state. Make cancellation and recovery explicit. Follow the
documented reload and restore semantics.

## 5. Verify the actual consumer

Use the repository's test-first workflow for new behavior.

Select the smallest relevant tests from:

    ctest --test-dir build --output-on-failure \
      -R '^(pad-loop|pad-spectral|pad-stretch|sound-pad-obs)$'

    ctest --test-dir build --output-on-failure \
      -R '^(composer-core|composer-obs|shape-obs|song-import-obs|song-midi-import|clap-song|clap-song-mono)$'

Build the required executables and catalog fixtures first.
Confirm the selected tests exist in CTest.

Test appropriate positive, disabled, invalid and recovery paths.
When comparing onset or tempo algorithms, use annotated fixtures,
including sustained tones, silence and opposite-polarity stereo;
retain the existing alternative until comparative evidence warrants
a replacement.

For audio behavior, measure captured PCM, duration, pitch, repeated
periods, channel relationship and partition invariance as applicable.
For Composer changes, compare live pattern rendering and offline
WAV export when both consume the changed path.

For native controls and Timeline interoperability, use the isolated
OBS frontend probe documented in docs/sound-pad.md.

A compiled dialog, saved setting or accepted OBS procedure is not
proof of audible behavior.

## 6. Preserve a truthful delivery boundary

Record the exact source/build identity, focused results, broader
regressions and remaining unverified paths. A passing isolated rerun
does not turn a failed full-suite run into a clean pass.

Route native Qt implementation to obs-native-ui-development,
package qualification to obs-plugin-ci, and explicit publication
to push-ez. Reuse verify-delivery for final acceptance.
Report staged, installed, committed and published states separately.

Done: the changed real sample-performance path is verified, original
audio and compatible settings are preserved, and unverified behavior
remains explicitly identified.

For provenance and designed behavioral cases see SOURCES.md and EVALS.md.
