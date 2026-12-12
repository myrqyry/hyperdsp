# HyperDSP Pedals

Add **HyperDSP Pedals** to any audio source or select a pedal in the
Effect Builder. These are the actual AUDIO_DSP C++ kernels, from
revision 140ab06b36baf0ea354776583f719fca78af5331 (MIT).
See third_party/cvdsp/PROVENANCE.md for the selected headers and adaptations.
No external host, VST plugin, model, or downloaded runtime is required.

| Mode | Processing | Amount | Tone / resonance |
|---|---|---|---|
| 1 | Classic overdrive | Drive | Tone |
| 2 | Vintage hard distortion | Distortion | Tone |
| 3 | Vintage fuzz | Fuzz | Tone |
| 4 | Chainsaw metal | Drive | Fizz-cut frequency |
| 5 | Sustainer | Sustain | Not used |
| 6 | Pedal phaser | Depth | Feedback |
| 7 | Manual wah | Drive | Maximum resonance |
| 8 | Performance wah | Drive and expression sensitivity | Maximum resonance |

All have native input/output trims (-24 to +24 dB) and wet/dry.
The phaser exposes rate, manual wah exposes position, Performance
Wah uses position as its idle setting plus a local expression tempo.
The latter uses the upstream deterministic transient/envelope/rhythmic
state machine, analyzing exactly 64 input samples at a time independent
of host block boundaries. It is not a neural model or beat tracker;
its local tempo is user-set, not Timeline-synchronized. Each channel
has independent processing and analysis state.

In the graph the IDs are native:hyperdsp_pedal_filter:1 through :8.
Parameters share the standalone schema, and can be bound to normal
graph macros/routes. Mode-irrelevant parameters are accepted but do
not affect audio; the standalone panel hides them.

Example:
```json
{"schema":1,"nodes":[{"effect":"native:hyperdsp_pedal_filter:1","params":{"amount":0.4,"tone":0.6,"output_db":-9},"inputs":[{"source":-1,"weight":1}]},{"effect":"native:hyperdsp_pedal_filter:8","params":{"amount":0.5,"bpm":120},"inputs":[{"source":0,"weight":1}]}],"output":1}
```

This first integration runs at the native sample rate, not upstream
2x/4x/8x oversampling. The upstream nonlinear stage preparation was
adapted from hardcoded 8x to actual native rate. No fixed buffering
latency; frequency-dependent filter phase remains. Native-rate
nonlinear processing can alias. High gain may exceed full scale;
use the output trim or a limiter if needed. The fuzz default bias is
zero to prevent a DC startup transient on an otherwise silent channel.
The other models retain their upstream internal defaults except the
exposed parameter mappings and fixed full-wet internal mix.

Audio state is prepared before publication via the existing realtime
handoff; parameter edits use the audio-owned instance. Mode changes
reset pedal state and initialize the new mode at the requested settings.
Within a mode, wet/dry and input/output gain ramp over 10 ms using a
shared sample clock across channels. Continuous drive/amount, tone,
phaser rate, expression and local BPM also use 10 ms target ramps;
coefficient/control setters are applied on fixed 16-sample boundaries
during the transition, and at the exact final target. Identical updates
do not restart the ramps. Performance Wah still uses its local clock,
not Timeline synchronization. Full upstream advanced
controls, oversampling, amp/cabinet models, arbitrary external expression
routing and VST3 hosting are outside this slice.

## Qualification

Linux: initial graph fixture rejected all eight unregistered effect IDs;
after implementation it caught a nonzero silent-channel fuzz transient.
Zero default bias corrected that issue. All eight graph nodes then
passed exact partition invariance and channel independence. Real OBS
capture passed all eight modes, manual expression position changes
(RMS 0.198476 vs 0.384111), and dry mix (0.282843/0.113137).
The 85-case suite passed 84 cases initially; the stale CLI catalog count
was updated from 48 to 56 (54 native plus two fixture LADSPA entries),
and its focused rerun passed. The additional registered pedal-core
fixture passed all 40 rate/mode pairs from 8 to 192 kHz, silence on the
unused channel, exact dry output and a distinct manual/performance wah
response. The same fixture passed ASan/UBSan. Thus all 86 registered
cases have passing evidence across the full and focused runs, not one
single final 86-case invocation. Staged license and provenance match
the source. No physical listening, callback CPU qualification,
cross-platform run, or desktop install performed.
