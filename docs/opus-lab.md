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
