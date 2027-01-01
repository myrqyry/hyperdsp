Upstream: https://github.com/HiFi-LoFi/FFTConvolver
Commit: f2cdeb04c42141d2caec19ca4f137398b2a76b85 (non-uniform).
C++ sources and headers with whitespace/line ending normalization, plus a local guard in Utilities.h so empty buffers never call memset/memcpy on a null pointer with zero length (UB); MIT license in COPYING.txt.
Default bundled Ooura transform, no external FFT or SSE requirement.
