# Opus Lab (experimental)
Standalone native audio filter, available with an explicit offline build option:
`-DHYPERDSP_OPUS_ARCHIVE=/absolute/path/opus-1.6.1.tar.gz`.
Obtain the official source from https://opus-codec.org/downloads/ .
CMake checks SHA256 6ffcb593207be92584df15b32466ed64bbec99109f007c82205f0194572411a1,
builds static Opus with OSCE, deep PLC and BWE, includes upstream licenses,
and hides the archive's symbols on Linux. No replacement system codec, no
automatic download, no DRED or network transport. Default builds unchanged.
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

Stats procedure hyperdsp_opus_lab_stats_v1 returns encoded, lost, plc, fec,
errors, bytes and latency_samples. Counts cover the active stream segment;
lost counts resolved pending packets, not the final outstanding packet.
Stats are independent atomics, not a transactional snapshot.

Verification: actual native OBS source audio, 80 encoded packets, 31 resolved
losses (27 PLC, 4 FEC), zero errors. Standalone 150 encoded, 59 resolved losses
(54 PLC, 5 FEC), exact arbitrary-block partition parity, delayed dry stereo
equality, reset parity, changed output with combined neural/BWE mode. No
isolated BWE effectiveness, speech intelligibility or listening claim.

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
