# HyperDSP Convolution

Add **HyperDSP Convolution** as an OBS audio filter. Choose a local WAV
impulse response, set wet/dry and output gain. A mono IR is applied to
each channel independently; a matching multichannel IR maps by channel,
without cross-channel mixing in the default mode. True stereo is available
for stereo OBS streams using four-channel IRs in explicit order:
L→L, L→R, R→L, R→R. Empty path bypasses. PCM16/24/32 and IEEE
float32 RIFF WAV are supported at 8–192 kHz, including WAVE_FORMAT_EXTENSIBLE
with standard PCM/float subformat GUID and matching valid/container bits.
Channel masks do not reorder the explicit matrix routes. Maximum IR duration is four
seconds and file size 32 MiB. Offline libsamplerate best-quality sinc
conversion matches the OBS rate; coefficient amplitude is scaled by the
inverse rate ratio (finite boundary truncation may affect gain). Optional
peak normalization scales every channel by the same factor; it is not a
loudness measurement. Wet-only pre-delay adds 0–200 ms (rounded to the
nearest sample); changing it or matrix mode rebuilds the processor.
The status line reports accepted IR channels, converted sample count, rate
and coefficient peak; rejected changes display a warning and last accepted
response. Status changes request a deferred property refresh through
the shared [property notification worker](effect-graph.md#property-refresh-lifecycle).
Graph nodes and waveform preview are outside this filter interface.

Pinned MIT FFTConvolver uses 128/1024-sample partitions with its built-in
Ooura FFT. It accepts variable callback sizes. The default two-stage
implementation computes the tail synchronously, staggering each independent
path’s partition boundaries via silent prehistory; no worker waits, file
access, or heap allocation are intended on the callback. IR preparation
and retirement use the existing latest-wins ownership exchange; mix/gain
updates retain the same engine and history. Failed file changes retain
the last accepted packet; a format mismatch bypasses. IR replacement and clearing the path use an adjustable sample-clocked
linear crossfade (0–1000 ms; default 50 ms). The old response runs in
parallel only during the transition; its remaining tail is faded, not
retained indefinitely. The new response begins with empty history. A
second structural edit during a pending transition is rejected; retry
after completion or select zero for immediate replacement. The old
engine is reclaimed by the existing non-audio release worker. Use Reload impulse response to reread an edited file at the same path. Invalid paths log a warning. Wet/dry and output gain
are sample-smoothed over 10 ms on the existing engine, with one shared
clock for all channels. A freshly prepared engine starts at the initial
requested values; later numeric changes do not reset its IR history.
The settled path retains its original channel-outer processing. This is a linear filter,
not a limiter. Do not infer real-time deadline safety for all IR lengths
from numerical tests. See [the measured convolution timing matrix](realtime-profiling.md#convolution-partition-scheduling--2026-12-05).

Verification: core compares a 4097-tap IR against direct convolution,
including arbitrary partitions and stereo isolation. WAV fixtures verify
channel mapping, malformed rejection, normalization, resampled delay and
coefficient gain. Real libobs capture checks wet gain, missing-file retention,
dry mix, empty-path bypass, peak normalization, same-path reload and true
stereo cross-channel routing. Additional core tests cover exact pre-delay,
null input planes and extensible WAV GUID validation. Real OBS tests also
verify a 2400-sample fade to dry, overlapping-edit rejection, visible
status and retry after completion.
