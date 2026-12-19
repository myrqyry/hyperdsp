# Sound Pad

Add **HyperDSP Sound Pad** to an OBS scene. The source has four banks of sixteen WAV slots (64 total); assign files in Properties or right-click a pad in its native panel. Open the panel from Properties or through Aftermarket's Sources toolbar Dock action or Unscene's Open control dock shortcut. A panel belongs to the source UUID and reopening focuses the existing panel. Play pads while the source is active; Stop all clears playback. Native OBS hotkeys are registered for triggering pads 1–8 and Stop all (`hyperdsp_pad_stop`), persisted across `save`/`load` and unregistered on `destroy`. Sample loading updates incrementally so unchanged slots keep their prepared buffers when editing individual pads.

The optional Qt Network Soundcn browser loads a pinned upstream catalog on explicit request. Select an asset to download, decode locally with FFmpeg on PATH, and assign the resulting WAV. Only Kenney CC0 entries are admitted; no samples are bundled and no catalog fetch is automatic. Cached WAV and provenance JSON are stored in the module configuration directory under samples/soundcn. The sampler limits original decoded samples to ten seconds each and retains at most 64 MiB of PCM across all banks. Identical unprocessed paths share a buffer; distinct trim/stretch/loop preparation variants consume separate retained PCM capacity. A bank change never reloads samples; changing sample file assignments does rebuild the loaded set and stops playing voices. Slots exceeding the shared budget are unavailable. Local playback works without network access.

## Banks and pad settings

Choose Bank A–D at the top of the control dock. Each bank has separate sample files, MIDI note/channel mappings, and playback settings; existing sixteen-pad sources remain Bank A without migration. The active bank is saved in the OBS source. Incoming MIDI and mouse triggers address the current bank; already-triggered voices continue until their end, applicable release, retrigger, choke or panic. Changing banks cancels pending MIDI learn. Soundcn downloads and local file assignments target the original absolute slot even if the selected bank changes while their dialogs are open.

Right-click a pad → **Pad settings…** for playback mode, gain (0–200%), trim start/end (0.1% increments), and choke group (Off or 1–16). Trim is nondestructive and requires a nonempty interval. Ordinary unprepared trim changes apply on the next hit. Changing the trim or duration of prepared audio requires preparation again; use Prepare loop region to preview new prepared loop bounds. Choke groups are shared across banks: a new hit stops the previous voice(s) in the same group, including voices in a different bank. The newest hit wins if multiple pads in one group fire within a render block. The original WAV file is never modified.

Pad settings also offers a custom color (hex entry or color picker, Reset for theme default) and a choice of eleven built-in vector icons or None. Appearance is stored per absolute slot in the OBS source settings, independent of audio and MIDI. Text uses contrasting black or white on custom backgrounds; untouched pads retain the native theme. Source Properties exposes these same settings for the selected bank.

## Playback modes

One-shot (default) plays the trimmed interval once. Gate plays once and
stops on button release or matching MIDI note-off. Toggle starts/stops a
single playback on successive presses; Loop starts/stops repeating the
trimmed interval. The mode is latched on each accepted hit. Gate releases
track the original absolute slot and note/channel even after switching
banks or editing its mapping; hiding the dock releases mouse-held gates.
Panic, source deactivation and file reload stop all voices. Ordinary Loop
playback repeats the selected interval without crossfade. Optional prepared
crossfade loops render the seam before playback, as described below. This
does not add a stop or release fade, and ordinary discontinuous loops may click.

## Pitch-preserving sample duration

In **Pad settings… → Duration (pitch preserved)** or source Properties,
set 50–200% of the trimmed interval's original duration. 100% is the
default and does not run the phase vocoder. 50% doubles tempo and 200%
halves tempo; the pitch is retained rather than resampling at another
playback speed. The DSPark v1.9.0 Studio phase vocoder prepares the
trimmed interval into PCM on the existing sample preparation worker.
Trim is in original-file coordinates, so automatic sample chopping still
uses the original WAV. No changes are made to the file. Equal path,
trim and duration variants share the prepared buffer; 100% retains
existing same-path sharing. Original WAVs are limited to ten seconds,
and stretched playback to at most twenty seconds, within the existing
64 MiB retained PCM budget. Temporary decoder/vocoder scratch is not
included in that retained-memory limit.

Editing duration (or trimming a stretched pad) reloads the source's
sample set, stops current voices and clears queued hits; wait until the
pad is ready before playing it. No live tempo tracking, seamless
during-performance warping, separate pitch control or loop seam
crossfade yet. The Timeline launch grid schedules the prepared PCM
without running the vocoder in the render loop. A short render-worker stall
re-anchors the output clock and retains active pad voices. A stall at least
100 ms past the next block deadline still clears those voices.

The integration uses a pinned, unmodified subset of DSPark's MIT
headers (see third_party/dspark/PROVENANCE.md) in a separate compilation
unit to keep native SIMD headers apart from OBS's SIMDe compatibility
headers. No plugin adapters or runtime downloads. A 440 Hz mono tone
and a 440/660 Hz stereo fixture verify duration and pitch; musical
material quality and non-Linux hosts remain unqualified.

## Prepared crossfade loops

Right-click an assigned pad and choose **Prepare crossfade loop…**.
The worker searches for a low-cost end-to-start seam in the original
decoded WAV, with start fixed at frame zero and the end within the
last 10 ms. DSPark compares waveform, derivative and spectral
continuity, then renders one normalized crossfade cycle before
playback. Crossfade is approximately 5 ms, capped at 512 frames.
The preview reports original length, proposed end, overlap, exact
repeating length (end minus overlap), and seam cost (lower is better,
not a probability). Confirm to prepare the cycle and select Loop
playback, or cancel without modifying the pad. Playback repeats the
prepared PCM; it does not search or crossfade in the playback loop.
The original WAV is unchanged.

Use **Prepare loop region…** to select the start and end in original
WAV percentages (0.1% resolution) and a pitch-preserving duration
(50–200%). This opens a draft-only editor, then prepares a candidate
on a separate preview worker using the same decoder, trim/stretch
and seam search as playback preparation. The existing sample stays
playable while the preview runs. The confirmation shows the requested
region, stretched region length, crossfade overlap, repeating period
and seam cost. Confirm to save the selected trim, duration and Loop
mode together; cancel to keep existing settings. The quick full-WAV
action remains available for an untrimmed, unstretched pad.

For **Exact beats**, choose 1–32 quarter-note beats and a target
20–480 BPM (0.01 BPM resolution), or copy the current validated
Timeline BPM with its button. Free length (zero beats) keeps the
original duration-percent controls. Exact beats overrides the manual
duration while enabled; the manual value is retained for restoration.
The target cycle is rounded once to the nearest sample:
rate × 60 × beats / BPM. The worker stretches the selected original
region to the target period plus overlap, then renders that overlap
away, rather than shortening the musical period. The beat-mode
overlap and comparison window are the same power of two (64–512
frames), so the seam is evaluated at the actual repeating lag.
The fixed endpoint must pass the normal seam quality threshold.
Unsupported 50–200% stretch ratios, durations, unsuitable seams and
memory admission failures are rejected, never silently retimed.
Preview gives the exact output frames and duration before applying.
This fixes the cycle length at the chosen BPM, not the clock phase:
use quantized launches separately for grid-aligned starts. BPM changes
do not continuously retime playing samples; non-integral sample
periods round once, not variable-length drift correction.

The original file is limited to 10 s. The prepared region must be
at least 0.25 s and no more than 20 s. Start is fixed at the beginning
of that region; end search is within its last 10 ms. The resulting
free-length period can be shorter than the prepared region by up to about 15 ms.
No automatic loop-start search, editable waveform
or guarantee of seamless musical perception. Silent/unsuitable
regions have no candidate. Search is bounded to 256 coarse and 256
refinement pairs. The whole-file candidate is cached by path during
preparation; the enabled region candidate belongs to its own
path/trim/duration variant. The prepared PCM counts toward the
64 MiB retained source budget; preview is separately bounded and
does not reserve remaining source capacity. A valid preview can
therefore still be unavailable after confirmation if the source's
retained budget is exhausted. Scratch memory is not included.

**Restore original loop…** removes the crossfade while preserving
the saved trim, manual duration and playback mode. Beat mode is cleared. It does not undo a
previously confirmed region edit. Use Prepare loop region to preview
new bounds, or restore before using ordinary trim/duration editing
or Match sample tempo. Ordinary gain/appearance/mode edits are
allowed on prepared regions. Direct source settings can reprepare a
region without preview; invalid or over-budget results mark the pad
unavailable. Restore to recover. Assigning a new WAV through the
dock or confirming slices clears affected prepared-loop settings.
Preview checks source settings, preparation revision, sample rate
and file size/modification time before applying. Saved preparation
is recomputed on load; external file replacement can change the
candidate. Every playback mode uses the prepared cycle while enabled.
Applying/restoring reloads samples and stops active voices. Default
unprepared trim edits still apply on the next hit, without a reload.

## Automatic tempo matching

Right-click an assigned, ready pad and choose **Match sample tempo…**.
For source WAVs at least two seconds long, the preparation worker
reuses DSPark's spectral features and pulse map to estimate the
original tempo in 40–240 BPM. An estimate requires a tracked rhythm,
confidence score of at least 0.5, at least three reliable intervals,
and reliable intervals covering at least half the grid. The confidence
score is not a probability. The dialog shows the accepted estimate,
alternate metrical candidate when available, and reliable interval
count. If no estimate qualifies, enter the original BPM manually.
Tempo octave errors and variable-tempo material remain possible.

Enter the target BPM or explicitly choose the current Timeline BPM.
The button is disabled when the existing shared transport snapshot
is unavailable. No silent internal-clock substitution. The dialog
temporarily subscribes to the existing worker; it does not introduce
a new provider or a new clock. Both BPM fields accept 20–480.
Duration is round(100 × original BPM / target BPM), with a supported
unrounded range of 50–200%; unsupported targets cannot be applied.
Rounding can produce a small tempo error, shown in the preview.

The estimate always refers to the original WAV, not the stretched
result or individual chopped region. The selected duration is saved
as the existing per-slot percentage and prepares the current trim
from the original WAV. No source file edits or automatic change when
Timeline changes BPM. Applying a new duration reloads samples and
stops active voices. Variable-tempo warp, downbeat/meter detection and
seamless loop search are not implemented by this action.

## Timeline launch quantization

Use **Launch timing** in the Sound Pad dock or source Properties.
Immediate is the default; existing sources retain their previous
behavior. The other choices launch at the next sixteenth, beat, or
bar of the existing Timeline transport. Start Timeline playback first.
Both mouse and routed MIDI presses use the same grid. A queued hit
is indicated on its pad in the active bank; changing banks preserves
its original absolute slot. Toggle/Loop start and stop presses are
quantized; two same-mode presses on the same boundary cancel in pairs.
Gate release remains immediate, including cancellation before launch.

There is no automatic internal tempo fallback in these modes: absent,
paused, frozen or stale Timeline rejects new hits. Queued hits are
discarded on observed stop/clock expiry, discontinuity, BPM/meter/end
changes, timing-mode changes, panic, sample reload and deactivation.
A pending launch is not allowed at or beyond the known Timeline end.
Already playing voices are not phase-warped and keep their normal
playback behavior; use Stop all to stop them immediately even if
Timeline is stopped. Launch quantization does not change sample duration.
Use the separate Exact beats preparation mode to create a cycle of the
desired musical length.

The existing shared 20 ms transport poller keeps its lock-free BPM
snapshot for audio filters. Sound Pad reads the full validated position
on its own worker/control path, predicts the next boundary from the
original producer timestamp, and adopts due hits in 10 ms audio blocks.
It drops hits more than 50 ms late. Timeline ABI v1 has no explicit
seek revision; a discontinuity greater than 60 ms between predicted
and reported position, or a snapshot gap of at least 100 ms, cancels
the queue. A short seek or very brief stop/start between publications
can go unnoticed, and a stop just before a boundary can race an
in-flight launch. This is block-quantized scheduling, not sample-clock
synchronization or an Ableton Link implementation.

Linux native OBS verification with the installed Timeline module:
19 checks include the actual dock selector, three grid positions,
captured PCM, clock loss, gate release, panic, tempo/timing edit,
large seek, bank retention and queued toggle parity. At 120 BPM,
one run measured callback arrival approximately 1.8, 3.1 and 4.2 ms
after the predicted sixteenth/beat/bar boundary respectively. This is
not a physical output latency measurement or a guaranteed worst case.
The standalone source regression verifies rejection without Timeline
and explicit Immediate recovery. Run the isolated native test with:

    tests/verify-pad-quantize.sh /path/to/timeline.so /path/to/hyperdsp.so /existing/evidence /path/to/timeline/data

## Automatic sample slicing

Assign a local WAV, then right-click that pad → **Slice assigned sample…**.
The preparation worker detects abrupt peak-envelope increases with 5 ms
windows and at least 50 ms spacing. A confirmation shows the number of
detected slices and target pads in the same bank, starting at the chosen
slot. Cancel preserves existing settings. Confirm replaces sample paths
and trim ranges and clears prepared crossfade and exact-beat loop settings
on affected pads. Other settings, including duration, gain, MIDI, color,
icon and playback mode, are preserved. At most 16 detected attacks are retained; if
more occur, the last slice includes the remaining audio. Leading silence
before the first detected onset is excluded. No multiple attacks, an
unavailable sample, or insufficient remaining pads causes no assignment.
Trim resolution is 0.1% of the original file; this is a heuristic
detector, not a waveform editor or a guarantee of musical boundaries.
All slices reference the original file; unprocessed identical paths share
a buffer, while distinct prepared variants use separate PCM. No file is created, overwritten or copied.

### Spectral slicing

Choose **Spectral slice sample…** instead of the original envelope
detector to find attacks over sustained audio, using the pinned DSPark
OfflineTransientAnalyzer. The preview offers High sensitivity, Balanced
(default), and Strong attacks only, and shows proposed cut positions
as percentages of the original WAV. The presets filter normalized
novelty strength at 0.05, 0.20 and 0.50, respectively; these are not
probabilities. The original detector remains available unchanged.
Accept the preview and confirm the target pad range before assignment.
The assignment follows the same contract as envelope slicing above:
the original file and unrelated pad settings are preserved, while
prepared crossfade and beat-mode settings are cleared. The same 16-slice limit, 50 ms minimum spacing,
0.1% trim resolution and bank boundary apply.

Spectral analysis is performed once per distinct path during the
existing preparation pass, before duration processing. Each analysis
has a 32 MiB DSPark job budget; that budget excludes caller-owned PCM
and allocator overhead. Only the short cut lists are retained, and
analysis failure leaves normal playback available. This adds work
to sample loading, not the playback loop. The preview is a marker list,
not an editable waveform. No claim of accuracy for every musical sample.

## MIDI performance

On Linux, open Aftermarket's **Tools → MIDI Control…**, select the desired controller port, choose your Sound Pad in **Unmapped MIDI → instrument / pad**, then enable the controller. Only messages not consumed by an existing Aftermarket mapping reach the pad. Keep the Sound Pad source active. No second controller subscription is opened by HyperDSP.

By default each bank responds to MIDI notes 36–51 on any channel. Right-click a pad → **Learn MIDI note…**, then play a note within 15 seconds. The learning note is consumed; the exact note and channel are saved with the source. The dock displays the mapping, and hiding the dock or selecting Cancel MIDI learn cancels learning. Source Properties → MIDI mapping allows manual editing (note -1 disables MIDI for that pad; channel 0 means any). More than one pad may share a note/channel and play together. Velocity scales linear amplitude, note-off and zero-velocity note-on release gates but do not interrupt other modes, and all-sounds-off/notes-off CC or Aftermarket route panic stops playback. Mouse triggering remains full velocity. Within a 10 ms render block repeated hits on the same pad coalesce (same-mode toggle/loop presses cancel in pairs). A press and release within one block may produce no audible gate. This is not a sample-accurate polyphonic drum engine.

This is a soundboard/performance source, not yet a full MPC sequencer: note repeat, sample-accurate scheduling, recording and follow-selection remain unimplemented. Linux verification: sound-pad-obs and soundcn-assets pass; isolated Aftermarket/OBS live probe verifies toolbar docking, focus reuse, actual local and downloaded sample audio, catalog search, assignment preservation and provenance. The Linux virtual ALSA MIDI probe exercises the actual Aftermarket route, dock menu, learned note/channel, velocity, cancellation on hide and disable. Physical controller input and cross-platform qualification remain open.

### Custom image icons

In Pad settings, choose **Import…** next to Icon to import a local PNG, JPEG, WebP, BMP or GIF (first frame). The image is proportionally resized to fit 64 × 64 pixels and stored as PNG data in the source settings. The original file is not needed after import. Imports are limited to 8 MiB, 4096 pixels per side and 8 megapixels; unsupported or oversized images are rejected. Choose **Remove image** to clear the stored image, or select a built-in icon. Cancel leaves the previous settings intact.

### SVG icons (preferred)

Import a static self-contained SVG via **Pad settings → Icon → Import…**. The original SVG bytes are stored in the source, not flattened to a bitmap. **Use pad text color** renders the artwork as a monochrome silhouette matching the pad foreground; leave it off to preserve original fills and strokes. The renderer supports basic shapes, paths, transforms, and local gradients. Files are limited to 64 KiB; external assets, embedded images, stylesheets, scripts, animation, and reference expansion are not supported. Existing raster icons remain compatible. Native full builds require Qt SVG; optional builder-only local builds without it retain raster support.
