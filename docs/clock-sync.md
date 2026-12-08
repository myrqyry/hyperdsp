# Clock Sync

Standalone OBS source ID: hyperdsp_clock_sync_filter. Optional CMake feature HYPERDSP_BUILD_CLOCK_SYNC (default ON) requires the libsamplerate development library. No ML or Qt dependency. It is intentionally excluded from the fixed-frame graph inventory.

## Controller and timing

Source timestamps are the default reference; alternatively estimate the first frame time from OBS monotonic callback arrival minus the current packet duration. Arrival mode is sensitive to scheduling jitter and burst delivery. Only use sources with meaningful live timing, not local file playback. Clock Sync cannot correct drift of an independent monitoring device. Positive correction means more output samples per input sample (slower input clock relative to the reference); the sign is not the hardware oscillator's frequency error sign.

An original bounded PI phase controller compares elapsed reference time against the integral of requested output sample durations. A 2-second exponential jitter filter feeds proportional gain 0.10/s and integral gain 0.0025/s² with conditional anti-windup. The applied SRC ratio is 1 plus the bounded fractional correction. The displayed drift estimate is the controller integral, not a separately calibrated physical clock measurement. Lock is a heuristic (10 seconds elapsed, absolute filtered phase error below 5 ms and correction not at its limit); convergence can take much longer. Discontinuity detection compares consecutive packet timestamps against the previous input duration; non-increasing timestamps or a difference over 70 ms reset the converter and timeline. A new segment anchors to its first reference timestamp. No continuity guarantee across discontinuities, settings changes or bypass.

libsamplerate fast/medium/best sinc converters run on preallocated application-owned interleaved buffers, returning planar output. Supported formats: 8–192 kHz, 1–8 channels, packets of 1–8192 frames. Larger/invalid packets bypass and reset. Nonfinite input samples are replaced with zero. Output timestamps follow the actual generated frame count using integer quotient/remainder; priming can produce zero output and buffer short packets. Sinc lookahead delays delivery and leaves a bounded amount of unflushed tail audio on discontinuity or teardown. No guarantee of gapless switching. Settings changes prepare a replacement converter on the control path and publish it through a bounded latest-wins ownership exchange. The audio callback adopts it at a packet boundary without taking the control mutex, allocating, or reclaiming an old converter. Returned planar buffers remain alive until OBS has consumed the packet; retired state is reclaimed by a later control publication or source destruction. A pending replacement reports acquiring. Explicit changes still re-prime the converter; no gapless transition guarantee. Mono uses the converter output directly as its single planar channel, eliminating a redundant 8,704-float (34 KiB) scratch plane and output copy. Multichannel conversion retains the prepared planar buffer. Input sanitation and converter quality are unchanged. Application-owned buffers do not allocate in process; the [Linux callback audit](realtime-profiling.md) observed zero interposed allocation/free calls for the tested converter workloads, including variable packets. Hidden library allocation paths and worst-case deadlines are not proven.

The native properties refresh button reads a snapshot; the versioned hyperdsp_clock_sync_status_v1 procedure exposes available, locked, limited, drift_ppm, correction_ppm, ratio, error_ms and relocks for polling. Atomic snapshot readers do not take the processing mutex. A stale snapshot (no packet in one second) cannot report locked. This is not an automatic on-screen meter.

## Reference-rate and continuity diagnostics (v2)

The independent reference-rate estimate is 1e6 times (elapsed
reference seconds / nominal duration of preceding input frames - 1).
It becomes valid after five nominal seconds in a continuity segment.
Unlike the PI integral or applied correction, it is not clamped to
the configured correction limit. The sign follows the existing
positive-output-correction convention. Timestamp jitter can bias the
estimate, especially on short runs and in arrival mode. It does not
measure an independent monitoring clock, physical oscillator, or
end-to-end latency.

The packet interval error is the latest reference timestamp step
minus the preceding packet's nominal duration; the peak is its
absolute maximum within the segment. This includes rate offset and
timestamp irregularity, not just scheduler jitter. A discontinuity
starts a new segment; its gap is not folded into the next segment's
peak. Frame counts are actual accepted input and generated output
frames (including SRC priming effects). Their difference is not a
hardware buffer occupancy or underrun estimate.

The unchanged v1 procedure remains available. The additive
`hyperdsp_clock_sync_status_v2` procedure exposes:

- available, fresh, state: pending, acquiring, locked, limited,
  stale, invalid or unavailable. Only fresh snapshots may claim
  lock, correction limit, or a valid reference estimate; stale
  numerical values may remain for historical inspection.
- reference_valid, reference_ppm, drift_ppm (PI integral),
  correction_ppm, ratio, error_ms (filtered phase error),
  interval_error_ms, peak_interval_error_ms.
- input_frames, output_frames (current continuity segment);
  relocks, invalid_packets, converter_failures (current prepared
  converter lifetime); last_reset (initial, discontinuity,
  invalid_packet, converter_failure, external).

The producer publishes these through its existing bounded atomic
snapshot, not a callback mutex or event queue. Failed snapshot
reads return unavailable. A prepared replacement clears the
reported measurements until adoption. No new dependency, native
driver, extra buffering, or PI controller tuning is introduced.
Timestamp arithmetic rejects values that would overflow the
output timestamp range.

FlexASIO was reviewed as an externally installable Windows
ASIO-to-PortAudio adapter, not a universal OBS capture solution.
Its [backend guide](https://github.com/dechamps/FlexASIO/blob/master/BACKENDS.md)
and [FAQ](https://github.com/dechamps/FlexASIO/blob/master/FAQ.md)
distinguish backend-dependent buffering and independent-device
clock problems. Its source is MIT-licensed; its ASIO SDK licensing
is separate. No driver code is embedded or installed. A future
native device transport should reuse the existing Clock Sync
contract rather than duplicate correction logic.

## Evidence and provenance

The design was motivated by [norihiro/obs-async-audio-filter](https://github.com/norihiro/obs-async-audio-filter), particularly its use of asynchronous resampling and slow feedback to correct independent clocks. HyperDSP uses its own PI controller, preallocated buffer handling, bounded correction and diagnostics; no upstream plugin source was copied. libsamplerate is linked as a system dependency (BSD-2-Clause). The upstream plugin uses a different lag-lead controller.

Core tests simulate 150 seconds each of -400, 0 and +400 ppm reference duration offset at 48 kHz stereo with 0.2 ms sinusoidal timestamp jitter. Final corrections -401.716, -0.395, +400.927 ppm; steady-state frame count difference from ideal less than 53 frames including converter lookahead, stereo proportionality and RMS preserved. Additional tests exercise all three quality modes, variable packets and 44.1 kHz mono, configured saturation at 100 ppm, invalid input and relocking. Actual libobs source-to-filter-to-downstream-filter routing processes 15,000 accelerated synthetic packets at +400 ppm, generating 7,202,828 frames (ideal 7,202,880; difference includes SRC priming), continuous timestamps and preserved stereo, with correction +401.321 ppm. The test verifies settings and diagnostics and a timestamp jump. These are simulated timestamps, not a 150-second hardware capture or measurement of monitoring stability. Physical devices, OBS arrival-mode behavior in real workloads, long-running CPU budget and listening quality remain unqualified.

### December 5 v2 qualification

Core tests retain the previous waveform and PI correction assertions
and add independent reference estimation under simulated jitter,
actual segment frame counts, correction saturation (+400 ppm
observed at a +100 ppm applied limit), invalid/rewound timestamp
handling and uint64 timestamp range rejection. The real libobs
filter-chain test reports +400 ppm independently, 7,200,000 input
frames and 7,202,828 generated frames, matching downstream capture.
It verifies stale reference/lock invalidation, pending replacement,
and new-segment accounting after a timestamp jump. The new native
test initially failed against the old module without v2; rebuilt
module passes both clock tests (5.29 s).

A strict allocation-audited Linux callback benchmark at 48 kHz,
stereo, 120 frames measured 2,000 callbacks in each of the idle and
concurrent irrelevant-settings-write phases. Output/timestamp parity
passed, zero observed allocator/free calls and zero measured wall or
thread CPU overruns against the 2.5 ms block budget. Idle/edit p99
21.35/27.65 us, maximum 30.51/33.49 us. This single isolated run
does not establish a real device's latency, glitch rate, or a
performance improvement over the prior build.
Logs: build/clock-diagnostics-20261205/focused.log and callback.log.

Full configured Linux Release build and CTest: 82/82 passed in
121.11 seconds (ctest.log). This is the current local worktree,
including unrelated pre-existing edits; only the Clock Sync changes
are included in this checkpoint. No live OBS installation or
Windows device qualification.
