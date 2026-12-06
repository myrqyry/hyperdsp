# HyperDSP Chip Lab

Built into the existing **HyperDSP MIDI Instrument / Chip Lab** source.
Choose a synthesis engine in its OBS properties. Existing saved source ID
`hyperdsp_midi_instrument` and default SoundFont behavior are unchanged.
The twenty chip engines need no external runtime, ROM, network or SoundFont.

| Engine | Hardware model / exposed section | Native output rate | Voices |
|---|---|---:|---:|
| YM2612 | Genesis/Mega Drive OPN2 FM | 53,267 Hz | 6 |
| YM2151 | Arcade OPM FM | 55,930 Hz | 8 |
| YMF262 | OPL3 FM | 49,715 Hz | 18 |
| YM3438 | CMOS OPN2 FM | 53,267 Hz | 6 |
| YMF276 | OPN2C FM | 53,267 Hz | 6 |
| YM2164 | OPP FM | 55,930 Hz | 8 |
| YM3526 | OPL FM, mono | 49,715 Hz | 9 |
| YM3812 | OPL2 FM, mono | 49,715 Hz | 9 |
| Y8950 | MSX-AUDIO FM, mono | 49,715 Hz | 9 |
| YMF289B | OPL3-L FM | 49,715 Hz | 18 |
| YM2203 | OPN FM, mono | 166,666 Hz | 3 |
| YM2608 | OPNA FM | 166,666 Hz | 6 |
| YM2610 | OPNB FM | 55,555 Hz | 4 |
| YM2610B | OPNB2 FM | 55,555 Hz | 6 |
| YMF288 | OPN3 FM | 55,555 Hz | 6 |
| YM2149 | SSG/PSG tone and shared noise, mono | 250,000 Hz | 3 |
| SN76489 | PSG tone and noise, mono | 223,721 Hz | 3 + noise |
| NES 2A03 | Pulse x2, triangle, noise, mono | 48 kHz Blip intermediate | 3 + noise |
| Game Boy DMG | Pulse x2, wavetable, noise | 48 kHz Blip intermediate | 3 + noise |
| PC Engine HuC6280 | Wavetable and noise | 48 kHz Blip intermediate | 5 + noise |

OPN2-family models use 7,670,454 Hz master clock; OPM/OPP and
OPL/OPL2/Y8950 use 3,579,545 Hz; OPL3/OPL3-L use 14,318,180 Hz;
YM2203 uses 4 MHz; OPNA/OPNB/OPN3 use 8 MHz. The OPN/OPNA adapter
uses the minimum ymfm output fidelity mode (3 output samples per FM
tick), so note retrigger waits for the FM tick. YM2149 uses the ymfm
SSG engine clocked at a 2 MHz input / 8. SN76489 uses the actual MIT
emu76489 core with 3,579,545 Hz input / 16 and its quality mode.
The three console adapters use Game Music Emu's cycle-clocked APU cores
at NTSC NES 1,789,773 Hz, DMG 4,194,304 Hz, and HuC6280 7,159,090 Hz
respectively. Blip_Buffer renders band-limited 48 kHz intermediate
samples; the existing shared sinc adapter converts to the OBS rate.
These intermediate sample rates are not chip clocks. All direct
native rates are integer approximations of the nominal clock ratios.
Mono hardware is duplicated to stereo; hardware pan applies to stereo FM, Game Boy and PC Engine engines. OPL3 and OPL3-L currently expose two-operator voices.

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

Select Sine, FM Bass, FM Bell or FM Lead on FM engines. PSG modes use
pulse, level variants and (YM2149) tone/noise combination presets.
MIDI channel 10 triggers shared noise on YM2149 or the separate noise
voice on SN76489; other channels use the tone voices. Noise rate is
register-quantized, not a melodic oscillator. YM2149 noise period is shared
across its channels; SN76489 has three tone voices and one noise voice. These are original register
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
no external PCM/DAC data, OPNA/OPNB SSG or ADPCM sections exposed in
those FM modes, timer-driven CSM/IRQ, OPL3 four-operator pair
mode, percussion mode, custom register editor or Furnace module loader.
The chip cores provide those lower-level capabilities where applicable,
but they are not exposed as supported features yet.

## Evidence

Pinned source revisions: ymfm 81aec25ccbb98f4873a255f7551ac4dadac59b4a;
emu76489 bf4ac14ac580d6276341b3b821636d2c1d1b3c52.
The core fixture measures a 440 Hz note, pitch bend, sustain, program
selection, polyphony/stealing and panic. 1- versus 317-sample rendering
partitions give identical output. Tests exercise 44.1, 48 and 96 kHz. A4 measured 440.012 Hz for all three.
Repeated key-on originally failed to reset phase; clocking the off state
before asserting the new key-on fixed it (waveform correlation with the
initial note: .999856/.998792/.999991). All 60 FM chip/preset combinations
produce audio; left/right hardware panning and ordinary note-off decay
are verified. The original three-chip core fixture passed ASan/UBSan;
expanded qualification is recorded below.
The native OBS fixture selects all seventeen engines in one source, using
an exclusive empty external runtime root, and captures actual MIDI and
audition audio and post-panic silence. The SoundFont backend also passed
its existing procedure/ALSA, disable/re-enable and invalid-bank recovery
regression using this same module. Staged install contains both ymfm notices.

Build normally; run `xvfb-run -a ctest --test-dir build -R '^chip-'`.
No special product flag. Source and binary license notices preserved.

## Console-chip controls

MIDI channel 10 is routed to a dedicated hardware noise voice. Other
channels allocate the available melodic slots in order. NES has two
pulse voices and fixed triangle; its DMC sample player is not exposed.
Game Boy has two pulse voices and a programmable 32-sample, 4-bit
wave channel. PC Engine has five melodic 32-sample, 5-bit wave channels
and reserves the sixth noise-capable channel for percussion.
The preset selector changes pulse duty or writes original wave tables
to the actual hardware registers. The NES triangle is fixed amplitude
when enabled. Game Boy volume changes retrigger its hardware envelope;
NES timer high-byte pitch updates can reset pulse phase. GB and PCE
panning uses native channel routing. No CPU, console ROMs or original
music is required. NES DMC, Game Boy sweep/envelope editing, PC Engine
LFO/DDA, raw registers and arbitrary wavetable editing are not yet
exposed. The upstream PC Engine noise algorithm is explicitly marked
as approximate in its own source; physical accuracy is not claimed.

## Next

Add editable chip-native operator parameters and patch serialization,
tracker-style per-note macros and pitch sequences, register telemetry,
multi-chip layering, more licensed chip cores, and a separate Furnace
module playback path. Keep the same instrument worker and distribution
policy. Verify actual musical output rather than only core compilation.

### Seventeen-engine expansion qualification

All fifteen FM models passed the existing pitch, bend, sustain, release,
voice-stealing, retrigger, four-preset and block-partition tests at
44.1/48/96 kHz. YM2149 and SN76489 passed 48 kHz pulse pitch, bend,
noise, deterministic partition and silence tests. All seventeen rendered
actual MIDI and audition audio through libobs with an empty external
runtime root, with zero measured post-panic RMS. The expanded core passed
ASan/UBSan. Both emu76489 notice files are present in a staged install.
The chosen master clocks are explicit integration defaults, not a claim
of physical board clock equivalence across every hardware revision.


### Console-chip expansion

GME revision 579fc3b64ae20fe3c1adbd4561c44c9f222136b9, selected
LGPL-2.1-or-later source and license notices. Core tests measured
A4 at 440.012 Hz (NES, DMG) and 441.346 Hz (HuC6280, quantized),
verified pitch bend, 1/317-sample exact partition equality, noise,
triangle/wave-channel allocation, ordinary release and panic, volume
mute/recovery and native stereo routing on DMG/HuC6280. The initial
HuC6280 silence was resolved by initializing its upstream output gain.
No independent hardware measurement or full APU feature parity.
All twenty engines passed actual OBS MIDI and audition capture with
an exclusive empty runtime root. The expanded standalone chip fixture
passed ASan/UBSan. Staged install contains the GME notices.
