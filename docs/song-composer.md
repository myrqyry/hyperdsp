# Sequencer and Song Composer

Add a **HyperDSP Sequencer** audio source for instruments, patterns,
piano roll, integrated sampler and live mixer. Add a separate
**HyperDSP Song Composer** audio source for song arrangement.
Open either source's OBS Properties directly; on the supported
Qt frontend the rich editor is embedded in that native window via an
event-driven `QApplication` event filter (`PropertyWatcher`, replacing
the former 150 ms `topLevelWidgets()` polling timer).
Native OBS transport hotkeys are registered for Play/Pause
(`hyperdsp_composer_play_pause`), Stop (`hyperdsp_composer_stop`), and
Restart (`hyperdsp_composer_restart`), persisted in `save`/`load` and
unregistered on `destroy`.
Neither source replaces MIDI Instrument / Chip Lab. The playback
core and source actions also work without the Qt frontend.

The composer has a sequencer picker and **Import saved patterns**.
Select a sequencer, save its patterns, and import its saved
instruments, mixer settings, tempo, swing and patterns into the
composer's draft. The existing bar arrangement is preserved.
Save or OK commits the imported snapshot. The two sources own
independent saved state: this is an explicit snapshot transfer,
not a live source link. Stop the sequencer when playing the
arrangement to avoid hearing both sources. Refresh updates the
picker; sources are resolved by UUID, not display name. Existing
compositions are unchanged and **Edit local patterns** retains
their editable instrument/pattern rack.

## Pattern-first workflow

- Choose an engine and preset for each of the four channel-rack
  rows, and set its level (zero mutes). All 36 native chip modes
  and nine Bass Finger presets are available, alongside WAV one-shots.
  Each synth track uses a separate native instrument instance, in mono mode unless a playable chord is present.
- Select one of eight patterns. Set the paint note (MIDI number)
  and velocity, then click steps to add notes; click an active
  step to erase it. Each step displays its note name. Four groups
  of four sixteenths form one 4/4 bar. Copy/Paste replaces the
  selected draft pattern with a copied pattern; Clear affects
  that draft only.
- **Generate rhythm** evenly distributes 0–16 hits across one
  selected track in the current draft pattern. Rotate shifts hits
  later in the bar, wrapping at step 16. The generator replaces
  only that row using the current paint note and velocity; zero
  hits clears it. Generated cells remain individually editable,
  and the existing Save/Play workflow commits them. No new
  song format, dependency, or playback-clock change.
- Set song length (1–32 bars) and choose a pattern for each bar.
  All four tracks play together. Track instruments and levels
  are shared across the eight patterns.
- Play pattern loops the selected pattern. Play song plays the
  arrangement once, or repeats it when Loop song is checked.
  Both Play buttons save the current draft before requesting
  playback. Save song commits without starting; Reload discards
  draft changes. An external composition change blocks a stale
  save. Reopening restores the saved composition.
- Stop silences the player. Closing the composer window does not
  stop the saved song; this permits live broadcast use. Source
  deactivation stops playback; reactivation does not autoplay.
  Save note-only edits during playback to apply them at the next
  sixteenth-note boundary without restarting the transport or
  reloading instruments. The status shows queued edits until
  adoption. Tempo, swing, instrument, sample, song length and
  arrangement changes still stop playback; play again to audition
  those changes. Play itself explicitly restarts the transport.

## Shape sequencer

Open the **Shape sequencer** tab in Sequencer Properties (or the
Composer's local pattern editor). Select a pattern and track, then
click the square canvas to place 3–16 vertices, or start with a
Triangle or Square. Drag vertices to reshape, right-click a vertex to
remove it, Shift-drag to translate the whole polygon. The filled first
vertex is the origin, and the numbers show traversal order. Optional
grid snap and reverse traversal apply to the selected sketch. Other
tracks' sketches appear with distinct colors.

Each edge receives one note onset. Edge lengths determine relative
timing, constrained to the existing 16 sixteenth-note steps in one
4/4 bar (at least one step per vertex). Turns change scale degree;
vertical position transposes around the chosen MIDI root. Major,
natural minor, major/minor pentatonic, Dorian and chromatic scales
are available. Velocity and gate are adjustable. The bottom strip
previews generated notes; it displays the matching saved pattern's
polled playback step, not an independent animation clock. Optional
**Set track pan from X** updates the selected track's draft pan
when writing, affecting that instrument across all patterns.

**Write notes to track** explicitly replaces only the selected lane
of the selected draft pattern. Other lanes, instruments and the
arrangement remain intact. Save or Play commits the draft using the
normal source transaction; a saved note-only edit follows the existing
next-step update path. Notes can be refined in the rack and piano roll,
imported into the composer, and exported as MIDI/WAV. Clear sketch
clears only geometry, not previously written notes.

This is a geometric *pattern generator*, not a separate audio engine.
Geometry and controls are saved per pattern/track, including incomplete
sketches. Save persists them even without Write notes. Reload restores
the saved sketch; copy/paste and sequencer import carry it along with
the notes. Clear pattern removes both; Clear sketch leaves the notes.
Editing a sketch alone does not regenerate notes or interrupt playback.
Songs with non-default sketches use schema 7 unless a later
feature requires schema 8 (CLAP instruments), schema 9 (edited
CLAP patches), schema 10 (native snapshots), or schema 11
(non-unity sampler duration). Otherwise schema 6 is emitted.
Schemas 1–11 are readable by the current implementation. Older
builds may reject newer schemas; preserve the original project
before rolling back. Independent arbitrary
loop lengths, overlapping onsets per lane, curved paths and live geometry
modulation remain future work. The
algorithm is independently implemented, inspired by
[Shape Your Music](https://github.com/ejarzo/Shape-Your-Music); no upstream
source code, dependencies or samples are imported.

Verification: the composer-core fixture checks scale intervals, unequal
edge timing, reverse traversal, invalid geometry, song serialization,
MIDI export and actual instrument PCM. The dedicated shape-obs fixture
draws and moves a polygon with real Qt mouse events, verifies draft-only
replacement and pan, switches patterns/tracks, and captures generated
audio from the actual HyperDSP Sequencer source with other tracks muted.
The geometry persistence regression checks Save without writing notes, Reload and schema validation; the existing composer-obs integration also passed on Linux. The offscreen
Qt editor layout was visually inspected. Native embedded OBS Properties
and physical listening were not separately requalified for this change.

## CLAP instruments (Linux)

In the Channel rack, click **Scan CLAP**. The dedicated scan status and instrument list refresh automatically on completion; **Reload instruments** remains available. Select a synth marked CLAP in the instrument
dropdown. Scan discovery/inspection uses subprocesses; only cataloged
instrument identities are admitted to playback and offline WAV rendering.
The current backend accepts no audio inputs, one mono or stereo output
bus, one CLAP-native or MIDI 1 note input and zero reported latency.
Mono is duplicated before the existing stereo mixer. The existing
SongPlayer schedules notes, chord stacks (up to three pitches per onset),
gates, pattern loops and arrangement; no new timing engine is introduced.
The source re-anchors after a short render-worker stall without stopping
the active pattern or emitting a burst of late packets. A stall at least
100 ms past the next block deadline still stops playback.
Each track owns its own instance. Stop/start resets the instrument and
discards pending notes to prevent stuck voices. A processing failure
or restart request stops playback with an error; Play retries preparation.

Plugin selections persist as schema 8 with an absolute library path and
descriptor ID, not an index in the scanned list. Edited patches use schema 9,
with sparse parameter ID/value pairs. Native snapshots use schema 10 unless non-unity sampler duration requires schema 11; existing schemas 1–11 are readable. A missing selection remains visible rather than
silently substituting a different synth; missing or incompatible plugins
currently prevent playback and WAV rendering until replaced or restored.
MIDI export retains notes and a descriptive track name. WAV export uses
a fresh instance of the same approved synth with its saved numeric patch or native snapshot.

Use the track **Patch** button to open a searchable native editor. Older
catalogs need a fresh Scan CLAP to expose writable parameters.
The editor exposes up to the first 256 non-hidden, writable parameters, with
plain numeric ranges and stepped values. Individual Reset and Reset defaults
remove overrides, restoring the plugin defaults. Apply to draft does not
commit the source; Save or Play commits the patch and rebuilds the instrument,
so edits are not live automation. Cancel discards dialog edits. Changing the
instrument discards its overrides. The actual plugin metadata is checked
at preparation; a stale/invalid override is rejected, not silently ignored.
The numeric patch is distinct from an opaque plugin state chunk or native
preset. The Patch dialog saves named reusable presets to the local HyperDSP config `clap-presets` directory. Each save creates a new UUID file; loading a preset\nreplaces only the dialog draft and never changes the source until Apply and\nSave/Play. Presets are filtered to the exact library path and descriptor ID.
Malformed files are ignored, and saved parameter overrides remain independent of preset files. **Capture native snapshot** asks a fresh, catalog-approved instrument
instance to process the current numeric patch and serialize its native CLAP
state on the lifecycle owner. It does not read or change the running song
instance. Capture occurs off the UI/audio thread. If the plugin lacks state
support, fails, or exceeds 64 KiB, the numeric patch remains intact. The
captured state replaces numeric overrides and can be saved as a reusable
native-state preset or committed with the song. While a native snapshot is
selected, numeric controls are disabled rather than displaying misleading
default values. Reset defaults or load a numeric preset to return to numeric
editing. Restore occurs before activation, with ports and latency rechecked.
State files remain scoped to the exact plugin identity; only trust local
plugins and presets. Neither native factory-preset discovery nor live GUI
state capture is implemented.

**Open native plugin editor** opens the synth's own X11 interface in a
separate helper process. Start from a numeric patch or a native snapshot.
The helper runs silent PCM on its own worker (48 kHz; no audible audition),
and Capture to draft returns plugin-defined state. Discard, helper failure,
or a changed draft leaves the previous patch intact. Apply to draft, then
Save or Play, to change the song. The snapshot can also be saved as a named
preset. This is not the native GUI of the currently running instrument.

Nonzero-latency instruments, transport extensions and live-instance
GUI editing remain pending. The separate MIDI Instrument source already
supports external MIDI input, but recording it into song patterns is not
implemented. Live plugin code executes inside OBS; it is not crash-sandboxed.

## Audio and storage contract

The source owns one rendering worker, with four independent native
chip/Bass Finger, sample or supported CLAP engines. It emits stereo planar audio through OBS,
so normal OBS routing, mixing, monitoring and filters apply to the
mixed source. Rational frame boundaries schedule sixteenth notes
and variable note gates (default 75% of a sixteenth) inside audio blocks, independent of Qt timer
timing. The UI polls transport state rather than driving the clock.
A scheduling overrun beyond two blocks stops playback and reanchors
timestamps rather than playing a burst of overdue notes.

The bounded JSON song setting emits schemas 6–11 and reads schemas
1–11, preserving older defaults. It stores tempo, track engine,
preset, mixer level, pan, mute, solo and local WAV path, 8 x 4 x 16 pitch/velocity/length/chord cells, and the 32-bar
pattern order. Malformed updates leave the previously accepted song
in the worker. Playback is not saved as a running transport state.
The source exposes hyperdsp_composer_transport_v1 (pattern -1 for
song, 0–7 for patterns), hyperdsp_composer_status_v1, and existing
mqr_source_actions_v1 discovery for play_song and stop_song.
Acceptance is request admission, not confirmation of playback.
No mandatory cross-plugin runtime or direct dependence on Timeline.

StepGrid is a portable Qt-only control with caller-owned cell state,
labeling, click callback and visual playhead. It may be reused in
Macro Strip and HyperShaderFX, but neither is changed here.

## Scope and follow-up

This is a working pattern sequencer and song arrangement tool, not a full DAW.
Four fixed tracks, eight fixed one-bar patterns, one pattern per
bar, one note onset per track/step, variable gate, internal clock and preset synth instruments or WAV one-shots. No SoundFont track,
independently overlapping note editor, sub-step note onset, MIDI
recording, per-track OBS outputs, per-channel effect chains, independent
custom chip patch editor integration or Timeline synchronization. MIDI
and WAV export are implemented; see below. Chip noise
presets remain available. No automatic playback or demo insertion.

## Verification

Core tests pass 44.1, 48 and 96 kHz, exact 1/317-frame partition
equality, two-pattern arrangement, loop, Stop and serialized song
round trip/rejection. Native Qt/libobs test edits multiple tracks,
copies/clears patterns, saves and reopens, plays an actual two-bar
song, confirms nonzero audio and exact stop/end silence, rejects
stale draft saves and stops on deactivation. Isolated OBS frontend
probe passed 6/6 with the user's active copied Colorway theme;
screenshot inspected. No physical listening or hosted platform
qualification.

Full local Linux CTest 94/94; installed native composer fixture
passed. Staged module dependencies and byte parity checked; existing
speech assets preserved. Rollback retained.


## WAV drum/sample channels

Click **Load WAV** on a channel or drop a single local WAV onto its
button. The engine becomes WAV sampler, and active steps read Hit
by default. Velocity scales the sample; note pitch is ignored unless
Follow piano roll pitch is enabled in the sampler editor. Each hit restarts
the same sample from its beginning, choking any previous hit on that
channel. The sample plays past the normal synth note-off gate until
its end or the next hit; Stop and the non-looping arrangement end
silence it immediately. Use separate channels for overlapping sounds.

Supports mono/stereo PCM8/16/24/32 and IEEE float32 WAV, including
supported extensible PCM/float subformats, 8–192 kHz input, up to
10 seconds and 32 MiB per file. Offline bandlimited rate conversion
preserves ordinary playback amplitude (unlike impulse-response
coefficient conversion). Preparation runs on the source worker,
not in the render loop. Files remain at their original locations;
the scene saves the absolute path, not the audio itself. Missing
or invalid files fail preparation with status; restore the file
and Play to retry or replace the path. No bundled samples, network
downloads, independent time stretching, overlapping sample voices,
waveform library browser or file copying. See the sampler editor below.

Validation: schema-1 migration, stereo amplitude conversion,
exact render partition parity, one-shot continuation after note-off,
retrigger and missing file tests; native Qt drag/drop into source,
PCM8 audio, Stop, missing-file recovery and actual themed OBS
frontend (7/7). Existing convolution WAV tests remain green.

Full local Linux CTest 94/94; installed native sampler/composer
fixture passed. Staged module dependencies and byte parity verified;
existing speech assets preserved. Rollback retained.


## Sonic Pi inspiration

The Euclidean rhythm control is an independent integer-spacing
implementation inspired by Sonic Pi's `spread` workflow
([upstream core.rb](https://github.com/sonic-pi-net/sonic-pi/blob/dev/app/server/ruby/lib/sonicpi/lang/core.rb)).
No upstream code or engine is vendored. Seeded variations, shared
musical transport and timestamped event publishing remain separate
future capabilities. Existing audio drift
correction is not musical transport.

Focused verification: composer-core exhausts all 17 hit counts and
16 rotations, including cyclic gap balance and exact note/velocity.
The native composer-obs fixture verifies row isolation, draft/save
behavior, and real OBS audio from the generated row with other rows
silent (RMS 0.0075968 in the local run). Both focused tests passed.
No full-suite, installed-module, or physical listening claim for
this change.


## Live note editing

Pattern-only saves retain the prepared voices, clock, gate and current
step. A bounded latest-wins pattern snapshot is transferred to the
rendering worker, then adopted before the next note-on boundary. An
already sounding note or sample is not retriggered by saving. Stop or
a fresh Play adopts queued edits before the next start. An inactive
source can retain an unapplied snapshot until its worker resumes;
there is no automatic playback. Existing stale-draft protection,
validation, source actions and saved schema are unchanged. Structural
edits still rebuild the player. This is not a guarantee against OS
scheduling overruns; the existing overrun stop policy remains.

RED: old native module stopped the playing loop on Save and emitted
no newly added notes. GREEN: native OBS fixture saves notes into a
silent playing loop, hears generated audio (RMS 0.0134018), then
clears the loop while playback remains active (RMS 2.45e-14).
Core verification compares exact rendered samples with a reference
composition at 44.1/48/96 kHz, checks latest-wins and invalid
rejection, and verifies queued edits survive Stop/Play. Both focused
tests pass; no full suite, installed module or physical listening
qualification for this slice.

## Standard MIDI export

**Export MIDI** writes the current draft arrangement to a Standard MIDI
File (format 1, 480 PPQN, 4/4 conductor track plus four named instrument
tracks). The exported song includes tempo, repeated pattern order,
sixteenth-note positions, the effective variable note gate, MIDI velocity and channel
volume and pan. Each track uses its own MIDI channel; muted or non-soloed tracks have no note
events. Unpitched WAV channels export C4 triggers; pitched sampler
channels retain their MIDI note pitches. Reassign sample instruments and synth patches in the
destination DAW; the MIDI file does not embed rendered audio, samples or
hardware chip presets. No General MIDI program number is inferred.
Export does not save the OBS draft, change the transport or edit the source.
The file picker confirms replacements; QSaveFile commits atomically and
the export rejects an existing destination that resolves to a source
sample. No new runtime dependency.

## Interoperability references (2026-12-06)

- [Helio Sequencer](https://github.com/helio-fm/helio-sequencer):
  C++/JUCE, GPL-3.0; use its uncluttered piano roll, scale/microtonal
  tools and musical-editing workflow as design references. MIDI files
  are the interop boundary rather than embedding JUCE.
- [Nota](https://github.com/nota-daw/Nota): C# desktop DAW, AGPL-3.0;
  arrangement and session views, per-track device chains, modulation,
  automation, clip editing and a local optional MCP interface. Useful
  references for the existing HyperDSP graph, Macro Strip and Synapse.
  Keep the native OBS UI and engine; do not copy GPL-3.0 or AGPL-3.0
  implementation into inherited GPL-2.0 code without license review.
- [Songsee](https://github.com/openclaw/songsee): MIT Go file-analysis
  CLI with spectrogram, mel, chroma, HPSS, self-similarity, loudness,
  tempogram, MFCC and flux visualizations. Suitable for offline sample
  and exported-song analysis. WAV export from the native SongPlayer
  is the next interoperability boundary. Use existing native FFT
  and worker-side feature extraction for live OBS data; do not invoke
  a file-rendering CLI from an audio callback. Songsee itself is not
  installed or integrated yet.

MIDI verification: core test independently parses SMF chunk lengths,
tempo, channel events, absolute ticks, note gates and end-of-track;
native Qt/libobs fixture drives the export file picker, reads the
written file, checks bytes against the subsequently saved arrangement,
and verifies unchanged source/transport. Both composer tests pass.
No third-party code imported. Full suite and installation not claimed
for this checkout because separate modulation work is in progress.

## Offline WAV export

**Export WAV** renders the current draft arrangement once, using an
independent SongPlayer with the same native instruments, WAV one-shots,
rational clock, gates and mix as live song playback. Output is stereo
48 kHz PCM16 RIFF/WAVE with exact arrangement duration (no extra tail);
the existing live source, saved song, and transport are untouched.
Rendering runs on an owned worker with bounded blocks, progress,
cancellation and an atomic QSaveFile destination. Closing the editor
cancels and joins the worker; a canceled or failed render never commits
a partial file. The output path cannot replace an existing source
sample. No normalization, dithering, external OBS filter chains, stems
or real-time recording are implied.

Core verification independently parses PCM headers and compares every
sample against the native player at 44.1, 48 and 96 kHz, including
cancellation. The real Qt/libobs editor test drives both file pickers,
compares the WAV output with the saved arrangement, and checks that
export did not change source settings or transport. Both composer
tests passed. The first combined UI run exposed a fixture race with
the default filename; the fixture now uses matching default names.

External compatibility: a separate four-second arrangement rendered
by this exporter was verified with ffprobe (pcm_s16le, 48000 Hz,
stereo, 4.000 s). A temporary build of MIT Songsee from
openclaw/songsee revision f8c8fe2646180d3565245fbf07ddc3932560b23e
successfully produced a 1200x900 PNG containing all nine analysis
modes from that WAV. The checkout/build and generated test files used
temporary Windows-drive storage and were removed. No Songsee binary,
third-party source or required runtime dependency was installed.
Live analysis routing and an integrated analysis viewer remain future
work. This checkpoint is focused-tested, not a full-suite/installation
claim.

## Integrated Songsee analysis viewer

Choose **Analyze song** to inspect an offline snapshot of the current
draft in a separate native Qt window. Select all nine plots or one
individual view, then Analyze. The overview legend identifies rows
in Songsee's actual panel order. The image can be scrolled at full
1200x900 resolution. It does not follow subsequent edits; close and
reopen for a new draft snapshot.

The helper is discovered only at the explicit private module config
path tools/songsee (tools/songsee.exe on Windows). Missing executable
status explains the exact location. No automatic downloads or PATH
fallback. On Linux/macOS, run tools/install-songsee.sh with the
absolute HyperDSP module config directory; Go and Git are needed
only for this installation. It builds pinned Songsee revision
f8c8fe2646180d3565245fbf07ddc3932560b23e and preserves helper and
dependency license notices. Use TMPDIR for temporary build storage.
The OBS plugin has no mandatory Go build dependency. Windows helper
installation is not qualified by this script.

The analysis worker renders through SongPlayer to a private temporary
WAV, invokes Songsee using fixed arguments (no shell), and decodes
only a bounded 1200x900 PNG. Songsee has a 60-second analysis deadline,
two Go processors and a 256 MiB soft Go memory target, not a hard
memory quota. Cancel or close stops the job and removes temporary
files. The worker is joined on dialog destruction; sample loading
and process startup can delay cancellation. No source settings or
transport changes, no network uploads and no work on the audio/render
callback. Native Qt controls inherit the theme; Songsee uses its
own analysis palette. This is offline inspection, not live musical
feature routing, editable data or a numerical tempo/key estimate.

Verification: configured Linux CTest 96/96 before final legend polish;
focused real Songsee Qt/libobs fixture passed after legend polish
and on the installed module. Missing helper, all nine overview plots,
individual chroma view, cancel, unchanged source/transport and
composer playback checked. Actual isolated OBS frontend probe 6/6
and overview screenshot inspected before legend polish. Pinned
helper installed locally with provenance/license files; module
staged and installed with rollback and existing speech assets
preserved. No hosted cross-platform test or maximum-duration
performance claim.

## Piano roll and graphical playlist

Switch between Channel rack and Piano roll tabs. The roll edits the
same selected pattern and instrument lane, with all 128 MIDI pitches,
vertical scrolling, width-adaptive grid, and a live step cursor.
Click an empty onset to add a note, drag its body to move pitch/time,
drag the right edge to resize, or right-click/Delete to remove.
Moving onto an occupied onset is rejected, not overwritten. Exact
step, pitch, velocity and length controls also allow keyboard entry.
One length unit is 1/64 bar (one quarter of a sixteenth); default 3.
Notes sustain over empty steps, end at the next onset or bar end,
and retain their scheduled note-off when a live edit is queued.
Old schema-1/2 arrangements load with the original length 3.
MIDI export uses the same effective gate; WAV and live playback share
the native player. Sampler channels ignore pitch and note-off by default;
Follow piano roll pitch and Follow note length enable these separately.

Click a pattern lane under a bar in the graphical playlist to assign
that pattern. Set length explicitly to enable more bars. The optional
Bar assignments panel edits the identical order; playback highlights
the active bar. Still one pattern per bar and one onset per track per
sixteenth; chord stacks share an onset and gate. No arbitrary overlapping note lengths, clip layering, or cross-bar ties.

Verification: core sustained-audio and partition equality, clipping,
schema migrations, MIDI note-off timing and native UI drawing, moving,
resizing, deleting and playlist assignments. Full 96-test Linux
suite passed before final playlist and width polish; focused composer
tests and installed-binary fixture passed afterward. Actual themed OBS
frontend probe passed 7/7, screenshot inspected. No theme changes,
new runtime dependencies or unrelated changes committed.

## Chord stacks and swing

The piano roll Chord selector places single notes, fifths, major,
minor, sus2, sus4, diminished and augmented stacks. Each stack shares
one root, velocity and gate. Move or resize any displayed member to
edit the stack. The same native chip instance plays its available
pitched voices; the first/last playable chord changes the track's
voice mode and requires a new playback start after Save. Existing
mono songs keep their original voice mode. Bass Finger, sample
channels, reserved-channel noise patches on console/PSG chips and
named Game Boy wavetable patches play the root only; TIA plays at most
two pitches. Pitches above
127 are omitted, not wrapped. This is not a free polyphonic note
event editor.

Swing 0–100% delays alternating sixteenth onsets by up to half a
step. Gate boundaries interpolate inside the altered step lengths;
bar endpoints and tempo remain unchanged. Live rendering and MIDI
export use the same 480 PPQN timing, and WAV uses the live player.
Schema 4 stores swing and chord shape; earlier schemas default to
zero swing and single notes. Changing swing requires restarting
playback after Save, like tempo.

Core tests compare simultaneous native YM2612 note-ons sample for
sample, check swung onsets, MIDI chord events and serialization, and
verify render partition equality. The real Qt/libobs fixture edits a
chord, saves swing, plays the pattern and checks audio output. Actual
themed OBS frontend probe passed 8/8 and screenshot inspected.
No physical audio listening or independent overlapping-note claim.

Full configured Linux suite 96/96 and installed composer fixture passed.

## Live channel mixer

The Mixer tab provides four instrument strips with level faders,
stereo balance (-100 to 100), Mute, Solo and post-mix stereo peak
meters. Level faders commit on release; pan and switches commit
immediately. Multiple solo channels can play together; mute takes
precedence over solo. Mixer edits save only the touched field to
the current source, leaving unrelated composition drafts unsaved.
The rack level still edits the draft; Save applies it without
restarting playback. External source changes require reload rather
than overwriting the accepted song.

The worker owns the instrument mix. Every voice advances even when
muted; gain and balance changes use a sample-counted 5 ms ramp.
Center balance leaves both stereo channels intact; hard balance
attenuates the opposite channel (no crossfeed or equal-power pan).
The meters measure the post-channel gain signal before the final
sum, show -60 to 0 dBFS, and decay between peaks. Meter values are
published through hyperdsp_composer_meter_v1, without GUI access
from the rendering worker. MIDI exports level and balance as CC7
and CC10 and omits inaudible tracks; WAV uses the actual mix.
Older song schemas default to center, unmuted and unsoloed.

Core tests verify live gain/balance, mute, solo, channel peaks and
serialization. The native OBS test verifies silence while muted,
restoration while the transport remains running, and no accidental
commit of unsaved notes. Actual themed OBS frontend probe 9/9
passed; screenshot inspected. Per-channel effect chains, sample
shaping, larger channel counts and independent OBS outputs remain
outstanding.

Full configured Linux suite 96/96 and installed composer fixture passed.

## Integrated sampler instrument

Click Edit beside a loaded WAV channel in the rack. The sampler
remains part of Song Composer, with no additional OBS source or
mandatory runtime. A worker decodes the actual local sample and
produces a bounded 512-bin stereo min/max waveform overview; drag
either trim marker or enter normalized 0–1000 positions. The
selected region is non-destructive. Follow piano roll pitch enables
chromatic playback relative to the chosen MIDI root; transpose is
available independently (-24 to +24 semitones). Reverse changes the
direction of sample playback. Playback uses fractional linear interpolation for transposition;
**Duration (pitch preserved)** independently prepares the selected
trim at 50–200% using the same DSPark offline phase vocoder as
Sound Pad. Default 100% uses the original path. Note pitch and
transpose still change playback speed; stretch is not a continuous
warp or bandlimited pitch converter.

Follow note length enables gate-controlled playback and release.
Loop repeats the trimmed region while the gate or release is active;
the sample can wrap discontinuously (no loop crossfade or separate
loop points yet). Attack, decay and release are 0–2000 ms, sustain
0–100%. Without Follow note length, the hit continues to the region
end and note-off is ignored. Each channel is monophonic, retrigger
replaces the previous hit, and natural sample end stops immediately.
Stop and song end panic the instrument. With pitch enabled, the rack
shows note names and MIDI export retains pitch rather than fixed C4.
WAV export follows the actual sampler. No arbitrary chord polyphony,
sample slicing, library browser or independent preview playback.

Apply to draft updates only the selected channel's sampler settings;
Save/Play or native OK commits the song. Changing sample controls requires a
player rebuild and stops playback on Save. Replacing the WAV resets
the sampler controls. The editor rejects a stale channel/path/settings
snapshot. Schema 6 stores bounded sampler controls; schema 1–5
load with original one-shot behavior. Schema 11 adds non-unity
sample duration; schemas 1–10 default to 100%. Songs with all
unity durations retain their previous schema selection. The
original WAV is unchanged. Preparation happens when the player
is constructed, on the existing worker (or offline export path),
not on note triggers. Each prepared track has a 16 MiB PCM
limit; transient decoder/vocoder scratch is excluded. Applying
settings follows existing draft/save semantics and stops playback.
No automatic BPM matching, seam preparation, independent clip grid
or live warping in Composer yet. No new external dependencies.

### Schema 11 sampler contract

The sampler settings array is track field index 7.

For schemas 6–10 it contains 12 entries:

    [start, end, root, tune, attack, decay, sustain, release,
     pitched, reverse, loop, gated]

Schema 11 appends duration:

    [start, end, root, tune, attack, decay, sustain, release,
     pitched, reverse, loop, gated, duration]

Duration is an integer percentage in the range 50–200. Older
schemas default to 100. A schema-11 song uses the later optional
track-field layout, including the CLAP descriptor, parameter and
state positions.

Emit schema 11 when any track has non-unity sample duration.
Otherwise retain the existing schema-selection rules.

The original-file trim is prepared before playback. Subsequent
chromatic pitch and transpose still affect playback rate.

Implementation: [sample instrument](../src/framework/dsp/sample_instrument.hpp),
[song model](../src/framework/dsp/song_composer.hpp),
[sampler editor](../src/ui/song_sampler_dialog.hpp), and
[shared stretch adapter](../src/framework/dsp/pad_stretch.cpp).

Core tests check exact reversed and trimmed PCM, octave-duration
conversion, buffer partition equality, loop sustain, ADSR release,
invalid ranges and schema-5 migration. Actual native OBS fixture
checks waveform loading, marker dragging, draft isolation, persisted
settings and sequenced audio. Isolated themed OBS frontend probe
passed 8/8; screenshot inspected. No physical listening or hosted
cross-platform qualification.

Full configured Linux suite 96/96 before final waveform contrast adjustment;
staged and installed native composer fixtures passed afterward.

At 6bc64b8, a trimmed 125 ms stereo sample at 150% duration
produced 9000 frames at 48 kHz and 82 positive pitch crossings.
The core test also verified exact buffer partition invariance,
song serialization, invalid-duration rejection and agreement
between sequenced playback and offline WAV export. The final
focused Composer/Sound Pad matrix passed 12/12, including the
native sampler editor's persisted duration setting.

The full configured regression and native non-Linux hosts have
not been qualified for that snapshot. Compound schema-11 cases
with all optional CLAP state combinations need dedicated tests.

See [DSPark integration](dspark-integration.md) and
[CI qualification](ci.md#sample-performance-qualification-2026-12-13).

## Native Properties integration

The Qt frontend recognizes OBSBasicProperties, matches its
localized title to an unambiguous source of the supported type,
and checks the native property view's source-specific hint before
mounting the editor in propertiesFrame. The native view and
unused preview are hidden, not destroyed. The sampler editor is
inline in the sequencer; the arrangement view is separate.
Native OK first validates and commits the editor draft, then
invokes the original OBS OK action. Native Cancel restores the
opening settings; Save and Play remain available for auditioning
while the window stays open. An open sampler must be applied or
canceled before OK. The original controls are restored when the
embedded panel is removed. The fallback Open button remains for
hosts with unsupported native layouts. Analysis and file dialogs
remain separate utilities. No dependency on Aftermarket and no
private OBS C++ headers or source changes. This host-layout
integration is qualified against the installed Linux OBS version,
not all future OBS/Qt versions.

Both source types share the deterministic
player and existing serialization. Sequencer exposes the
play_pattern action (loop pattern 1) and stop_song; the existing
composer play_song action is unchanged.

Native frontend regression fixture: tests/verify-song-frontend.cpp
is a test-only OBS module, compiled with Qt6Widgets and linked to
libobs and obs-frontend-api. Load it ONLY into an isolated, disposable
OBS profile with the HyperDSP module present. Set VISUAL_EVIDENCE to a
dedicated temporary directory; the fixture creates a short WAV, opens
the actual Properties windows, checks the native sequencer and
arrangement, inline sampler, OK draft commit, Cancel rollback and
UUID-based pattern transfer, saves screenshots and closes that OBS
instance. Check the log for COMPOSER_FRONTEND failures=0. It is
not installed into the normal OBS profile or run in the headless
CTest suite. The headless composer fixture also tests the separate
sequencer source's actual audio and action discovery.

Verification: configured Linux suite 96/96, native frontend 10/10, and installed libobs composer/sequencer fixture passed.

## Import music: MIDI and local audio transcription

In Song Composer, select **Import music**. Choose a local Standard MIDI File
and **Preview MIDI**, or select a recording, a trusted LLL.Sound
`sound-basic-pitch` executable, its local Basic Pitch ONNX model, a writable
scratch directory and the explicit CPU or CUDA hybrid mode. FFmpeg must be
available locally for audio decoding; CUDA hybrid requires a compatible
ONNX Runtime CUDA installation and CUDA/cuDNN libraries in the worker's
environment. No model is downloaded or activated automatically. The neural
model and runtime remain owned by Sound, not HyperDSP. See
[Sound's Basic Pitch utility](https://github.com/myrqyry/live-latent-lab.sound/blob/main/docs/basic-pitch.md)
for model provenance and worker build instructions (the Sound documentation
must be available in the corresponding local checkout until published).

Audio analysis runs in two sequential local processes (FFmpeg then Sound's
worker), outside audio and GUI processing callbacks. The scratch directory
is temporary, cancellation stops the current child, and five minutes is the
explicit operation deadline. Audio decoding is limited to local file/pipe
protocols; the native worker rejects recordings longer than 600 seconds.
Frame/onset thresholds and minimum note duration are adjustable; defaults
are the Sound worker defaults. CUDA hybrid is explicit, not an automatic
CPU retry.

Choose target BPM and examine the preview table. It reports every quantized
cell, input note count, bar count, retriggers and maximum onset/end timing
adjustment. **Replace draft** replaces the editable patterns, sketches,
arrangement, tempo and swing (swing becomes zero). Existing instruments
and mixer, including mute/solo settings, remain unchanged. **Save song**
or native OBS OK persists the draft using the existing conflict checks.
Cancel before Apply leaves the draft alone; preview does not change the
saved source. No file or song is overwritten by the transcription worker.

The import reads format 0/1 PPQN MIDI up to 4 MiB, 64 tracks and 4096 notes.
It uses the tempo map to convert to wall-clock note times, then quantizes
starts to sixteenths and end times to quarter-sixteenths at the chosen BPM.
It does not preserve MIDI program changes, controllers (including sustain),
pitch bends, variable tempo, or time-signature changes. Percussion-channel,
unpaired/zero-length or overlapping same-channel same-pitch notes, invalid
files and empty transcriptions are rejected.

The current sequencer model has eight unique one-bar patterns and four
independent monophonic lanes; import allocates each note to an available
pitched lane and rejects the whole preview if the passage cannot fit.
Unpitched sampler lanes are excluded. Sustained notes spanning bar
boundaries are split and retriggered; this is shown in the preview.
Notes are never silently dropped to make a passage fit. This is not a
general-purpose lossless MIDI or audio-to-score editor.

### Qualification (2026-12-08)

The Linux isolated build passed composer-core, song-midi-import and
song-import-obs. Real OBS Qt import exercised preview, cancel, replace
draft and explicit save. Native audio import used an actual 48 kHz stereo
recording, FFmpeg, the official Basic Pitch ONNX weights and Sound CPU
worker, with frame/onset thresholds 0.6/0.6: four input notes, three bars,
four retriggers and 36 ms maximum timing adjustment. All four pitches
were saved; instrument/mixer settings remained intact. The same original
MIDI fixture imported directly with 13 ms maximum timing adjustment.
Core tests cover malformed inputs, format 0/1, running status, tempo
changes, overflow and cross-bar splits. No live microphone tracking,
arbitrary polyphonic grid expansion, installed full-module or actual
CUDA-hybrid GUI qualification is claimed by this isolated build.

### Full-module CUDA import qualification (2026-12-09)

The optional Qt import device selector is covered by the real OBS
acceptance test. To exercise the actual hybrid path, set
`IMPORT_AUDIO_DEVICE=--cuda-hybrid` in addition to
`IMPORT_AUDIO_FIXTURE`, `IMPORT_AUDIO_WORKER`, `IMPORT_AUDIO_MODEL`
and `IMPORT_AUDIO_SCRATCH`, then run `verify-song-import-obs`
with the module path and module data directory. The worker must have
its compatible ONNX Runtime CUDA and cuDNN libraries available; a local
executable launcher using exec to run the trusted worker can supply
those libraries without modifying OBS's environment. For a profiling
receipt, set `SOUND_BASIC_PITCH_PROFILE` to a local output prefix.

The full configured Linux package (Clock Sync, Retro Speech, Qt
editors, ALSA, Opus Lab and existing LV2 support) passed the packaged
module's real hybrid audio-import test. All four expected notes were
saved with the original mixer/instruments. The real ONNX Runtime
profile recorded 964 CUDA and 20 CPU node executions, including 128
CUDA convolutions. This is explicit hybrid execution, not GPU-only
qualification. The earlier composition capacity and retrigger
limitations still apply.
