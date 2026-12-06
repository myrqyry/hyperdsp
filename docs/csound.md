# Trusted local Csound / Cabbage DSP

Enable `HYPERDSP_BUILD_CSOUND=ON` with a matching Csound 6 SDK and shared library (`CSOUND_INCLUDE_DIR`, `CSOUND_LIBRARY`); tested with 6.18.1 double-precision runtime. This is not the Csound 7 API.

Add **HyperDSP Csound / Cabbage (trusted DSP)** and explicitly allow reviewed local scripts. Select a complete .csd effect. It must specify the OBS sample rate, matching input/output channels, positive finite 0dbfs and ksmps 1–256. Host buffering adds exactly ksmps samples while running; the filter does not compensate other sources. Use standard Csound opcodes, a long-running score, and host audio buffers. A completed/failed performance falls back to dry audio; reload to restart.

Optional Cabbage 3 JSON sections are removed before Csound compilation. Horizontal, vertical, rotary and number slider metadata (widgets/channels/id/range) becomes native OBS controls; hinted standard Csound input control channels are also discovered. Use chnget for these controls. Cabbage 2 widget syntax, Cabbage-specific opcodes, MIDI, instruments with no audio input, full Cabbage UI rendering and widget events are not supported. No Cabbage code is bundled.

Compilation, metadata parsing and instance replacement occur off the audio callback. Invalid replacements retain the working instance. CsOptions is replaced with host-oriented -n -d. This does not sandbox Csound: only load trusted code; custom opcodes, file access and script cost remain under the script author's control. Do not assume arbitrary scripts meet real-time deadlines. No file watcher, control-state migration between changed scripts or graph node integration yet.

Tests: verify-csound (real interpreter, 32-sample latency, split callbacks, metadata and rejection) and verify-csound-obs (actual libobs source/filter capture, parameter updates, rejection and trust-disabled bypass).
