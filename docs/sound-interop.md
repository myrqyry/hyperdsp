# Optional Sound classification interop

Producer contract inspected in live-latent-lab-sound-public: docs/sound-signal-interop-v1.md, src/interop/sound_signal_client.hpp and src/yamnet-worker-filter.cpp.

HyperDSP resolves a selected classification filter by parent/filter UUID, validates attachment/enabled state and calls sound_signal_read_v1 with stream=category and exact category. It accepts only connected, available classification scores and clamps finite values to [0,1]. It does not instantiate inference. A single module worker polls subscriptions outside the audio callback, using weak subscription references and a packed atomic timestamp/quantized score per subscription. Bindings replaced on channel/category change have independent snapshots; audio reads only current bindings. Polling takes no DSP lock. Audio ignores snapshots more than 500 ms old, using read-start time so a delayed response cannot refresh an old sample. Shared matrix smooths new snapshot values over 10 ms. Sound itself rejects stale predictions after 2500 ms in the inspected producer.

Tests use a contract fixture registered with real libobs under the producer source ID and the actual v1 procedure signature, not an inference model. The native test verifies expected amplitude modulation, unavailable/disabled/detached producer fallback. The LADSPA test uses the actual SDK amplifier control port, checks UUID picker, slow producer expiry, missing category fallback and recovery. Both exercise actual OBS filter callbacks and stereo audio capture. A live Sound model producing category scores, frontend visual smoke, and installed-plugin migration remain unqualified. Serial polling can be delayed by a blocking producer; timestamps fail closed for audio but shutdown still depends on producer calls returning. Exact category text entry is currently used; a category inventory UI is future work.

## Micro VAD producer (2026-12-06)

The existing source-6 Sound category route also accepts the
`lll.sound.micro_vad` filter (Sound c78d32c). Choose Sound category
confidence, select the source/filter channel labeled
"category: Voice activity", enter the exact category `Voice activity`,
and choose the destination and modulation amount. No new route ID,
schema, model dependency, automatic gating or substitution for YAMNet.
The normalized 0..1 value is advisory, not a calibrated probability.
The native, LADSPA, common route and Builder pickers share the same
discovery helper. A missing/disabled/detached channel or wrong category
continues to contribute zero.

RED: the actual Sound module was excluded from picker and worker.
GREEN: `tests/verify-micro-vad-interop.cpp` compiled with the production
external_inputs.cpp and loaded the real Sound module into libobs 32.0.1.
Three seconds of the pinned speech fixture at 48 kHz stereo gave peak
1.0; one second of silence peaked at 0.0156863. Picker, shared
subscription identity, wrong category rejection, disable, reenable,
expiry and removal passed. The first green attempt incorrectly required
a nonzero score at the end of the speech clip (which contains silence);
the final test verifies shared subscription identity instead.
Existing verify-external-sharing passed sidechain and Sight checks.
Reproduce:
```sh
c++ -std=c++20 -O2 -Isrc -I"$(pkg-config --variable=includedir libobs)/obs" \
  tests/verify-micro-vad-interop.cpp src/interop/external_inputs.cpp \
  $(pkg-config --libs libobs) -pthread -o /tmp/hyperdsp-micro-vad
xvfb-run -a /tmp/hyperdsp-micro-vad "$SOUND_MODULE" "$SOUND_DATA" "$SPEECH_PCM16"
```
Fixture: 48000 signed 16-bit little-endian mono samples at 16 kHz,
from pinned pymicro-features speech.wav (see Sound qualification).
The test exercises the real consumer worker, not the complete DSP
filter or Builder rendering. Full suite and install not performed;
other concurrent retro-instrument edits preserved.

## Mainline reconciliation and installed acceptance (2026-12-06)

Merged the remote shared-CI history into the expanded HyperDSP main at
7b794b9, retaining the 84-case inventory, current native dependency and
runtime packaging gates, and pinned shared engine 47121f8. The primary
Release build passed all 84 CTest cases (156.80 seconds), with exact
inventory verification and no skipped cases. Existing concurrent
uncommitted retro build and regression-test changes were preserved
byte-for-byte; the test run included that working tree, not a clean
export of the merge commit. No hosted cross-platform qualification was
run here. Installed the staged module after matching all previous source
registrations and verifying the rollback copy. The actual installed
module passed the native OBS test (exit 0); teardown logged graphics
context debug messages, not newly diagnosed in this pass. The changed
uncommitted retro build helper was not installed. Removed the temporary
stage and merged shared-CI worktree. No user scenes or settings changed.

Publication attempted normally; pre-push guard rejected 36 vendored
source files containing inherited TODO/FIXME, register bit notation,
and emulator approximation comments. Some describe genuine upstream
limitations, so blanket exclusion would conceal useful information.
No hook bypass, source-comment scrubbing or forced push was used.
Local main contains remote main; publication remains blocked until
the vendor findings are explicitly reviewed. Logs, JUnit, original
dirty patch and rollback checksums are retained in Windows AI-Storage
wake-probe.Gay4nj/reconcile-2026-12-06.

## CREPE pitch producer (2026-12-09)

The existing source-6 Sound route accepts the optional
`lll.sound.crepe_pitch` producer via the typed
`sound_signal_pitch_v1` procedure. Choose **Sound category / pitch**,
select the CREPE parent/filter UUID, and enter one exact metric:

- `Pitch confidence`: peak model activation in [0,1].
- `Pitch height`: voiced log-frequency mapped from 32.7 to 2000 Hz
  into [0,1], clamped at the endpoints.
- `Pitch voiced`: 1 for voiced, 0 for unvoiced.

Unavailable, disabled, removed, invalid and unknown metrics contribute
zero. Unvoiced pitch height is zero. The established polling worker and
atomic snapshots remain in use; no inference, procedure call or model
ownership enters the DSP callback. No source ID/schema changes or neural
dependency. Existing YAMNet/Micro VAD category semantics are retained.
All common Sound pickers expose the available exact metric names.

RED: the actual CREPE producer was excluded and all metric routes
returned zero. GREEN: the real Sound combined module, actual CPU
CREPE ONNX weights and HyperDSP's production external polling code
passed discovery, confidence (0.930877 at 440 Hz), pitch height
(0.632151), voiced flag, shared subscription identity, invalid metric,
silence, disable, recovery, expiry and removal. The focused configured
CTest selection passed all seven cases including fixture prerequisites,
native OBS, Builder, graph modulation, composer import and existing
external sharing. The cross-plugin test is a real consumer-worker test;
it is not a full pitch-driven DSP/audio audition. No automated
vocoder F0 replacement or shader bindings are implied.

```sh
c++ -std=c++20 -O2 -Isrc -I"$(pkg-config --variable=includedir libobs)/obs" \
  tests/verify-crepe-interop.cpp src/interop/external_inputs.cpp \
  $(pkg-config --libs libobs) -pthread -o /tmp/hyperdsp-crepe
xvfb-run -a /tmp/hyperdsp-crepe "$SOUND_MODULE" "$SOUND_DATA" "$CREPE_WORKER" "$CREPE_MODEL"
```

## Neural Resonator excitation

Create a HyperDSP MIDI Instrument / Chip Lab source, choose **Impulse exciter (resonator / percussion)**, then add Sound's **lll.sound Neural Resonator** audio filter and select its locally converted model pair. The new engine emits velocity-scaled impulses through the normal OBS source audio path; notes within a processing interval sum up to the amplitude limit. It is an exciter, not a chromatic oscillator. MIDI note-off does not truncate the downstream resonant decay; panic clears pending excitation. Sound owns material inference, polygon editing, and the filter bank. Existing MIDI input, keyboard, instrument gain and OBS filters remain the integration surface.

The real two-module acceptance test exercised velocity 127 and 64 (wet energy approximately 0.01821 and 0.00463) and verified exact dry impulse output. The standalone impulse test and six selected regression cases, including bass/chip OBS, instrument keyboard, composer, and song import, passed. Song Composer engine selection and automated neural material modulation are separate follow-up work.
