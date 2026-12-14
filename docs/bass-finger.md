# Bass Finger

Use **HyperDSP MIDI Instrument / Chip Lab** and select **Bass Finger
(procedural electric bass)**. This is the AUDIO_DSP BassFingerVoice
from the existing pinned MIT dependency, not a SoundFont or hardware
emulator. The stable engine ID is 1000, outside the current chip IDs.
Existing explicit saved chip engines and presets remain unchanged. Bass Finger is the default for new MIDI Instrument sources. Enable Show advanced preset overrides to reveal the groups below; labels show the selected recipe values without materializing overrides.

Six original recipe presets: Finger Bass, Round Sub, Pick Attack,
Warm Motown, Driven Bass and Soft Fretless. Three additional recipes append Palm Mute Thump, Slap Clank and Synth Sub Lock without renumbering the original six. Names describe intended
timbres, not measured instrument replicas. The synth uses a triangle
and a sine sub one octave lower, dynamic low-pass filtering, ADSR,
compression, three EQ bands and deterministic finger noise/humanization.

The **String character**, **Amplitude envelope**, **Dynamics & drive**
and **Tone EQ** groups expose tone, attack (0.5–40 ms), release
(10–400 ms), velocity sensitivity, compression, drive, three EQ bands,
finger noise and humanization. Normalized EQ values 0–1 map to
-12 to +12 dB (0.5 is flat). Use -1 to inherit the selected recipe.
Explicit overrides apply to all programs. Attack/decay/sustain are
otherwise the upstream envelope model (decay 85 ms, sustain 0.72).
The source gain is shared with the other synth engines.

## MIDI behavior

Monophonic across all 16 logical channels, with last-note priority.
Held notes resume when the newer note is released; overlapping notes
use legato (the amplitude envelope is not retriggered). Repeated
note-on of the current key retriggers. Channel sustain holds released
keys until pedal-up. MIDI Program Change modulo six selects the
program for subsequent notes on that channel. A selected key retains
its program while held. Pitch bend is +/-2 semitones without envelope
retriggering. Channel volume (CC7), expression (CC11), sustain (CC64),
All Sound Off (CC120), All Notes Off (CC123), and the shared panic
and audition procedures are supported. All Notes Off releases the
channel's held/sustained keys; All Sound Off immediately resets the
sounding voice when it belongs to that channel. No polyphony, MIDI
aftertouch, pan, pitch glide or physical string model. The output is
mono duplicated to stereo. Ordinary OBS property edits replace the
synth and release held notes, but preserve a healthy enabled ALSA port.

Use either local ALSA input or Aftermarket controller routing, not
both for the same keyboard. No scene collection or controller mapping
changes needed when switching an existing instrument.

## Evidence

Standalone core: nine presets at each of 8, 44.1, 48 and 96 kHz,
constructor and Program Change exact sample parity with 1/317-sample
partitions, nonzero finite output, distinct preset waveforms, register
override effect, sustain/release, panic, channel isolation, note
priority, octave/sub frequencies, pitch bend and CC mute/recovery.
The same core passes ASan/UBSan. Native OBS verifies visible properties,
all six programs, actual audio, panic, Program Change and audition.
The initial OBS test's clean/driven RMS difference was below its
threshold despite distinct waveforms; use clean/sub for measurable
RMS distinction instead, and compare full waveforms in the core.

Optional Linux hardware-environment fixture:
compile tests/verify-bass-obs.cpp with HYPERDSP_VERIFY_BASS_ALSA
and link libobs and libasound. Actual virtual ALSA sender test
passes preserved endpoint across a drive edit and Bass Finger ->
YM2612 -> Bass Finger. Physical controller/listening and cross-platform
qualification remain open. No claim of sample-accurate MIDI or
gapless property automation.

The final Linux suite passed 90/90 in one invocation, including the
existing chip-obs panic test. This does not explain the intermittent
SID failure recorded in amplifier qualification. Installed package
license, provenance and dependencies verified; installed binary also
passed the native OBS/ALSA fixture. Rollback copy retained and existing
speech assets preserved. OBS requires restart.
