# Opus Lab (experimental)
Standalone native audio filter included in the standard HyperDSP build.
The official upstream source archive is checked in under third_party/opus,
including generated neural codec model data. CMake verifies SHA256
6ffcb593207be92584df15b32466ed64bbec99109f007c82205f0194572411a1,
builds static Opus with OSCE, deep PLC, BWE and DRED, installs upstream
notices and hides the archive's symbols on Linux. No system codec
replacement or network access. Developers can override the archive path
with HYPERDSP_OPUS_ARCHIVE only for the same verified source bytes.
The 1.6.1 CMake recipe explicitly supplies ENABLE_OSCE_BWE to match the
upstream autotools OSCE configuration.

48 kHz mono/stereo only; other formats bypass. The filter operates on real
20 ms Opus packets. Loss is deterministic: drop the final N packets in
each configured period (clamped below the period); period 0 or 1 disables
loss. FEC uses the next received packet only if LBRR is present; otherwise
use normal decoder concealment. LACE/NoLACE and BWE use the actual Opus
decoder and apply only to eligible speech coding modes. Neither guarantees
reconstruction of the original signal. Conventional mode is default.

Fixed two-frame buffering plus encoder-reported lookahead (2232 samples,
46.5 ms in tests). Dry ring matches this nominal delay, including at mix 0;
neural processing may affect phase and effective alignment. OBS timestamps
are not changed and other sources are not delay-compensated. Not intended
for sample-accurate capture. New settings prepare new codec state on the
control path; changes and timestamp discontinuities over 100 ms re-prime.
Synchronous encode/decode on the audio callback with bounded preallocated
host buffers; no hard realtime/deadline or allocation-free libopus claim.
Avoid timing-critical live use until profiled. No graph node or automatic
catalog entry yet; add via the native OBS filter picker.

Native Properties show a runtime snapshot with the prepared OBS sample rate,
channel count, processing mode and nominal delay in milliseconds and samples.
Use **Refresh runtime status** after audio arrives or settings change. Unsupported
formats explicitly report bypass and zero codec delay; a supported newly
prepared generation reports waiting until the audio callback adopts it.
The last observed block's outcome and delay are distinct from the prepared
delay. The readout reports missing planes, format changes and preparation
rejection where observed. It is not continuous activity monitoring, measured
end-to-end latency, or a guarantee that a disabled/idle filter is processing.
Worker fallback can still deliver delayed dry audio.

The optional control-path procedure `hyperdsp_opus_lab_status_v1` returns
state, status, sample_rate, channels, prepared_latency_samples,
observed_latency_samples, block_seen and settings_rejected.
State describes the prepared generation and its last observed block.
The callback publishes a single packed lock-free observation (generation,
outcome, delay); formatting and the prepared-state mutex are control-path
only. Existing stats/timing/recovery procedures are unchanged.

Stats procedure hyperdsp_opus_lab_stats_v1 returns encoded, lost, plc, fec,
errors, bytes and latency_samples. Counts cover the active stream segment;
lost counts resolved pending packets, not the final outstanding packet.
Stats are independent atomics, not a transactional snapshot.

Verification: actual native OBS source audio, 80 encoded packets, 31 resolved
losses (27 PLC, 4 FEC), zero errors. Standalone 150 encoded, 59 resolved losses
(54 PLC, 5 FEC), exact arbitrary-block partition parity, delayed dry stereo
equality, reset parity, changed output with combined neural/BWE mode. See the independent BWE benchmark below; no speech intelligibility or listening claim.

## Worker mode and deadline telemetry

Enable **Process codec on worker (adds 40 ms)** to move all codec calls
(including reset) off the audio callback. Two bounded eight-block SPSC
queues carry 20 ms jobs/results with epoch and sequence tags. Nominal
delay is 4152 samples (86.5 ms); there is one full frame period of worker
slack after capture. Missing/late output uses same-time delayed dry input,
not stale processed audio. A missing input block resets worker codec
history and uses dry during re-priming. Timestamp resets invalidate old
epochs. Settings replacement prepares/joins threads only on the control
path. Worker polling is 0.5 ms; no condition-variable wake from audio.
Changing modes changes latency and resets state; no crossfade or global
compensation. Wet/dry recovery may be audible. Synchronous remains default
for compatibility.

`hyperdsp_opus_lab_timing_v1` reports active mode, worker frames, missed
presentation deadlines, input/result queue drops, worker and audio
callback maximum nanoseconds, callback count and overruns (elapsed
callback duration above the supplied sample block duration). Independent
atomic observations, not a coherent snapshot or hard real-time guarantee.
Timing includes the native filter callback work except its final counter
publication. Counts are per prepared instance; worker counts are lifetime,
codec counters reset with stream history.

Actual OBS 160 x 480 samples: maximum synchronous callback 257.024 us,
worker-mode callback 8.175 us, worker block 252.786 us, zero misses/drops/
overruns. Real neural standalone paced 70 x 960 sample frames: exact
synchronous output shifted by 1920 samples, p95 5.99 us, max 7.04 us,
worker max 538.08 us. Unpaced overload forced queue drops and preserved
exact delayed dry at mix zero; reset prevented old dry leakage. These
are single-machine observations, not deadline guarantees.

## Deep redundancy mode

Optional DRED encodes up to 160 ms of redundancy and uses a three-future-
packet playout horizon. Adds 40 ms to either processing mode (126.5 ms
nominal with worker). Speech-oriented; actual available coverage depends
on packet content and encoder allocation. DRED enables at least decoder
complexity 5 and encoder complexity 10. FEC from the immediately following
packet has priority, followed by DRED only if the reported coverage
contains the missing frame, otherwise ordinary concealment.
Opus 1.6.1 clears DRED duration on encoder reset; restore the setting
explicitly. Counts via hyperdsp_opus_lab_recovery_v1(out int dred).
The reusable OpusDredReceiver accepts bounded, reordered 20 ms 48 kHz
payloads with caller-supplied extended sequence numbers. It rejects
duplicates, expired/out-of-window and invalid duration/structure packets.
Call render_next at an externally determined deadline. No network
socket, RTP timestamp mapper, jitter adaptation, authentication or
integration with an existing media transport is provided. No arbitrary
remote-input fuzz/security qualification yet.

Actual reordered packet fixture: 36/36 missing frames handled by received
DRED, zero decoder errors, distinct from neural PLC-only control. Actual
OBS worker round-trip: 14 DRED and 7 PLC of 21 lost packets, no errors,
missed deadlines or queue drops; 6072 samples nominal latency.

## Independent BWE-only benchmark

Build the standalone utility against the already qualified static Opus:
```sh
c++ -std=c++20 -O2 -Ibuild/deps/opus-1.6.1-src/opus-1.6.1/include \
    tools/benchmark-opus-bwe.cpp build/deps/opus-build/libopus.a -lm -o build/benchmark-opus-bwe
python3 tools/benchmark-opus-bwe.py build/benchmark-opus-bwe speech48.wav
```
Input is a local 48 kHz mono PCM16 WAV, 3–60 seconds. Both decoders consume
the exact same 24 kbps packets at complexity 4 (no LACE/NoLACE/deep PLC);
only OSCE BWE differs. Count SILK-WB eligibility from TOC, reject <90%.
Align against reference using 0–4 kHz correlation, evaluate active 40 ms
windows with 20 ms hop, report 8–20 kHz energy error, high/low-band log
spectral RMS error and average decode wall time. This is not PESQ, STOI,
a listening test or proof of recovered original high frequencies.
On generated eSpeak speech ("Speech restoration should preserve the rhythm
and articulation of a quiet voice..."), resampled to 48 kHz, 803/803 WB
packets: baseline/BWE high-band energy error -12.22/+1.38 dB; high-band
log spectral error 13.77/18.71 dB; low-band error 5.62/5.63 dB; mean
decode 21.41/94.63 us. Energy restoration improved, spectral accuracy
worsened. Both aligned lags 309 samples. Synthetic speech only, not a
recorded speech corpus. BWE remains optional.

### Recorded speech and independent switch qualification (2026-12-02)

Xiph's published original speech recording:
https://media.xiph.org/opus/samples/examples/speech_orig.wav
SHA256 625ae47a791214ca5cef9927ac51ea085158a5ca1e3cc77db019b15579d63aa5.
Original 48 kHz mono PCM16, 10.8 seconds; no source audio committed.
Using the same paired benchmark, 540/540 SILK-WB packets, 444 active
windows, aligned lag 309/308 samples. Conventional/BWE high-band
energy error -22.33/-5.10 dB, high-band log spectral error 22.23/10.77 dB,
low-band error 5.398/5.405 dB, mean decode 20.548/95.796 us.
Unlike the synthetic fixture, this recording improved both high-band
metrics. Single recording and objective metrics only; no listening
or general speech quality claim.

Conventional + BWE now selects decoder complexity 4 (BWE threshold),
without activating deep PLC (5), LACE (6), or NoLACE (7).
DRED retains its independent minimum complexity of 5. Previously the
checkbox was ineffective at conventional complexity 0; RED output
was identical to BWE-off. BWE-enabled decoders are reinitialized in
their preallocated storage on reset, restoring selected complexity and
BWE; plain RESET_STATE left a measurable previous-stream difference in
both OpusLab and the packet receiver. Tests reproduce this and confirm
fresh-stream sample equality, with worker-mode output parity at the
additional fixed delay. No new real-time guarantee for synchronous
reset/model initialization. Worker mode remains preferred for BWE.
Seven focused Opus tests passed. Existing live OBS module was not
replaced while running. No network socket/transport adapter added.
