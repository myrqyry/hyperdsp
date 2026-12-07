# Song Composer

Add a **HyperDSP Song Composer** audio source to an OBS scene and
choose **Open song composer** in its properties. The separate
source does not replace MIDI Instrument / Chip Lab. The editor
requires the existing native Qt frontend; the playback core and
source actions also work without it.

## Pattern-first workflow

- Choose an engine and preset for each of the four channel-rack
  rows, and set its level (zero mutes). All 36 native chip modes
  and six Bass Finger presets are available. Each track uses a
  separate monophonic instrument instance.
- Select one of eight patterns. Set the paint note (MIDI number)
  and velocity, then click steps to add notes; click an active
  step to erase it. Each step displays its note name. Four groups
  of four sixteenths form one 4/4 bar. Copy/Paste replaces the
  selected draft pattern with a copied pattern; Clear affects
  that draft only.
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
  Saving a changed song stops playback; play again to audition it.

## Audio and storage contract

The source owns one rendering worker, with four independent native
chip/Bass Finger engines. It emits stereo planar audio through OBS,
so normal OBS routing, mixing, monitoring and filters apply to the
mixed source. Rational frame boundaries schedule sixteenth notes
and fixed 75% gates inside audio blocks, independent of Qt timer
timing. The UI polls transport state rather than driving the clock.
A scheduling overrun beyond two blocks stops playback and reanchors
timestamps rather than playing a burst of overdue notes.

The bounded schema-1 JSON song setting stores tempo, track engine,
preset and level, 8 x 4 x 16 pitch/velocity cells, and the 32-bar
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

This is a first usable pattern/song composer, not a full DAW.
Four fixed tracks, eight fixed one-bar patterns, one pattern per
bar, one note per track/step, fixed gate, internal clock and preset
instruments only. No sample/drum-file loader, SoundFont track,
piano roll, chord editor, swing, variable note lengths, MIDI
recording/export, per-track OBS outputs, independent custom chip
patch editor integration or Timeline synchronization. Chip noise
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
