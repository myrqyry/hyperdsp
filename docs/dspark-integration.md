# DSPark integration

Pinned upstream: https://github.com/CristianMoresi/DSPark/tree/v1.9.0
Commit 14a44cff6f58904ab3ad5967ea471c73f590bb3a (MIT).
Only the TimeStretch transitive local include closure is bundled at
third_party/dspark. The source and license were byte-compared with the
pinned checkout; native plugin wrappers, application and other effects
are not bundled. No build-time fetch or external runtime.

## Implemented

Sound Pad exposes 50–200% prepared duration per slot, independently
of pitch, with 100% preserving the existing playback path. The existing
trim is applied before stretching. Automatic slicing still reports
source-relative cuts. The original WAV remains unchanged. Equal
path/trim/duration variants share retained PCM; a distinct processed
variant consumes its own portion of the 64 MiB budget. At most 10 s
of input and 20 s of result per slot. Temporary preparation buffers
are not included in the retained PCM limit.

DSPark uses a separate C++ translation unit to avoid native intrinsic
definitions colliding with OBS's SIMDe compatibility layer. The normal
compiler target and upstream code are unchanged. Preparation is on the
existing Sound Pad worker; changing stretch settings reloads the
sample set and stops voices/queued hits. No real-time streaming warp,
automatic Timeline tempo matching, or new latency in the playback loop.
The 100% path never constructs a DSPark processor.

## Qualification

- RED actual libobs source test: ignored duration, 220 cycles instead
  of approximately 330 for a 440 Hz half-second trimmed tone at 150%.
- GREEN actual libobs source: 331 cycles and 32757 samples above the
  fixture's audible threshold; 50% and 100% paths also pass. Existing
  bank/MIDI/quantization/gate/choke/slicing/shared-budget checks pass.
- Independent stereo 440/660 Hz core check: 12000/36000/48000 exact
  output samples for 50/150/200% of a 24000-frame region, estimated
  pitches within 3 Hz of the originals; exact unity, immutable input
  and rejection of invalid budget/range/channel geometry.
- Native isolated OBS dock 27/27, including duration edit confirm and
  cancellation, existing slice playback, and SVG appearance. No
  reported host memory leaks. The live catalog network path was not
  exercised in this run.
- Staged Linux install contains byte-identical MIT notice/provenance;
  native package inventory updated. No installed live module or push.
  No native Windows/macOS, listening, or worst-case CPU/memory claim.
- Evidence on Windows SSD: loam-experiments/dspark-20261213.

## Next increments

1. Sample analysis on a bounded preparation path: evaluate DSPark
   OfflineTransientAnalyzer on representative percussion vs the current
   envelope detector, keep the existing algorithm until evidence supports
   a replacement. Preserve original-file trim coordinates and expose
   sensitivity/markers rather than silently remap user pads.
2. Tempo and loop analysis (BeatTracker, DownbeatEstimator, LoopFinder):
   provide preview/confidence and explicit acceptance; worker-only.
   Offer original BPM / target BPM controls that derive a duration ratio.
   Use existing Timeline transport; no competing clock.
3. Separate pitch control, then Composer clip warp and independent
   clip launch/follow actions. Keep original sources and local processing.
4. Assess other DSPark effects and instruments against HyperDSP's existing
   implementations. Adopt individual modules only where they add capability
   or improve measured quality; account for actual latency and host
   threading contracts. Analog, spectral and analysis paths are not yet
   integrated. No commitment to replace existing filters wholesale.
