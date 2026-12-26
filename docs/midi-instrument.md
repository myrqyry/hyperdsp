# HyperDSP MIDI Instrument / Chip Lab

Native OBS audio source, separate from Retro Speech, Retro Space
and filters. Built-in Bass Finger, Chip Lab and impulse exciter engines
share the instrument backend interface with optional FluidSynth 2.x
SoundFont and Linux CLAP instruments. The interface owns MIDI dispatch,
stereo rendering and panic; a single source worker owns each synthesizer
and its local input port.

## Runtime setup

The source is always included in HyperDSP. New sources default to built-in Bass Finger, requiring no external bank or runtime. For the optional SoundFont engine, install FluidSynth 2.x separately
using the instructions in [Runtime setup](runtime-setup.md). On Linux, ALSA
input is available when the build has the system ALSA development SDK.
No SoundFonts, ROMs or runtime libraries are bundled.

Developers can exercise the real runtime with a local General MIDI SoundFont:

    cmake -S . -B build -DHYPERDSP_TEST_EXTERNAL_RUNTIMES=ON \
        -DHYPERDSP_TEST_SOUNDFONT=/path/to/local/GM.sf2
    cmake --build build -j
    xvfb-run -a ctest --test-dir build -R '^instrument-' --output-on-failure

These flags select additional tests, not different product features.

## Use

Add **HyperDSP MIDI Instrument / Chip Lab** to an active OBS scene.
For SoundFont playback, select the SoundFont engine and a trusted local SF2/SF3 bank; the worker loads it with a 512 MiB
file-size cap, 16 MIDI channels, 128 voices, stereo output and one
FluidSynth CPU core. Supported host sample rates are 8–96 kHz. Impulse and CLAP rendering accepts 8–192 kHz when the backend supports it. The
Audition button plays middle C on the current channel-1 program for
approximately 400 ms; All sounds off releases all channels and sustain.
Use Refresh status to see the loaded/failed state.

On Linux, enable local ALSA MIDI input explicitly. The source creates
its own writable sequencer port, named HyperDSP MIDI Instrument: MIDI In.
No existing clients, system routing or sound devices are changed. Connect
a controller or sequencer to that port via the user's preferred patchbay
or aconnect. Port numbers are session-local and change on reload; use
the displayed client:port. No automatic connection, audio-device playback,
or external network connection is created. Input is discarded while
inactive or disabled. Removal closes the port. Only the source worker
calls the backend or emits stereo audio to OBS.

## Shared control contract

The source procedure handler exposes:
- hyperdsp_instrument_status_v1(out bool ready, out string status,
  out int midi_client, out int midi_port). -1 denotes no ALSA port.
- hyperdsp_instrument_midi_v1(int status, int data1, int data2,
  out bool accepted). Raw MIDI channel-voice messages only: note on/off
  (including velocity-zero off), poly/channel pressure, controller,
  program, and pitch bend. Bank select uses CC0/32. 0–127 data bytes;
  status 0x80–0xEF. Accepted means enqueued, not successful synthesis.
- hyperdsp_instrument_notes_v1(out string velocities): 256 hexadecimal characters encoding 128 note velocities, maximum across MIDI channels; a read-only delivered-note snapshot, not a voice/envelope measurement.
- mqr_source_actions_v1 / mqr_source_action_v1 with audition and panic
  actions, matching the existing Aftermarket/Timeline discovery contract.

The bounded, externally serialized 512-message queue discards pending
events and requests panic on overflow. No arbitrary SysEx, system-common
or MIDI-file parsing in this version. Events are applied on worker
render-block boundaries (nominal 10 ms), not a sample-accurate scheduler.
The output timestamp advances by rendered sample count. On a short worker
stall the clock re-anchors without replaying missed packets or clearing
held notes. A stall at least 100 ms past the next block deadline still
requests panic.
Stereo output is finite checked and clipped to ±1. Disabled/inactive
sources reject control-note admissions and clear pending notes. Synth
gain or bank/port settings changes reload the engine; a failed load
stops the old engine, clears readiness and requires a valid new selection.
Panic silences voices but existing effect tails may decay briefly.
Audition uses channel 1 / note 60 and can interrupt that same note.

## Evidence — 2026-12-05

Linux Mint, OBS 32 local SDK, FluidSynth 2.3.4, TimGM6mb.sf2:
- Actual backend rendering energies: piano 6.18027, lead 29.7098,
  percussion 7.92025. Post-panic steady tail energy 2.8512e-9.
  Valid channel messages, invalid data/SysEx rejection, missing file,
  bounded FIFO and overflow panic verified.
- Real OBS source capture: procedure-driven note RMS .0266491,
  actual ALSA sequencer event RMS .0245676, audition .0266659,
  post-panic silence 4.66e-7.
- Disable rejects notes and audition; re-enable has no stuck voice
  (RMS 4.17e-7), subsequent audition .0265597. Invalid SoundFont
  replacement yields no audio; valid replacement restores .0119767.
- Initial real OBS regression failed because activation callbacks did
  not run in the headless fixture. Source now checks actual active,
  enabled and removed state, following Retro Speech's lifecycle pattern.

These are synthetic note tests, not a physical keyboard, timing/latency
audit, arbitrary SoundFont parser safety, concurrent-source stress or
cross-platform qualification. No system installation or live desktop
OBS changes. FluidSynth is LGPL-2.1-or-later; SoundFont asset licensing
and binary distribution requirements need review before release.

Next: live gain changes without resetting notes, patch/bank browser,
sample-offset scheduling, MIDI files, transport abstraction and physical
controller qualification. Then add EmuSC (user-supplied ROM), other
hardware backends and SpectMorph independently.

## Bass Finger

Select **Bass Finger (procedural electric bass)** in the same source. The
shared worker, MIDI input, source procedures and audition/panic controls
remain unchanged. See [Bass Finger](bass-finger.md) for the nine presets,
parameters, MIDI semantics and limitations.

## CLAP synthesizers (Linux)

Choose **CLAP synthesizer** in the Engine dropdown, then select a compatible
instrument from the catalog. Use **Scan CLAP**; the local list refreshes automatically on completion. **Reload instruments** remains available for manual refresh. Only scanned path/descriptor identities are
admitted; a missing or incompatible selection stops preparation and reports
an error. Retry instrument reopens the configured backend without changing
the source settings. The source currently uses the plugin's default patch;
the sequencer/composer Patch editor and preset library remain separate.

The same worker, MIDI queue, keyboard, audition/panic actions, source
procedure and optional ALSA port are reused. Plugins exposing MIDI 1
receive channel-voice MIDI (notes, velocity, CC, pressure, program and
pitch bend); their individual interpretation is plugin-defined. Native
CLAP-only note inputs receive note-on/off and reject unsupported controller
messages at the source procedure boundary. No SysEx, MIDI 2, plugin note
output, external recording into song patterns or sample-offset scheduling
is added. Host panic clears pending events, calls reset and queues explicit
held-note releases, sustain-off, all-notes-off and all-sounds-off for MIDI
plugins, or a wildcard CLAP note choke for native note ports. This fixes
plugins such as Nekobi whose reset alone did not clear held audio. Sound
edits preserve an already-open ALSA subscription. Processing errors stop
the backend and report Retry rather than continuing a faulty instance.

The existing supported instrument layout remains zero audio inputs, one
mono/stereo output bus, one compatible note port and zero reported
latency. Native code runs inside OBS, not a sandbox. See
[CLAP qualification](clap-qualification.md).


## MIDI Keyboard video source

Add **HyperDSP MIDI Keyboard** as a separate OBS source, then select
an existing MIDI Instrument / Chip Lab by name. The link is stored by
source UUID. Use OBS Interact to play with the mouse or drag across keys;
release, focus loss, hide, deactivate or changing the target releases
the held note. Set starting octave, octave count, height, MIDI channel,
velocity and key colors in source properties. The video-only source
does not duplicate the linked instrument's audio.

The target must be active and ready. The source uses native OBS graphics
and interaction callbacks, independent of the optional Qt editor.
Choose a separate MIDI channel if other controllers play overlapping
notes. The keyboard mirrors delivered
MIDI note activity across channels, not the synth's amplitude envelope,
sustain pedal tail or exact voice allocation. Instrument audio remains
on its existing worker. The bounded read-only
`hyperdsp_instrument_notes_v1` procedure returns 128 velocities as
256 hexadecimal characters. No browser or external service is required.

Source ID: `hyperdsp_midi_keyboard`. Its ordinary OBS settings are:

| Key | Default | Accepted values |
|---|---|---|
| `target_uuid` | Empty | UUID of a MIDI Instrument / Chip Lab source |
| `octave` | 4 (C4, MIDI 60) | -1–8 |
| `octaves` | 2 | 1–5, capped at 9 minus starting octave |
| `height` | 160 | 80–400 pixels |
| `channel` | 1 | 1–16 |
| `velocity` | 100 | 1–127 |
| `white` | `0xfff4f4f4` | OBS color integer |
| `black` | `0xff292929` | OBS color integer |
| `highlight` | `0xffc58548` | OBS color integer |

Key colors are opaque. Width is 420 pixels per effective octave
(default 840); OBS scene transforms scale the video independently.
Clicking or dragging plays one mouse-held note at a time; external MIDI
can highlight multiple notes. If the target is unavailable, the keyboard
shows idle keys and does not emit audio.

Linux verification: actual OBS source interaction, audio capture, focus
release and OpenGL texture readback of idle and active keys passed.
The installed package passed the same fixture. Other platforms and
physical MIDI controllers were not separately qualified in this change.
