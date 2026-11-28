# Retro Speech — proposed native OBS audio source

Status: requested, not yet implemented in HyperDSP. Builds on the existing
Voice Synth Lab project rather than starting another speech engine.

## User experience

Add Retro Speech as an audio source, enter text, select a historical engine,
adjust its voice parameters, and speak or replay. Expose every supported
engine control in native theme-aware properties; provide useful defaults
without hiding advanced settings. Prefer explicit Speak/Stop/Replay and
optional repeat behavior rather than speaking on every property edit.
The resulting audio can use ordinary OBS routing, HyperDSP filters,
sidechains and graph effects. Timeline-triggered announcements and text
inputs are follow-up integration opportunities.

For SAM, expose text/phonetic mode, pitch, speed, mouth, throat and singing
mode. Distinguish historically faithful rendering from optional creative
processing. Clearly display backend availability and render failures.

## Existing engine foundation

Voice Synth Lab contains an original Rust phoneme synthesizer and separate
working SAM C-port, Klatt and VOSIM reference adapters. Its original
procedural engine is not a recreation of any particular historical voice.
SAM already accepts arbitrary supported text; the existing Klatt reference
requires numerical frames, and VOSIM currently produces musical vocal
tones rather than intelligible text-to-speech. Historical IBM 704 and
specific Dandy 704 preset fidelity are distinct unfinished research targets.

The local SAM native experiment preserves the tested reference PCM for
HELLO THERE (16,187 samples at 22,050 Hz, byte-identical to the reference).
A sanitizer audit reproduced an output-buffer overflow in the old port;
the bounded experimental bridge rejects oversized renders, and 56
sanitizer cases passed (50 rendered, six rejected). This is not exhaustive
parser, concurrency or production safety qualification. The experiment
and historical references remain separately held, not bundled here.

## Native integration milestones

1. Qualify a versioned native rendering boundary with bounded input/output,
   deterministic state reset, cancellation and failure handling. Retain
   the original reference and add adversarial parser and lifetime tests.
   Missing engines fail clearly without a generic substitute.
2. Add an OBS audio input source with explicit playback, off-callback
   synthesis, bounded phrase buffers, sample-rate conversion and paced
   timestamped audio output. No network, Python service or subprocess
   requirement for the native path. No synthesis on the host audio callback.
3. Verify actual libobs capture, timing, stop/replay, source deletion,
   concurrent sources, missing backend behavior and existing filter routing.
   Verify the native UI under host themes, including Colorway geometry.
4. Extend independently qualified engines, editable phoneme timing and
   musical controls as their rendering contracts mature. Consider Votrax,
   Klatt speech and IBM 704 research without promising exact commercial
   preset parity.

Keep historical code, ROMs and voice-bank redistribution decisions
separate from local fidelity research. Never silently replace a missing
historical engine with a vaguely robotic voice. No third-party reference
source, binary or commercial voice asset is included by this proposal.
