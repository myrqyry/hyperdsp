# DSPark integration

Pinned upstream: https://github.com/CristianMoresi/DSPark/tree/v1.9.0
Commit 14a44cff6f58904ab3ad5967ea471c73f590bb3a (MIT).
Only the TimeStretch, OfflineTransientAnalyzer, OfflineTempoAnalyzer and LoopFinder transitive local include closures are bundled at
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

## Spectral slicing checkpoint

The original envelope slicer remains available. The alternative
spectral slicer uses DSPark's stereo-linked attacks, cached by path
during sample preparation. Three normalized-strength filters, source-
relative preview markers, then existing range confirmation; no
automatic reassignment or file edits. Bounded analysis (32 MiB charged
job memory, 10 s input), 16 retained cuts, 50 ms spacing. Six additional
verbatim upstream code files. No changes to the playback loop.

Synthetic 3 s comparison at 48 kHz: five decaying percussion attacks
over a continuous 110 Hz bass tone. The envelope detector reported
only the initial entry, while DSPark detected the initial entry plus
all five attacks at 0.25, 0.75, 1.25, 1.75 and 2.25 s.
Upstream standalone analysis measured roughly 12–15 ms on this host,
not a worst-case estimate. Actual libobs anti-phase stereo fixture
passed all three sensitivity presets and invalid-index rejection.
Core adapter 9/9 checks (including polarity, silence, sustained tone
and invalid input); stretch/source focused CTest 2/2.
The module with the new preview builds, but native interaction tests
were blocked by the device's Desktop Commander command checker, which
also refused review. No native preview/confirmation qualification,
no live installation or publication. Evidence Windows SSD:
loam-experiments/dspark-analysis-20261213.

## Tempo analysis and matching checkpoint

The existing worker computes attack and tempo analysis together, using
shared spectral features for WAVs of at least two seconds. The two
analysis stages share a 32 MiB charged job budget. Only compact cut
lists and the accepted tempo report are retained, cached by path for
each preparation pass. Five additional byte-identical upstream files.
Uncertain candidates are rejected, even if they have a high numerical
confidence score: require tracked reason, score >= 0.5, >= 3 reliable
intervals and >= half the grid supported. Original WAV BPM is unchanged
by trimming or stretching. The detector searches 40–240 BPM.

Match sample tempo dialog shows source estimate, confidence score and
alternative, allows explicit manual original/target BPM (20–480),
and optionally copies the existing validated Timeline BPM snapshot.
No automatic ongoing retiming. Saves the existing 50–200% duration
setting using rounded original/target ratio, rejects unsupported
values, rechecks source preparation revision, path, trim and duration
before applying. No new playback path. The UI builds; native dialog
interaction test command was refused by Desktop Commander's device
command checker (unterminated single quote), and review was refused.
The blocked command was not retried. Native dialog confirmation and
Timeline button are not yet qualified.

Synthetic eight-second rhythmic fixtures: 90.005, 120.000 and 150.000
BPM for 90/120/150 targets, each 0.998 confidence and 11/15/19 reliable
intervals. Sustained tone rejected. Real libobs WAV source returns 120
BPM before and after 150% stretch/trim and zero for a tone. Core
analysis checks 15/15, focused CTest 3/3 including actual PCM stretch.
Evidence Windows SSD: loam-experiments/dspark-tempo-20261213.
No install/push or claim of musical accuracy across material.

## Prepared crossfade loop checkpoint

Pinned LoopFinder and Crossfade headers (two additional upstream
files). Original-file search is deliberately narrow: fixed start,
end within final 10 ms, comparison window 512, fade min(rate/200,512),
coarse stride 16, refinement radius 15, at most 256 coarse and 256
refinement pairs. Requires full unwarped 0.25–10 s WAV; candidate
cost <=0.2. Search on existing preparation worker once per path;
render one immutable cycle before playback only when enabled.
The saved flag defaults off; identical prepared variants share
retained PCM. No new callback processing. Actual preview is from
the original file and exposes exact shortened period before apply.
Cancel and restore preserve existing settings; confirm sets Loop mode
and prepares PCM. Trim/stretch incompatibility is explicit, no dry
fallback. See sound-pad.md for recovery and file replacement semantics.

At 48 kHz, original 48,144-frame synthetic 440 Hz WAV yielded end
47,804, fade 240, output 47,564 frames (990.917 ms), cost 0.000071.
Actual libobs output captured 105,600 frames; corresponding samples
one period apart matched exactly. Incompatible setting rejects trigger
and restoring original recovers. Core 20/20 at 44.1/48/96/192 kHz:
shorter seam jump, linked stereo, deterministic immutable input,
bounded output and invalid/silent/nonfinite/short rejection. Focused
CTest 4/4. Real isolated native OBS+Timeline 24/24, including existing
19 launch checks and 5 loop preview/cancel/confirm/mode/restore checks;
zero reported leaks. This qualifies the new loop dialog, not the
previous tempo and spectral dialogs. Evidence Windows SSD:
loam-experiments/dspark-loop-20261213. No live install or push.

## Selected region loops checkpoint

The quick whole-WAV preparation remains unchanged. The new Prepare
loop region action edits original-file per-mille start/end and
50–200% duration in a draft; explicit Preview runs the same bounded
decoder/region stretch/loop search on a separate Qt worker, then
confirmation applies trim, duration, seam enable and Loop mode.
The preview does not change playback or reserve the source's remaining
PCM budget. The worker is joined before the dialog flow returns.
File size/mtime and source revision/path/trim/duration/mode/sample
rate are rechecked. No new dependency or real-time DSP. Restore
clears only the crossfade, retaining the selected trim and duration.
Ordinary unprepared trim edits keep their previous no-reload behavior.

Core RED source rejected both trimmed and warped loops; GREEN actual
libobs 25–75% region at 150% duration produced a 35,446-frame cycle
at 48 kHz, exact repeated PCM, short-region rejection and recovery.
The existing whole-WAV 47,564-frame result is unchanged. Independent
adapter now 24 checks, focused 4/4, plus real native region editor
cancel/confirm/period equality/restore. No beat-aligned period or
variable-tempo stretch yet; no actual listening evaluation. See
sound-pad.md for budget/reload limitations. Evidence Windows SSD:
loam-experiments/dspark-region-loop-20261213.

## Exact beat loop periods checkpoint

Region editor adds 0 (free length) or 1–32 beats, 20–480 BPM to
two decimal places, and explicit copy of the current Timeline BPM.
The beat mode computes nearest-sample period plus a power-of-two
overlap, uses a precise bounded phase-vocoder duration ratio, and
accepts only the fixed end seam at the actual period lag. It requires
the stretched PCM to have exactly the requested frame count.
Existing seam threshold and retained memory limit apply. The saved
manual duration is ignored in beat mode and retained on restore.
No live retiming, no competing clock, no guarantee of a good seam
for arbitrary music. A fractional-sample musical period is rounded
once; no drift correction. Quantized launches remain separate.

RED source ignored exact beat setting (47564 frames). GREEN real
libobs PCM: 2 beats at 120 BPM, 48000 frames at 48 kHz, exact
repeated samples. Core loop 29/29 including fractional BPM,
unsupported ratios and wrong-period rejection. Focused CTest 4/4.
Native OBS+Timeline 32/32, including real Timeline BPM copy,
preview cancel/confirm, exact period and restore, zero host leaks.
Evidence Windows SSD: loam-experiments/dspark-beat-loop-20261213.
Previous selected-region snapshot 68e8351 installed and remote
verified; this new checkpoint is local only.

## Composer sampler duration

The existing Composer and Sequencer sampler editor gains independent
50–200% duration, using original trim coordinates and the existing
offline DSPark preparation function. Prepared PCM is bounded to
16 MiB per sample track; unity uses the original render path.
Schema 11 stores non-unity duration, while existing schemas 1–10
default to 100%. Draft Apply is unchanged; Save/Play rebuilds
the player. Pitch/transpose, reverse, note gate and envelope remain
the existing sampler controls, not independently pitch-corrected
after preparation. No per-track clip launch grid or automatic tempo
following yet. Independent core fixture passes 9000-frame trimmed
150% sample, 82 positive crossings at 440 Hz, exact block partitions,
schema round-trip and invalid range rejection. Native build/test
evidence is recorded separately.

## Next increments

1. Complete native spectral preview qualification, add waveform and
   editable markers, and evaluate on representative musical WAVs.
   Keep the existing envelope detector as an explicit alternative.
2. Qualify native tempo matching interaction and actual Timeline button.
   Add downbeat/meter analysis and Composer clip warp;
   optionally add a waveform marker editor and start-seam search.
   Keep exact period preview and bounded worker rendering.
3. Separate pitch control, then Composer clip warp and independent
   clip launch/follow actions. Keep original sources and local processing.
4. Assess other DSPark effects and instruments against HyperDSP's existing
   implementations. Adopt individual modules only where they add capability
   or improve measured quality; account for actual latency and host
   threading contracts. Analog, spectral and analysis paths are not yet
   integrated. No commitment to replace existing filters wholesale.
