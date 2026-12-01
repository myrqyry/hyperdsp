# Native time effects

The reusable FractionalDelay in src/framework/dsp/time_effect.hpp prepares a channel-major circular buffer sized to two seconds plus two samples per channel, using linear interpolation between neighboring taps. TimeEffect owns that buffer and the shared modulation matrix, mixer, parameter ramps and linked oscillator clock. At stereo 48 kHz the delay buffer occupies 768,016 bytes; storage scales with channels and sample rate and is allocated on reset/control path only. Feedback is bounded to +/-0.95 and internal delay writes to +/-128 to prevent unbounded invalid signals; this is not an output safety limiter. Feedback damping is a one-pole smoothing coefficient (0 bypass, 0.99 maximum), not a sample-rate-independent cutoff. Negative feedback alternates polarity. Feedback routing crosses adjacent channel pairs in ping-pong mode, not all channels indiscriminately.

Echo uses a fixed fractional tap, chorus averages two moving taps in quadrature, flanger uses one moving tap plus feedback, vibrato uses one moving tap without feedback. Chorus has no feedback. Delay center/oscillator excursion are constrained to the mode-specific short-delay limit. Stereo spread offsets adjacent channel oscillators by up to half a cycle. Pure vibrato requires full wet. Wet/dry intentionally mixes delayed and undelayed samples; there is no dry alignment for creative delay effects. Mode changes logically clear history in constant time (without zeroing the backing buffer); continuous parameters ramp over 10 ms. Time changes can pitch-shift, and switching modes is not crossfaded. No crossfaded retiming or dedicated sample-aligned sidechain.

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
lock-free packed BPM/timestamp and updates the existing delay ramp only
when necessary. Provider reads/discovery and worker ownership remain off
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
