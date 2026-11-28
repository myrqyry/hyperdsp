# HyperDSP Vocoder

A classic channel vocoder audio filter, separate from the Retro Speech
audio input. Add it to a microphone, media source, or HyperDSP Retro Speech
source. The input is the modulator; the internal oscillator/noise source is
the carrier. Parallel analysis and synthesis banks transfer the input's
time-varying spectral envelope onto the independent excitation.

## Controls

- Carrier: saw (classic robot), pulse (hollow), triangle (soft), or noise
  (whisper). Oscillator frequency 40–400 Hz. Saw and pulse use polyBLEP
  edge correction; triangle is a simple waveform. Noise blend 0–1.
- 4–32 logarithmically spaced bands, analysis low 60–1000 Hz and high
  1500–12000 Hz (bounded by actual Nyquist), width 0.5–2.
- Synthesis formant shift -12 to +12 semitones shifts the synthesis-bank
  center frequencies without transposing the carrier fundamental.
- Attack 1–100 ms, release 5–1000 ms (one-pole envelope time constants).
- Envelope sensitivity 0.1–16, wet mix 0–1, wet gain -24 to +12 dB.
  High sensitivity and output gain can exceed unity; use appropriate
  gain staging or a downstream limiter.

All controls are native OBS properties and remain visible. Start with a
saw carrier at 110 Hz, 16 bands, 5 ms attack and 80 ms release. Use noise
blend to add broadband excitation for consonants. The carrier is shared,
but analysis envelopes and both filter-bank histories are independent for
each channel. Silence decays according to release and filter ringing.

## Musical pitch control

Choose **Carrier pitch mode**:
- Fixed carrier note: use the manually set frequency (40–400 Hz).
- Follow voice pitch: track the fundamental of a monophonic voice.
- Snap voice pitch to scale: choose the nearest allowed equal-tempered
  note in logarithmic pitch (cents), not linear frequency.

Select any of the twelve root notes and chromatic, major, natural minor,
major pentatonic or minor pentatonic scales. Reference A4 is adjustable
from 415–466 Hz. Correction strength interpolates in semitones from
detected pitch (0) to fully snapped pitch (1). Transition time (0–200 ms)
controls the linear carrier-frequency ramp; zero changes the frequency
immediately at each new estimate while preserving oscillator phase.
Noise carrier is unpitched. These controls tune the internal carrier,
not the dry voice, and are not a standalone pitch-correction effect.

A bounded YIN-style estimator uses a low-pass filtered, decimated input
at approximately 8 kHz, 256-sample comparison window, search lags for
roughly 60–500 Hz and a 10 ms estimation hop. Initial estimates require
roughly 50–60 ms of history (depending on sample rate). No lookahead
audio buffer is added; pitch tracking itself has response lag. The
first audio channel supplies the shared pitch; other channels retain
independent analysis envelopes. Unvoiced/low-confidence estimates hold
the previous carrier pitch, or the fixed-note setting before the first
valid estimate. Noise blend remains manually adjustable; optional automatic consonant excitation operates independently of pitch tracking. This is a monophonic estimator, not
polyphonic note recognition; real vocals, octave errors and jitter
near note boundaries still require listening qualification.

### Custom notes and pitch feedback

Select **Custom notes (absolute)** in Allowed notes and enable any
combination of the twelve pitch classes in the Custom notes group.
This selection is absolute (the root selector does not transpose it).
It applies to nearest-note correction and scale-step harmonies. An
empty selection falls back to all twelve chromatic notes, as indicated
in the group label. Existing scale presets and fixed/free-following
modes remain available.

**Refresh current pitch** in the native properties reads the latest
audio-thread measurement: detected note, target note and actual carrier
frequency before vibrato. Fixed mode explicitly reports no tracking;
noise-only carriers are unpitched. The underlying bounded, nonblocking
snapshot is also available via the versioned OBS procedure
hyperdsp_vocoder_pitch_v1 (available, voiced, pitched, detected_hz,
target_hz, carrier_hz). Measurements expire after 250 ms without new
processed audio. The native label updates on refresh or property reopening.
In Qt-enabled builds, **Open live pitch keyboard** opens a separate
native, nonmodal note editor and monitor. It polls the same measured
snapshot every 50 ms while visible. Detected, target and current
carrier values appear in Hz and musical note names, with Input/Target
markers on the corresponding note keys. Checkable native buttons inherit
the host's theme, spacing and control sizes; the check mark explicitly
indicates enabled notes. Editing a preset's keys switches to Custom,
starting from that preset's effective pitch classes. A single window
per filter uses a weak reference, closes on source removal, stops
polling while hidden, and clears readings when audio stops or the
filter is disabled. This is a monitor of applied DSP, not a piano
instrument or a simulated signal display.

## Musical harmonies and vibrato

Two additional oscillator voices can each be set to -24 to +24
semitones relative to the main carrier, with independent levels 0–1.
Levels default to zero, preserving the earlier sound. Try an octave
below (-12) and a fifth above (+7) for a layered computer choir.
The carrier sum is normalized by the total voice weight. Select **Harmony tuning** to switch between fixed semitone intervals
and scale-aware steps. In scale mode each voice counts allowed notes
above or below the closest scale anchor, then applies that interval
to the main carrier (preserving any intentional base detuning).
For example, +2 steps above A in C major gives C, while +2 in A
major gives C-sharp. Both voices have independently adjustable
-14 to +14 steps. The base carrier still obeys its selected pitch mode.
The existing semitone settings remain available and unchanged. Vibrato
rate (0.1–12 Hz) and depth (0–200 cents) affect all pitched carrier
voices, after pitch correction. Depth defaults to zero. The noise-only
carrier remains unpitched. Interval ratios, levels and vibrato controls
ramp over 10 ms; oscillator phases are independent.

Core tests measure additional octave/fifth components, a vibrato
sideband and packet-partition invariance with harmonies enabled.
Scale harmony tests verify signed steps, octave crossing, and measured
C versus C-sharp output for two keys using the same carrier note.
No claim of independent vocal pitch shifting, MIDI-controlled chords
or listening qualification.

## Automatic consonant excitation

Automatic consonant excitation (0–1, default off) blends broadband
noise into the internal carrier when the input contains predominantly
high-frequency energy. Unlike the constant noise blend, this lets
low-frequency voiced sounds retain their harmonic carrier while
bright consonant-like sounds receive a noisier excitation.

The high-frequency ratio threshold (0.1–0.8), attack (1–30 ms) and
release (5–200 ms) are independently adjustable. The detector splits
each channel using a 1.5 kHz one-pole lowpass and its residual, smooths
the two energies over 5 ms, and maps the high-energy share from the
threshold to threshold + 0.30. A small silence gate suppresses the
detector in silence. Detection is independent of carrier pitch mode;
the channel envelopes and adaptive blend are independent, with a
shared noise generator. A noise-only carrier is already unpitched.
The default zero amount preserves the previous sound.

This is a spectral heuristic, not automatic phoneme recognition.
Bright pitched material may also activate it. The live pitch window
displays the maximum adaptive blend across active channels; a
versioned hyperdsp_vocoder_excitation_v1 procedure provides available
and consonant_mix with the same 250 ms freshness window. This value
describes the additional adaptive blend, not total noise or measured
speech intelligibility.

Core regression: synthetic 200 Hz vowel followed by high-passed noise
and silence. Vowel energy changed from 707.456 to 703.162; broadband
nonperiodic energy increased from 0.0204229 to 4.55464. Packet partition
invariance, silent channel isolation and decay passed. Actual libobs
test reports adaptive mix 0.999997 for 5 kHz, approximately zero for
200 Hz and zero for silence. Qt monitor updates and disabled clearing
are verified. Real speech intelligibility and dedicated profiling
remain unqualified.

## Implementation and scope

Double cascaded state-variable bandpass filters for analysis and synthesis,
full-wave envelope detection, fixed-size per-channel state. Coefficients
are designed on the control path and published via the existing bounded
RealtimeHandoff. Ordinary sensitivity, pitch, noise, wet and gain edits
ramp over 10 ms; structural band, shift or sample-rate edits reset the
bank history. Carrier waveform changes are discrete. No allocation,
source lookup or processing mutex in the filter's sample loop; dedicated
timing/allocator qualification remains open. This is not a phase vocoder
or an exact reproduction of a specific hardware instrument.

An independently routed external PCM carrier, more precise voiced/unvoiced classification,
per-band controls/meters, MIDI-controlled polyphony, and graph-node integration are
future work. The existing scalar sidechain receiver is not a substitute
for a sample-rate carrier. Native UI inherits the host; desktop appearance
and listening quality still need hands-on qualification.

## Verification

The core regression measures frequency-selective modulation with a
100 Hz harmonic carrier: 500 Hz input favors the 500 Hz harmonic over
2000 Hz by over 37:1; 2000 Hz input favors 2000 Hz over 500 Hz by over
50:1. Output is partition-invariant, the silent stereo channel remains
zero, dry mix preserves the input, and silence decays below the tested
tail-energy threshold. Actual libobs capture verifies 48000 frames of
processed input, nonzero altered waveform, dry recovery, finite output
and channel isolation. The local optional SAM-enabled build additionally
passes Retro Speech replay through the actual vocoder filter, capturing
35237 frames, 21593 nonzero and zero invalid. This is measured signal
behavior, not a subjective intelligibility assessment.

Pitch regression independently enumerates all twelve keys and five
scales across four octaves on both sides of semitone boundaries (5760
cases). Harmonic-rich inputs at 224, 110 and 350 Hz yielded estimates
224.046, 110.003 and 350.227 Hz. Silence and deterministic broadband
noise were rejected; 8, 44.1, 48, 96 and 192 kHz test inputs passed.
Core output tests verify fixed, follow, partial and full correction,
partition invariance, and actual libobs output at 220 Hz from a 224 Hz
input. No claim of subjective voice quality or hard real-time profiling.
