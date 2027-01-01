# Cross-source sidechain modulation

Sidechain audio peak is an optional modulation source (saved source ID 11).
It is available in the shared four-route properties of Dynamics, Color,
Time, Space, Spectral and Formant, and in the graph Effect Builder's
Modulation tab. The standalone legacy Native Filter and LADSPA property
adapters have separate route schemas and do not yet expose this source.
Other effects can be controlled through graph macros.

## Understand the connection before applying it

The six shared-route standalone filters display a sidechain connection
summary in their native OBS properties: controlling source name → affected
parameter, followed by whether louder audio increases or decreases that
parameter. The summary follows the selected UUID, destination and signed
amount; zero amount is explicitly marked as no change.

In the Effect Builder, use **+ Sidechain** to create a draft route to an
existing exposed control (one of four route slots, initial amount -0.5).
Select the controlling audio source and the macro to change. The route
list and connection panel show the actual source and macro names, plus
the selected destination graph. The parameter list below the settings
shows each bound effect and parameter, its quiet-to-loud values at the
draft macro default, and the actual direction after endpoint reversal
and range clamping. The illustration considers only that route: it is
not a live reading, and other routes, manual values and smoothing can
affect the actual result. Apply remains explicit. Renaming a source and
refreshing inputs updates the displayed name while retaining its UUID;
a removed source is marked unavailable, not silently substituted.

**Lower volume when…** in the Builder Modulation tab is the no-macro
entry point. Select the receiving HyperDSP Graph filter at the top of
the Builder, click the action, and select the controlling audio.
The action appends a gain node to the current output, creates a new
unique exposed control (default 1, endpoints -12 to 0 dB), and creates
a sidechain route (amount -1, attack 20 ms, release 350 ms). The existing
draft, node positions, controls and routes are retained; normal graph
capacity limits apply. No live change until Apply.

The gain reduction range (0–24 dB) is directly editable when a route
targets a single gain binding with endpoints [-24,0] to 0 dB. The range
edits the actual macro endpoint, not a second settings store. Source,
destination, signed amount, attack and release remain available, and
the Controls tab exposes the generated binding endpoints and manual
base value. No restricted beginner mode. At default settings a peak of
0.5 gives -6 dB and a peak of 1 gives -12 dB; quiet returns to 0 dB.
This is proportional peak modulation, not threshold-based speech
detection. Weak microphones may yield modest reduction.

The receiving filter must already exist; this shortcut does not create
or overwrite a live OBS filter. Input sensitivity, threshold-based
ducking, a live input meter and per-route measured contribution,
and visual modulation cables to individual graph nodes remain follow-up
opportunities.

## External detector input

**HyperDSP Dynamics** and **HyperDSP Dynamic EQ** offer a separate
**Sidechain audio source** control in their standalone OBS properties.
Add the effect to the source whose sound should change, then select
the OBS audio input whose signal should drive the detector. For example,
on a music source choose Compressor in Dynamics and select your mic as
the detector. Only the music is processed; the mic is not mixed into it.

The detector reads audio samples rather than a single peak for the
block through a lock-free audio-rate sidechain ring buffer bus in
`external_inputs.cpp` wired into `Dynamics` and `DynamicEq`. Samples
carry their OBS timestamps and are aligned to the main block's
timestamp frame by frame; samples ahead of the block are held for the
next block. When OBS delivers the sidechain capture after the main
filter for the same interval, the most recent samples inside a 100 ms
stale window drive the detector instead, so it runs one delivery
interval late rather than not at all. A present but silent or muted
sidechain is a real detector signal (a gate closes). Frames with no
sidechain data at all — empty selector, absent or removed source,
underrun, or stale/overflow discard — fall back to the main input
detector for those frames. Graph nodes do not expose this source
selector. Their **Sidechain audio peak** modulation routes remain
separate.

## Example: voice-controlled ducking with peak modulation

1. Add HyperDSP Dynamics to the music source. Select Compressor; set its
   threshold to 0 dB so ordinary sub-unity music is uncompressed.
2. Set a route's Source to Sidechain audio peak, select the microphone
   from Sidechain source, choose Output amplitude, and set Amount to -1.
3. A linked source peak of 0.5 multiplies output amplitude by 0.5
   (approximately -6 dB); silence restores the configured base output.
   Adjust amount to taste.

This is peak-driven gain modulation, not a threshold/ratio sidechain
compressor with an independent audio-rate detector. A graph can instead
map a normalized macro to gain in dB or to multiple compatible continuous
parameters. Use a negative route on a macro whose high endpoint is the
unattenuated setting, or a positive route with reversed gain endpoints.

Graph schema 1 appends source ID 11 without renumbering existing sources.
The route's channel is the saved OBS source UUID, not its display name
or a Sound/Sight parent/filter pair. Example route (the control must
already exist):

```json
{"control":"duck","source":11,"amount":1,"channel":"<OBS source UUID>"}
```

Discovery lists public audio input sources; missing saved IDs remain
visible. Renaming a source preserves the route. The source must already
be delivering audio; HyperDSP does not start or activate capture. Draft
preview/audition uses zero for external routes. A graph needs explicit
Apply before its route can affect live audio.

## Timing and ownership

The external polling worker attaches and detaches OBS source capture
callbacks off the receiving DSP path. It uses a weak source handle
rather than retaining a permanent strong reference. Callback state stays
alive until OBS synchronizes callback removal or emits source destruction
after quiescing its capture list. Explicit removal invalidates the
snapshot through a source signal. The worker retries missing UUIDs;
subscriptions do not own scenes or source lifetimes.

The producer callback reads the post-filter planar audio, before the
source volume/fader, respects the host's muted flag and computes the
maximum absolute finite sample across channels. It accepts up to 8192
frames, clamps the peak to [0,1] and publishes the value plus monotonic
arrival time in one lock-free atomic. Muted, invalid, empty or oversized
packets contribute zero. No PCM is retained. The receiver reads the
latest peak at the host packet boundary; after 150 ms without a new
packet it uses zero. For source 11, the configurable attack (1–200 ms)
and release (10–2000 ms) are linear ramp durations toward higher and
lower peak targets respectively. Unchanged targets do not restart a
ramp. Default timing is 10/100 ms; the ducking shortcut chooses 20/350
ms. Other external sources retain the fixed 10 ms ramp. Amount edits
still use 10 ms smoothing; graph's 64-sample control quantum and
downstream parameter smoothing also apply. Stopped packets may first
incur up to 150 ms of expiry delay, so release is not a guarantee of
total end-to-end recovery time. No new processing mutex, allocation,
source lookup or call to the producer is made in the receiving audio
callback. OBS itself holds its host audio/capture locks during callback
delivery; this is not a claim that libobs is lock-free.

Attachment and removal reconciliation run with the existing nominal
100 ms worker; a delayed Sound/Sight procedure can delay attachment,
but an already attached sidechain publishes directly from capture, not
through the worker. There is no sample-aligned buffering, lookahead,
threshold/sensitivity mapping, frequency-selective detection, multichannel
sidechain routing, scene-mix capture or feedback-cycle prevention. Avoid
mutual/self-modulation unless deliberately experimenting with bounded
control feedback. Routes targeting the same source UUID share one capture subscription and peak snapshot, including routes in different HyperDSP filters. Removing one route does not disconnect the remaining subscribers; the worker detaches the capture callback after the final subscriber is released. Different source UUIDs retain separate taps. Identical external Sound/Sight queries also share a subscription; different classifier categories remain independent. Sidechain-specific allocation/timing benchmarks remain follow-up work.

## Verification

Actual libobs Dynamics capture uses separate sources and an opposite-phase
stereo producer with a larger right-channel peak. Red against the old
module: active RMS 0.282843, picker absent. Green: active 0.141419, muted
0.282843, resumed 0.141419, stopped 0.282843, restarted 0.141419,
removed/destroyed 0.282843, UUID picker present.

Actual libobs graph with two macro-controlled gain stages and a separate
producer thread: active RMS 0.0538946 (expected 0.0538946), fallback
0.0178462 after releasing the producer without explicit removal; weak
handle expires. The pre-change graph rejected source 11 and stayed at
the manual value. Core graph validates source 11 with a channel,
rejects missing channels and unknown source 12, and verifies numeric
mapping. Qt Builder test verifies the new source picker, draft binding,
real graph Apply and missing saved UUID preservation. The pre-change
widget regression failed. These tests use synthetic audio routed through
real libobs, not physical devices or proof of native-platform performance.

The external-sharing regression exercises the actual libobs capture path with three routes on one synthetic microphone, verifies subscription identity, identical peak values, releasing one route, renaming/removing the original, and final subscription expiration. This establishes shared processing, not a measured CPU improvement or physical-device qualification.

Legacy Native Filter and LADSPA now expose the same source IDs 11–20 through their existing route settings. The sidechain selector and flow summary use the shared source picker, and the existing external-input subscription and per-sample attack/release ramp. Actual OBS fixtures verified both adapters with a live synthetic controlling source and zero fallback after its removal.
