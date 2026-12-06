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
