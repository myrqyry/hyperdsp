# Native color and degradation

The reusable Color engine implements tanh, bounded cubic soft clipping, hard clipping, triangle folding and damped folding, plus signed uniform bit quantization and integer sample hold. Drive is applied to the wet branch. Quantization is signed two's-complement-like with 2^bits possible levels, including -1 and excluding +1; no dither. Sample hold is intentional non-bandlimited degradation.

Oversampling is optional and uses one polyphase interpolation FIR and one decimation FIR, with Blackman-windowed sinc coefficients, cutoff 0.45 cycles/base-rate sample, 12 base-sample group delay each and normalized DC gain. At factors 2 and 4, the combined group delay is 24 base-rate samples (0.5 ms at 48 kHz); the dry branch is delayed equally. The 1× and crusher modes have zero added algorithmic delay. No scene-wide latency reporting/compensation or topology crossfade. Audio callback uses fixed-size storage; no per-block allocation. The host prepares format-dependent engine storage and subscriptions on the control path, and adopts latest settings at audio block boundaries without a processing mutex. Same-format continuous edits retain FIR history and dry alignment. Explicit topology changes still reset the filter. Oversampling is not alias-free. The 4× workload is covered by [Linux callback profiling](realtime-profiling.md); physical-device and worst-case performance are not qualified.

Measured 18 kHz aliased component of a 10 kHz sine, hard clip, drive +18 dB, 48 kHz base rate:

| Factor | Alias amplitude |
|---|---:|
| 1× | 0.402369 |
| 2× | 0.00730733 |
| 4× | 0.0123309 |

This is one spectral bin under one specific stimulus, not broadband alias energy or a universal ranking of factors. Tests also check wet-path 24-sample delay and low-frequency gain, dry alignment, block partition independence, channel isolation at 44.1/48/96 kHz, exact signed 2-bit levels, sample hold, static transfer curves, finite output, bypass and external modulation. Real libobs capture checks hard clipping, 4× mode, dry alignment by RMS, crusher behavior, bypass and Sound category drive using its contract fixture. No live model or GUI smoke test.

All four modulation routes are available via the reusable OBS route helper. Destination amounts are signed, summed, bounded and interpreted in parameter units; bit depth and hold are quantized. Input/output trim and wet/dry gain retain existing semantics.

## Damped wavefolding

Color mode 6 (Damped wavefolding), also available as graph node
`native:hyperdsp_color_filter:6`, is an independently implemented
pedal-style nonlinear transfer curve inspired by the damped-reflection
idea in AudioNoise. Unlike the unchanged triangle folder, a peak
outside [-1,1] reflects across the nearest boundary at half slope.
If the reflection still exceeds the opposite boundary, repeat.
Examples at positive driven input 1, 1.5, 3, 5, 7, 9 yield 1,
0.75, 0, -1, -0.5, 0, respectively; negative input is odd-symmetric.
Drive and mix remain adjustable. The reflection slope is fixed at
0.5; there is no separate damping or threshold control.
The finite float32 loop is bounded to 128 reflections, with ordinary
full-scale inputs at maximum drive requiring far fewer. Nonfinite
inputs are handled by the existing shape guard. The same existing
2x/4x oversampling and 24-sample dry alignment are supported;
1x adds no latency. No allocation, new per-channel state, original
AudioNoise source import, or changes to saved mode IDs.
Nonlinear processing still creates harmonics and aliasing, and the
oversampling FIR may overshoot; this is not a safety limiter.

Verification: static curve and extreme/nonfinite input tests,
partition independence and channel isolation at 1x/2x/4x, graph
output matching the standalone engine with 24-sample oversampling
latency, and real libobs capture of a stereo 1 kHz tone driven
+20 dB: RMS 0.486608 and 0.724826, matching the independent
piecewise reference in both channels. All ten focused regression
tests passed, including Retro Pitch, library/CLI and Effect Builder.
No listening or physical-device deadline qualification.
