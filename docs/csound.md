# Trusted local Csound / Cabbage DSP

The source is part of the standard HyperDSP build. Install the Csound 6
double-precision runtime separately; tested with 6.18.1. This is not
the Csound 7 API. See [Runtime setup](runtime-setup.md).

Add **HyperDSP Csound / Cabbage (trusted DSP)** and explicitly allow reviewed local scripts. Select a complete .csd effect. It must specify the OBS sample rate, matching input/output channels, positive finite 0dbfs and ksmps 1–256. Host buffering adds exactly ksmps samples while running; the filter does not compensate other sources. Use standard Csound opcodes, a long-running score, and host audio buffers. A completed/failed performance falls back to dry audio; reload to restart.

Optional Cabbage 3 JSON sections are removed before Csound compilation. Horizontal, vertical, rotary and number slider metadata (widgets/channels/id/range) becomes native OBS controls; hinted standard Csound input control channels are also discovered. Use chnget for these controls. Initial values are immediate; live continuous control edits ramp over
10 ms on the host sample clock. Each native ksmps block holds the value
latched at its input boundary, including across split host callbacks.
The ramp reaches the requested value at the next applicable native
boundary and is heard through the existing ksmps delay. Integer-hinted
channels and integral-grid sliders retain immediate updates at the
existing performance boundary. No additional buffering or change to
ksmps is introduced. Fine slider increments are treated as UI precision,
not discrete modes. Cabbage 2 widget syntax, Cabbage-specific opcodes, MIDI, instruments with no audio input, full Cabbage UI rendering and widget events are not supported. No Cabbage code is bundled.

Compilation, metadata parsing and instance replacement occur off the audio callback. Invalid replacements retain the working instance. Control-metadata or error-status changes request a deferred refresh through the [property notification worker](effect-graph.md#property-refresh-lifecycle). CsOptions is replaced with host-oriented -n -d. This does not sandbox Csound: only load trusted code; custom opcodes, file access and script cost remain under the script author's control. Do not assume arbitrary scripts meet real-time deadlines. No file watcher, control-state migration between changed scripts or graph node integration yet.

Tests: verify-csound (real interpreter, 32-sample latency, split callbacks, metadata and rejection) and verify-csound-obs (actual libobs source/filter capture, parameter updates, rejection and trust-disabled bypass).
