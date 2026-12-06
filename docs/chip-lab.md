# HyperDSP Chip Lab

Built into the existing **HyperDSP MIDI Instrument / Chip Lab** source.
Choose a synthesis engine in its OBS properties. Existing saved source ID
`hyperdsp_midi_instrument` and default SoundFont behavior are unchanged.
The three chip engines need no external runtime, ROM, network or SoundFont.

| Engine | Hardware model | Native clock | Native sample rate (integer) | Voices |
|---|---|---:|---:|---:|
| YM2612 | Genesis/Mega Drive FM | 7,670,454 Hz | 53,267 Hz | 6 four-operator |
| YM2151 | Arcade OPM FM | 3,579,545 Hz | 55,930 Hz | 8 four-operator |
| YMF262 | OPL3 FM | 14,318,180 Hz | 49,715 Hz | 18 two-operator |

The source actually drives the pinned BSD-3-Clause ymfm emulation cores
with register writes, native-rate sample generation and chip-specific
pitch quantization. No generalized oscillator or bitcrusher substitutes
for chip synthesis. A precomputed 64-tap windowed-sinc interpolator
converts native audio to the host rate (8–96 kHz); DC removal at 10 Hz
and output gain/clipping are explicit post-chip processing.
The YM2612 core models its DAC discontinuity and the YM2151 core models
external DAC precision. This is emulator-based synthesis, not independent
measurement of physical chip output or exact bus-cycle timing.

## Playing

Select Sine, FM Bass, FM Bell or FM Lead. These are original register
patches, not commercial preset banks. MIDI program changes map modulo
four; the initial preset applies to all 16 logical MIDI channels.
Use the existing OBS MIDI procedures, Audition, Panic and optional ALSA
input. Note-on/off, velocity, 2-semitone pitch bend, sustain, volume,
expression, coarse hardware pan (left/both/right), and channel note-off
controls are supported. Voices share one physical chip's channels.
The allocator prefers unused channels, then released/oldest channels.
A new note may truncate a release tail; the chip voice count is finite.
Chip pitch range is hardware-limited; out-of-range pitches clamp to
the representable register range.

The same worker-owned lifecycle, bounded MIDI FIFO and 10 ms event
quantization as SoundFont mode apply. Engine/preset/gain changes currently
rebuild the instrument; automation of individual operators is not yet
implemented. The adapter does not emulate the complete console or board:
no external PCM/DAC data, timer-driven CSM/IRQ, OPL3 four-operator pair
mode, percussion mode, custom register editor or Furnace module loader.
The chip cores provide those lower-level capabilities where applicable,
but they are not exposed as supported features yet.

## Evidence

Pinned source revision 81aec25ccbb98f4873a255f7551ac4dadac59b4a.
The core fixture measures a 440 Hz note, pitch bend, sustain, program
selection, polyphony/stealing and panic. 1- versus 317-sample rendering
partitions give identical output. Tests exercise 44.1, 48 and 96 kHz. A4 measured 440.012 Hz for all three.
Repeated key-on originally failed to reset phase; clocking the off state
before asserting the new key-on fixed it (waveform correlation with the
initial note: .999856/.998792/.999991). All 12 chip/preset combinations
produce audio; left/right hardware panning and ordinary note-off decay
are verified. The core fixture also passed ASan/UBSan.
The native OBS fixture selects all three engines in one source, using
an exclusive empty external runtime root, and captures actual MIDI and
audition audio and post-panic silence. The SoundFont backend also passed
its existing procedure/ALSA, disable/re-enable and invalid-bank recovery
regression using this same module. Staged install contains both ymfm notices.

Build normally; run `xvfb-run -a ctest --test-dir build -R '^chip-'`.
No special product flag. Source and binary license notices preserved.

## Next

Add editable chip-native operator parameters and patch serialization,
tracker-style per-note macros and pitch sequences, register telemetry,
multi-chip layering, more licensed chip cores, and a separate Furnace
module playback path. Keep the same instrument worker and distribution
policy. Verify actual musical output rather than only core compilation.
