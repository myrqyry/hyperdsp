# Native time effects

The reusable FractionalDelay in src/framework/dsp/time_effect.hpp prepares a channel-major circular buffer sized to two seconds plus two samples per channel, using linear interpolation between neighboring taps. TimeEffect owns that buffer and the shared modulation matrix, mixer, parameter ramps and linked oscillator clock. At stereo 48 kHz the delay buffer occupies 768,016 bytes; storage scales with channels and sample rate and is allocated on reset/control path only. Feedback is bounded to +/-0.95 and internal delay writes to +/-128 to prevent unbounded invalid signals; this is not an output safety limiter. Feedback damping is a one-pole smoothing coefficient (0 bypass, 0.99 maximum), not a sample-rate-independent cutoff. Negative feedback alternates polarity. Feedback routing crosses adjacent channel pairs in ping-pong mode, not all channels indiscriminately.

Echo uses a fixed fractional tap, chorus averages two moving taps in quadrature, flanger uses one moving tap plus feedback, vibrato uses one moving tap without feedback. Chorus has no feedback. Delay center/oscillator excursion are constrained to the mode-specific short-delay limit. Stereo spread offsets adjacent channel oscillators by up to half a cycle. Pure vibrato requires full wet. Wet/dry intentionally mixes delayed and undelayed samples; there is no dry alignment for creative delay effects. Mode changes logically clear history in constant time (without zeroing the backing buffer); continuous parameters ramp over 10 ms. Manual glide and intentional modulation can pitch-shift. Echo/Ping-pong also support crossfaded retiming (below); switching effect modes still clears history. No dedicated sample-aligned sidechain.

Core tests verify 48-sample echo and ping-pong impulse sequences, fractional 1.5-sample interpolation, negative feedback, damping, maximum 2-second delay and wrap at 44.1/96/192 kHz, modulated delay block partition independence, stereo phase differences, finite output, bypass and external mix routing. Actual libobs stereo capture exercises all five effect modes, half-period cancellation, full-period addition, feedback gain, cross-channel ping-pong and Sound confidence modulation/fallback with a contract fixture. Measured 1 kHz echo at 1 ms and 0.5 feedback gives 0.565685 RMS; the ping-pong pair gives 0.452548/0.339411. No live neural inference, installed GUI or CPU-budget qualification.

The OBS adapter prepares format-dependent engine storage and external subscriptions on the control path, then adopts latest settings at audio block boundaries without a processing mutex. Same-mode edits preserve DSP history; explicit mode/topology changes retain their documented reset behavior. A downstream libobs regression compares two freshly created filters on identical bursts and silence, with concurrent changes to mode-inactive controls on one, and checks both channels sample by sample.

The [Linux callback audit](realtime-profiling.md) includes echo with concurrent settings edits and allocation instrumentation. The [native CI matrix](ci.md) runs the required numerical and OBS integration tests on all eight targets; neither establishes exhaustive mode coverage or a physical-device deadline guarantee.

## Optional Timeline tempo sync

In the standalone HyperDSP Time filter or an Effect Builder Echo/Ping-pong node, select
a Timeline note value under **Delay timing**. At 120 BPM a quarter note
is 500 ms, eighth is 250 ms, sixteenth is 125 ms, dotted eighth is 375 ms,
quarter triplet is 333.333 ms, and half is 1000 ms. Pausing Timeline does
not change the BPM. The manual Delay value is preserved as a fallback and
remains the base control when synchronization is off, the producer is
unavailable/stale, or the calculated delay would exceed two seconds.

Opted-in filters share a single lazy polling worker, resolving Timeline's
versioned snapshot through the loaded OBS module (wire header copied from Timeline commit 9afc77e9d980). The callback reads one
lock-free packed BPM/timestamp and updates the target delay only when necessary. Provider reads/discovery and worker ownership remain off
the audio path. Freshness uses the producer's original timestamp (100 ms
expiry), not time of receipt. No required Timeline dependency, hardware
clock, MIDI or sample-accurate phase-lock claim. Delay modulation still
adds its ordinary signed offset to the synchronized base. Graph nodes use the same discrete note values and preserve manual fallback. A macro mapped to delay_ms still controls the fallback; it does not override the live synchronized note length. The note selector itself is not a continuous macro target. Existing graphs without tempo_division retain their original behavior.

The numerical test checks all six note divisions and fallback, including
out-of-buffer durations and invalid BPM. In an isolated real OBS 32.2.0
session with both modules, 48 kHz impulse capture measured exactly 24,000
samples (quarter at 120 BPM), 12,000 (eighth at 120 BPM), 9,600 (eighth
at 150 BPM), and 480 (manual 10 ms after clock expiry and opt-out).
Recovery and unchanged saved manual value were also checked. See
tests/verify-timeline-tempo.sh (set HYPERDSP_TEST_GRAPH_TEMPO=1 for the Graph filter). Both paths passed the real OBS capture checks. This is actual processed audio, not physical
device timing or listening qualification.

## Delay changes: glide or crossfade

Standalone and graph Echo/Ping-pong expose three discrete choices:

- Automatic (0, default): crossfade base delay changes while a Timeline
  note division is selected, including clock loss/recovery. Manual edits
  use the previous 10 ms moving-tap glide.
- Tape-style glide (1): retain the moving-tap ramp even for musical tempo.
- Crossfade taps (2): crossfade base delay changes in either timing mode.

The crossfade reads two stationary fractional delays from the existing
ring, using complementary smoothstep weights over 10 ms. The blended
wet signal is also the input to the existing damping and feedback paths,
including adjacent-channel ping-pong. Complementary weights do not sum
above unity, preserving the feedback bound. No new delay buffer, heap
allocation, host call or lock in the audio path. A request received during
a fade replaces only the pending destination; the current heads finish
their fade before the latest request starts (up to 20 ms after a final
request). An already-started fade finishes before switching to glide.
Topology changes still clear the ring and any pending fade.

The base tap positions do not sweep during a crossfade. Deliberate
reactive delay offsets still move both heads, and two delayed copies can
briefly interfere, duplicate/skip material, or produce audible coloration;
this is not phase-coherent time stretching or a universal artifact-free
guarantee. Chorus, flanger and vibrato retain their moving-tap behavior.
Graph macros can control the base manual delay but not the discrete
retime_mode. Older graphs retain manual glide by default.

### Retime verification

The core regression compares aperiodic input against the exact expected
two-head waveform, including repeated changes during an active fade;
manual crossfade and automatic tempo crossfade both measured zero error.
It also covers legacy glide, signed high feedback, 44.1 kHz block
partition invariance and stereo ping-pong. Graph macro retiming passes
the same reference comparison; invalid discrete choices and bindings
are rejected. Actual libobs capture of 3,840 stereo frames through the
production filter had maximum absolute error 1.49e-8. The isolated OBS
Timeline/Graph fixture passed all eleven clock, delay and fallback checks.

An observational Linux core audit (tests/benchmark-retime.cpp) repeatedly
alternates 5/17 ms delay every 480 frames at 48 kHz, 2,000 blocks each.
The existing glibc allocation shim recorded no allocation or free calls
during either setting changes or processing. On the development machine,
mean stereo block time was 9.78 us for glide and 12.54 us for crossfade;
eight-channel means were 27.34 and 37.84 us. These are core-only wall-time
measurements, not whole-OBS callback deadlines or physical-device results.

Reproduce with the existing HYPERDSP_BUILD_BENCHMARKS glibc build:
```sh
c++ -std=c++20 -O2 -Isrc tests/benchmark-retime.cpp -ldl -o /tmp/hyperdsp-retime-audit
LD_PRELOAD="$PWD/build/hyperdsp-benchmark-allocations.so" /tmp/hyperdsp-retime-audit
```

## Retro pitch shifter

Time mode 6 (Retro pitch shifter), also available as an Effect Builder
node `native:hyperdsp_time_filter:6`, provides an independent time-domain
alternative to the spectral pitch processor. Inspired by the dual moving
delay approach discussed in torvalds/AudioNoise, implemented using our
existing FractionalDelay and complementary raised-cosine windows, without
importing its code. Pitch is adjustable from -24 to +24 semitones with
the existing 10 ms parameter ramp. Two 180-degree-separated heads sweep
an adjustable 10–120 ms delay span (default 40 ms) at a rate proportional to
1 - 2^(pitch/12). The weights sum to one; each head wraps at zero weight.
All channels share the same phase but keep separate audio history.
The new pitch_window_ms parameter is exposed in OBS and Effect Builder.
Window changes crossfade two independent head pairs sharing the existing
delay history for 10 ms (smoothstep weights). The in-flight head pair
is not retargeted; subsequent edits replace the pending target.
Shorter windows increase the spacing of modulation sidebands and reduce
the history required; longer windows narrow that spacing but retain more
history and may smear transients. Neither guarantees a stronger target
pitch for a given input. Existing scenes without this parameter retain
the original 40 ms behavior.
At zero shift the wet path is direct; the near-neutral region
crossfades towards it. Wet/dry mixes intentionally unaligned copies.
There is no constant compensation latency; the wet history varies
between one sample and the chosen window plus one sample. No new allocation, FFT or worker
in the processing path. This is a creative effect, not an accurate
musical transposer, formant-preserving pitch shifter or pitch correction.
Window cycling can cause amplitude/phase modulation, audible sidebands,
transient duplication, aliasing and pitch errors. Existing delay modes
and parameter IDs are unchanged.

Nine core tone tests (1200 Hz at 44.1/48/96 kHz and -12/0/+12
semitones) verify expected output frequency, exact neutral, partition
invariance and channel isolation. Actual libobs 1200 Hz to 2400 Hz
capture gave 0.4 amplitude, 19200 samples, stereo error 2.98e-8.
Graph live pitch edit matches the standalone core and rejects >24
semitones; library/CLI and Qt Effect Builder checks passed.
For perspective, off-grid 48 kHz probes gave dominant peaks 120/420 Hz
for 220 Hz down/up an octave (targets 110/440), 215/890 for 440
(targets 220/880), 497/1997 for 997 (targets 498.5/1994), 597/2322
for 1172 (targets 586/2344). The desired exact frequency can have
negligible energy. Use Spectral Pitch for more accurate transposition.
No listening or worst-case callback qualification claimed.

### Adjustable window verification (2026-12-03)

Default 40 ms output matches the previous checkpoint f10a022 byte for
byte in a 9,028,800-byte mixed stereo parity render with live pitch and
Color parameter changes at 44.1/48/96 kHz. Independent two-engine
crossfade reference tests for 40-to-80 ms changes at those three rates
matched exactly; rapid edits during a transition preserved partition
invariance and channel isolation. Graph patch and parameter-range
checks passed. Actual OBS capture of 440 Hz with +12 semitones gave
RMS 0.209331 at 20 ms and 0.282843 at 100 ms with stereo coherence.
This demonstrates a real audible transfer difference, not improved
pitch accuracy. All 75 Linux CTest tests passed.

## Beat repeat / stutter (mode 7)

Inspired by Soundpipe's trigger-based repeater; implemented independently
using the existing prepared FractionalDelay buffer. Raise Repeat trigger
from 0 to 1 to capture the next slice, then play that slice an additional
1–16 times while the incoming audio is replaced on the wet branch. Holding
the trigger does not retrigger. Lower to 0 to rearm; a new rising edge
interrupts any active repeat and captures a new slice. Length (manual or
Timeline note), delay modulation, repeat count and edge blend are latched
at the trigger. The optional edge blend fades toward the current input at
each boundary (0 ms for exact hard repeats). This is not a tempo-grid
quantized trigger; missing/stale Timeline uses manual delay. Graph mode
7 exposes repeat_trigger as a macro-bindable numeric control (threshold
0.5), plus repeat_count, repeat_fade_ms, delay, and gain/mix. No allocations
or file operations on the audio path. No upstream Soundpipe code copied.
