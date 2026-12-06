# HyperDSP Convolution

Add **HyperDSP Convolution** as an OBS audio filter. Choose a local WAV
impulse response, set wet/dry and output gain. A mono IR is applied to
each channel independently; a matching multichannel IR maps by channel,
without cross-channel mixing. Empty path bypasses. PCM16/24/32 and IEEE
float32 RIFF WAV are supported, at the current OBS sample rate, 8–192 kHz.
Maximum IR duration is four seconds and file size 32 MiB. Resample longer
or differently rated files externally; no automatic normalization,
predelay, true-stereo matrix, graph node or IR preview is provided yet.

Pinned MIT FFTConvolver uses 128/1024-sample partitions with its built-in
Ooura FFT. It accepts variable callback sizes. The default two-stage
implementation computes the tail synchronously; no worker waits, file
access, or heap allocation are intended on the callback. IR preparation
and retirement use the existing latest-wins ownership exchange; mix/gain
updates retain the same engine and history. Failed file changes retain
the last accepted packet; a format mismatch bypasses. IR replacement
resets the tail and does not crossfade. To reload an edited file, clear
the path and reselect it. Invalid paths log a warning. Wet/dry and gain
are block-boundary changes, not sample-smoothed. This is a linear filter,
not a limiter. Do not infer real-time deadline safety for all IR lengths
from numerical tests.

Verification: core compares a 4097-tap IR against direct convolution,
including arbitrary partitions and stereo isolation. WAV fixtures verify
channel mapping and malformed/rate rejection. Real libobs capture checks
wet gain, missing-file retention, dry mix and empty-path bypass.
