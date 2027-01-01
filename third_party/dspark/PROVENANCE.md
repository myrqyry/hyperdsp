Upstream: https://github.com/CristianMoresi/DSPark
Release: v1.9.0
Commit: 14a44cff6f58904ab3ad5967ea471c73f590bb3a
TimeStretch, OfflineTransientAnalyzer, OfflineTempoAnalyzer and LoopFinder headers and transitive quoted-include closure only, with one local guard in Core/AudioBuffer.h so copyFrom never calls memmove on null channel pointers with zero length (UB). MIT license in LICENSE. No plugin adapters, examples or binaries.
