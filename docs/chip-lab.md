# HyperDSP Chip Lab

Chip Lab is part of the **HyperDSP MIDI Instrument / Chip Lab** source
(`hyperdsp_midi_instrument`). Choose a synthesis engine in its OBS
properties. The default engine is Bass Finger; SoundFont is an explicit option. Advanced register overrides are hidden by default unless saved overrides exist. Showing them does not change the sound; labels identify preset values or factory-recipe inheritance.
The thirty-six selectable chip engines and clock variants need no external runtime, ROM, network or SoundFont.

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
| SID 6581 PAL / NTSC | reSID, 3 oscillators and ADSR, mono | 48 kHz SID intermediate | 3 |
| SID 8580 PAL / NTSC | reSID, 3 oscillators and ADSR, mono | 48 kHz SID intermediate | 3 |
| Konami SCC | 32-sample 8-bit waves, shared D/E wave RAM, mono | 223,721 Hz | 5 |
| Konami SCC+ | 32-sample 8-bit independent waves, mono | 223,721 Hz | 5 |
| YM2413 | OPLL FM, mono | 49,715 Hz | 9 |
| YM2423 | OPLL FM variant, mono | 49,715 Hz | 9 |
| YMF281 | OPLL FM variant, mono | 49,715 Hz | 9 |
| Konami VRC7 | DS1001 FM, mono | 49,715 Hz | 6 |
| YM2414 | OPZ four-operator FM, mono adapter | 55,930 Hz | 8 |
| Konami VRC6 | Two pulse voices, saw accumulator, mono | 48 kHz Blip intermediate | 3 |
| Atari POKEY | Four tone/polynomial channels, mono | 48 kHz Blip intermediate | 4 |
| Namco 163 | Shared wavetable RAM, mono | 48 kHz Blip intermediate | 8 |
| Sunsoft 5B | FME7 tone section, mono | 48 kHz Blip intermediate | 3 |
| Atari TIA (NTSC) | Pulse/noise polynomial hardware, mono | 48 kHz Blip intermediate | 2 |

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

Select an instrument from the chip-specific library. FM engines offer
Sine, FM Bass, FM Bell, FM Lead and other original register patches.
PSG modes offer pulse, level and hardware noise variations.
MIDI channel 10 triggers shared noise on YM2149 or the separate noise
voice on SN76489; other channels use the tone voices. Noise rate is
register-quantized, not a melodic oscillator. YM2149 noise period is shared
across its channels; SN76489 has three tone voices and one noise voice. These are original register
patches, not commercial preset banks. MIDI program changes map modulo the selected chip bank size; the initial
preset applies to all 16 logical MIDI channels. Saved preset IDs identify entries in the selected bank. Programs are stored with each allocated voice so a
program change on a channel affects subsequent notes, not held notes.
Use the existing OBS MIDI procedures, Audition, Panic and optional ALSA
input. Note-on/off, velocity, 2-semitone pitch bend, sustain, volume,
expression, coarse hardware pan (left/both/right), and channel note-off
controls are supported. Voices share one physical chip's channels.
The allocator prefers unused channels, then released/oldest channels.
A new note may truncate a release tail; the chip voice count is finite.
Chip pitch range is hardware-limited; out-of-range pitches clamp to
the representable register range.

The same worker-owned lifecycle, bounded MIDI FIFO and 10 ms event
quantization as SoundFont mode apply. Engine/preset/gain/register edits currently rebuild the instrument,
releasing held notes. A healthy enabled ALSA port stays open across successful
replacements, preserving subscriptions. Live in-place automation of operators
is not yet implemented. The adapter does not emulate the complete console or board:
no external PCM/DAC data, OPNA/OPNB SSG or ADPCM sections exposed in
those FM modes, timer-driven CSM/IRQ, OPL3 four-operator pair
mode, OPL percussion mode, unrestricted raw-register access or Furnace
module loading. The supported register overrides are listed under
[Native chip controls](#native-chip-controls).

## Monophonic voice mode

Enable **Monophonic (one note at a time)** in the instrument properties
for any of the 36 chip engines. The default is off (polyphonic). Mono mode uses last-note priority across all 16
logical MIDI channels; releasing the latest key returns to the newest
remaining held or sustained key. Each remembered key retains velocity
and the program selected at its note-on. Channel pitch bend, volume,
expression, pan (where supported), sustain, All Notes Off, All Sound
Off and source panic retain their existing controls.

A single melodic hardware slot is reused and retriggered, including
when returning to a held key. On SN76489/NES/GB/HuC6280, the reserved
noise voice replaces the melodic voice for percussion or a dedicated
noise preset; switching physical slots resets chip state to prevent
overlapping tails. Other chips use the first melodic slot and their
existing per-voice percussion handling. Mono mode does not provide
a choice of alternate melodic hardware slots (such as NES triangle
or VRC6 saw), legato envelopes or pitch glide. The final released note
can retain its normal chip envelope tail. This limits voice count,
not stereo panning or FM operator count.

Switching mode replaces the worker-owned synth and releases held
notes; healthy enabled ALSA subscriptions survive. The checkbox is
hidden for SoundFont and Bass Finger. No scene or MIDI routing changes
are necessary.

## Instrument libraries

36 selectable modes expose 521 chip/preset combinations. These are not 521 unique
patch designs: compatible chips share register recipes; OPLL variants
use their own existing instrument tables.

| Family | Entries per mode | Example programs |
|---|---:|---|
| OPN/OPM/OPZ | 17 | Rubber Bass, Glass Keys, Electric Piano, Arcade Brass, Digital Organ, Soft Pad, Metal Pluck, Hollow Lead, Parallel Bell Choir, Dual-Stack FM Clav, Candy Glass, Chrome Reese, Stardust Keys |
| OPL | 16 | DOS Keys, Arcade Organ, FM Guitar, Analog Brass, Glass Bell, Reed Lead, Soft Organ, Crunch Bass, Additive Chime, Digital Harp, Plastic Organ, Razor Pluck |
| OPLL/VRC7 | 16 | Shared custom instrument plus all 15 core-specific instrument table selections |
| SID | 18 | Narrow Pulse Bass, Wide Pulse Lead, Triangle Pluck, Slow Saw Pad, Pulse Keys, Noise Burst, Soft Triangle, Bright Saw Bass, Acid Filtered Saw, Bandpass Hollow Lead, Notch Space Pad, Velvet Sub, Neon Needle, Hollow Stab |
| NES | 8 | Pulse/level/wave combinations and dedicated noise-channel selections |
| Game Boy | 14 | Pulse, noise and four Pocket Textures wavetable patches |
| PC Engine | 14 | Wave/level variations, two noise selections and four Pocket Textures patches |
| SCC/SCC+ | 12 | Four original wave shapes, four quieter variations and four Pocket Textures patches |
| Namco 163 | 8 | Four original shared wave shapes and four quieter variations |
| YM2149/SN76489 | 8 | Shared tone/noise period, white and periodic noise |
| VRC6 | 10 | Additional native pulse duties and saw-rate variations, Bubble Pulse and Pocket Rave |
| POKEY/TIA | 8 | Additional polynomial modes or quieter variants |
| Sunsoft 5B | 8 | Tone attenuation variants; no noise/envelope support |

Preset register defaults are applied before explicit user overrides.
A value of -1 inherits the selected program. User overrides are shared
across logical channels, not a per-program stored edit bank. OPLL
factory instrument data is not changed by shared user-patch edits.
Noise presets on NES/GB/HuC6280/SN76489 use the dedicated noise voice
without requiring MIDI channel 10. The noise settings are sustained
hardware sounds, not drum samples or synthesized drum envelopes.
SID patches use static pulse widths, not PWM or filter modulation.
Names describe intended timbral character; no claim of exact
instrument likeness or physical listening qualification.

### Pocket Textures: native wavetable instruments

Four original, single-cycle 32-sample recipes: Sugar Glass (bright upper
harmonics), Velvet Vowel (formant-like harmonic balance), Toy Piano
(odd-harmonic keyboard tone) and Prism Fold (angular harmonic texture).
These are static sustained waveforms, not sample-based instruments, dynamic
wavetable sweeps or envelope models. Each normalized table is quantized into
4-bit Game Boy, 5-bit PC Engine or 8-bit SCC/SCC+ RAM. The editor displays
the actual quantized samples; editing a sample creates a user override,
while Use preset clears the override and restores the chosen recipe.
An explicit Wave register overrides the named table; a custom drawn wave
takes priority over both. Existing preset IDs and saved settings are unchanged.

Game Boy named wave patches use its single wave channel even in poly mode;
Composer limits those programs to one pitch per chord. The standard SCC
allocates named waves only to A–C, keeping D/E's shared legacy waveform
unchanged. SCC+ can use its independent banks; PC Engine uses its native
pitched voices. Namco 163 retains its four existing shared tables to avoid
overwriting other sounding notes. No extra chip instances or generic
oscillators are created.

## Instrument properties layout

Native OBS properties inherit the active frontend theme, including
Colorway. Instrument selection and the active preset come first, then
Performance (mono, gain, audition, panic) and MIDI & engine status.
SoundFont file/runtime controls are shown only for the SoundFont engine.

Chip-specific sound design panels follow: FM routing and individual
operator slots, or oscillator/waveform, amplitude envelope, filter,
and noise/percussion, as supported by the selected chip. Discrete
waveform, filter, pulse duty, noise and FM routing selectors use
named choices and an explicit Use preset entry. Numeric register
controls keep -1 for preset inheritance and hardware-specific ranges.
The properties expose persisted register values and preset inheritance.
Sound edits release held notes. Bass Finger shows
string character, envelope, dynamics/drive and tone EQ instead.

Qualification: native property tree and choice-value checks across
all 38 selectable engines; actual OBS frontend opened in an isolated
profile with the user's current Colorway theme and exercised SID, FM,
Bass Finger and SoundFont selection. Native grouping and controls
rendered with inherited theme; group-title contrast against the
existing patterned theme remains a theme-level issue. No custom
stylesheet or theme modification. Full Linux suite 91/91 before final
selector grouping polish; final property-tree checks 38/38 and native
chip/bass audio regression tests 2/2 passed again. Installed module
verified against the staged build. The frontend test reported two
remaining allocations on exit; their cause is not established.

## Local FM patch banks

Choose a four-operator OPN-family chip (e.g. YM2612) or OPM-family
chip (YM2151/YM2164) in the MIDI Instrument source. Open its instrument
keyboard, then **Sound design → Local FM patch bank**.

1. Browse to a local file (or type its path and press Load).
2. Filter instruments by name and select the desired patch.
3. Press Stage patch to populate the draft FM settings. The source is
   unchanged until Apply sound. After applying, use the keyboard to
   audition the actual emulated chip.
4. Edit the operator controls or the native source register sliders.
   Use factory FM settings stages removal of all applicable FM overrides;
   Apply sound commits that change. Reload discards uncommitted edits.

| Format | Supported targets | Notes |
|---|---|---|
| VOPM text bank (.opm) | OPM and OPN | Named multi-patch banks; logical operator labels translated to physical register slots |
| TFM Music Maker (.tfi) | OPN | One 42-byte patch, signed/biased detune converted to hardware representation |
| VGM Music Maker (.vgi) | OPN | One 43-byte patch, raw detune, AM/LFO omissions reported |
| VGM log (.vgm/.vgz) | OPN2 and OPM | Partial key-on register snapshots; VGZ requires zlib |

The bank parser is local and bounded to 2 MiB and 4096 OPM patches. It rejects
incomplete banks, duplicate IDs, invalid register values and unsupported
formats without changing live settings. Wider OPM slot-mask metadata from
MDX converters is accepted as an unsupported field, never written to
hardware; header-only banks report that no instruments are present. The loaded bank and name filter
are session-local; the selected register overrides and originating filename
and instrument label persist in the `chip_import_origin` source setting,
without requiring the
original file on subsequent loads. The quick loader is one session-local bank browser; use the separate
[Patch library](#persistent-local-patch-library) to retain and index many banks.
Neither path creates a per-MIDI-program import bank or renumbers factory programs.

Fine detune, rate scaling, secondary decay, OPM detune 2 and OPN SSG-EG
are native register overrides. The OPM/VGI reader marks patches partial
when unsupported LFO/AM, noise, slot mask or incompatible chip-specific
settings are encountered. MIDI pan and velocity/volume are still controlled
by the host; import does not reproduce sequencer automation, DAC samples,
driver behavior or original game audio exactly. OPM-to-OPN use is a
cross-chip adaptation, not a guarantee of matching timbre.

Format references: [OPN2 Bank Editor](https://github.com/Wohlstand/OPN2BankEditor)
(TFI, VGI and VOPM format readers), the bundled ymfm OPN/OPM register
maps, and [VOPM format parameter reference](https://oykenkyu.blogspot.com/2022/05/ym2151.html).
External compatibility check: the [OPM Instrument Collection](https://7800.8bitdev.org/index.php/OPM_Instrument_Collection)
selected X68000 archive contained 1,314 OPM files. All 1,288 nonempty
banks parsed, yielding 6,909 patch entries (not deduplicated), all flagged
partial; the other 26 files contain headers only. Five sampled banks
(23 patches) produced finite, nonzero audio on the native YM2151 core;
a published Shiru TFI electric bass patch also rendered on YM2612.
These are parser/render checks, not listening comparisons against games.
No third-party instrument collections are shipped. User-supplied game-derived
patch files remain local; verify their redistribution rights before sharing.

## Extract FM instruments from VGM/VGZ logs

Select YM2612, YM3438, YMF276, YM2151 or YM2164 and load a local
VGM or VGZ file using the bank loader or patch library. OPN2 targets
read YM2612 commands; OPM targets read YM2151 commands.
The extractor follows the [VGM command specification](https://vgmrips.net/wiki/VGM_Specification),
keeps separate register snapshots for each chip instance and port, and
captures FM recipes at nonzero key-on commands when the channel's
algorithm/feedback register and at least one nonzero operator attack rate
have been written. Unwritten register values are zero in the snapshot.
Identical supported register vectors within a track share the first
track/chip/channel label. Sample blocks are skipped by
length, not scanned for apparent register writes. DAC channel playback is
not treated as an FM instrument.

Extracted patches have track/chip/channel labels and are always marked
partial. They are playable instruments, not exact game voices: original
note pitch, timing, LFO/AM, key masks, channel-three special mode,
DAC streams, dynamic register edits and the original chip clock are
not reconstructed. Dynamic attenuation can produce multiple recipes
for one original instrument. No melody, audio recording or ROM is
converted into a patch by this feature.

VGM header versions 1.00–1.72 are accepted, subject to command framing
and offset validation. VGM and VGZ are bounded to 16 MiB input and
16 MiB decoded size per file,
and 4,096 distinct recipes per track. VGZ requires zlib detected at build
time; builds without it can import uncompressed VGM. Invalid offsets,
truncated commands, oversized blocks and malformed gzip fail without
changing live settings. No external process or service is used.

The native test covers synthetic OPN2 port-one and OPM logs, repeated
key-ons, PCM block framing, gzip round trips, malformed files, wrong
chip selection, and rendering. The OBS keyboard test exercises loading,
staging, applying, audio output and persistent library import. Real
commercial game log coverage and cross-platform packaging remain
unqualified.

## Persistent local patch library

Open **Sound design → Patch library…** on a supported four-operator FM
instrument. Import a local OPM/TFI/VGI/VGM/VGZ file or recursively scan a folder.
Optional game and instrument-category tags apply to that import batch.
Search by name, bank path, game or category; favorites appear first and
can be filtered separately. Stage a selected patch, then Apply sound
in the keyboard to audition it. The browser shows only recipes for the current chip. Use File… or Folder…
to choose input, Import to index it, Add favorite / Remove favorite to
change the favorite flag, Reload library to reread storage, and Stage
selected patch to copy the recipe into the instrument draft.

Exact duplicate native register recipes for the same chip share one
entry and one favorite flag. All distinct origin labels are retained,
including source path, patch name, tags and partial-import status.
This is deduplication of supported register settings, not a claim that
the original full patches or their audio are identical. The original
files are never modified. Reimport is idempotent for identical metadata.

The version-1 JSON index is stored under the OBS module config directory
in `chip-patch-library/patches-v1.json`. Set the optional environment
variable `HYPERDSP_CHIP_LIBRARY_ROOT` to use a different directory;
the filename stays `patches-v1.json`. The Qt instrument editor provides
both import interfaces. Atomic writes and a lock protect
updates; malformed existing indexes are preserved rather than overwritten.
The root contains `version` (1) and an `entries` array; each entry
contains `chip` (engine enum index), `registers` (ordered setting values),
`origins` (objects with `bank`, `name`, `game`, `category`, `partial`)
and `favorite` (boolean). The index is managed by the application;
import source files rather than editing register arrays by hand.
The library is bounded to 20,000 recipes, 100,000 origins and 64 MiB,
with a maximum of 2,048 supported files, 10,000 enumerated files and
64 MiB input bytes per import. Metadata labels accept at most 1,024
characters and no embedded NUL. Symbolic-link files and directories
are excluded. Folder scanning and storage run synchronously on explicit
user action; a capped batch can retain the valid recipes collected within
the limits. No remote downloads,
automatic game classification, or third-party patches are bundled.

Validation on the selected X68000 reference collection: 6,909 patch
entries from 1,288 nonempty files reduced to 3,768 distinct supported
recipes, retaining all 6,909 origin labels. Reimport added zero entries
or aliases and preserved favorites; corrupt-index mutation was rejected.
The OBS keyboard test covers folder import, search by alternate origin
and category, staging/applying, reopening favorites and corruption safety.

## Native chip controls

Select an engine in the OBS source properties. The native FM routing,
operator and hardware groups appear only where the selected engine
supports their fields. Each register slider has a -1 position meaning
inherit the current preset, and a hardware-specific upper bound.
Overrides are persisted in the source settings. Related families
share common override keys (e.g. FM operator slots across FM engines);
they are not independent per-engine preset banks. Hidden fields are
not applied to unsupported engines. Existing scenes retain their
factory behavior.

| Family | Register overrides |
|---|---|
| OPN/OPM/OPZ | Algorithm 0–7, feedback 0–7, per-register-slot multiplier 0–15, base TL 0–127, AR/DR 0–31, SL/RR 0–15; OPN/OPM additionally DT1 0–7, KS 0–3, D2R 0–31, OPM DT2 0–3 or OPN SSG-EG 0–15 |
| OPL | Connection 0–1, feedback 0–7, two operator slots with multiplier, TL 0–63, AR/DR/SL/RR 0–15 |
| OPLL/VRC7 | Shared custom instrument 0 only: feedback, two operator multipliers and envelope rates, modulator TL; fixed instrument ROM tables remain unchanged |
| SID | Waveform bits, pulse width 0–4095, ADSR 0–15, shared filter cutoff 0–2047, resonance 0–15, filter mode bits 0–7 |
| NES/Game Boy | Pulse duty register 0–3, noise divider; GB wave shape, shift and width |
| PC Engine/SCC/N163 | Four original wave shapes, HuC6280 noise divider |
| YM2149/SN76489 | Shared SSG noise period / SN noise control register |
| VRC6 | Pulse duty 0–7, saw accumulator rate 0–63 |
| POKEY | Distortion nibble 0–15 |
| TIA | AUDC 0–15 |
| Sunsoft 5B | Tone attenuation in 3 dB steps |

These are raw chip-specific register values rather than common units
like milliseconds or Hertz. FM slot labels follow register order,
not necessarily the printed operator order in a particular hardware
manual. Explicit FM total-level overrides are base attenuation plus
the adapter's MIDI attenuation; OPLL modulator TL is shared and
does not include that additional per-voice attenuation. SID sustain
scales by MIDI velocity/volume/expression. The SID filter is shared
and routes all three voices when a nonzero mode is selected. The most
recently started note selects the shared filter recipe; changing a MIDI
program without starting a note does not change the filter. Explicit
cutoff, resonance and mode overrides win; mode -1 inherits the recipe,
and mode 0 bypasses it. Modes 1, 2, 4 are LP/BP/HP and may be
combined. Certain extreme register values, oscillator combinations,
envelopes and raw TIA modes can be silent; this is intentional.
Standard SCC D/E retain their fixed shared square wave. No generic
waveform synthesis substitutes for a chip's registers.

Sound edits replace the worker-owned instrument; they are not
gapless automation and require retriggering a held note. A healthy
ALSA input endpoint survives successful patch/engine/gain edits when
local ALSA input stays enabled. Pending MIDI is drained around
replacement. Disable local ALSA when also routing the same controller
through Aftermarket to avoid double note delivery. Raw bus access, FM LFO and unsupported operator waveform controls,
independent per-engine override profiles, per-program custom wave banks
and in-place parameter automation are outside this interface.

The extra four-operator FM setting keys use the register-slot index
`N` (1–4). All inherit with -1.

| Source setting | Range excluding inheritance | Targets |
|---|---:|---|
| `chip_opNdetune` | 0–7 | OPN/OPM |
| `chip_opNratescale` | 0–3 | OPN/OPM |
| `chip_opNdecay2` | 0–31 | OPN/OPM |
| `chip_opNdetune2` | 0–3 | OPM |
| `chip_opNssgeg` | 0–15 | OPN |

Here OPM includes YM2164; OPN excludes OPZ and two-operator chips.
These fields are available in native source properties; the visual FM
editor exposes the basic operator controls and stages imported extended
register values.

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


## SID and SCC expansion

Built-in reSID (GPL-2.0-or-later; revision
3bf8eff22bc81743d2d5fa089eaf2414bf3ed6e4) models both MOS6581 and MOS8580.
Select PAL (985248 Hz) or NTSC (1022727 Hz) independently via the engine
selector. The instrument uses the upstream cycle-clocked resampling mode
at 48 kHz, followed by the shared host conversion; reset establishes a
known synth state. Original saw, pulse, triangle and noise patches program
actual oscillator/envelope registers. MIDI channel 10 chooses noise.
Velocity and expression quantize to the SID sustain register. Because
SID has no independent continuous volume register per voice, envelope
changes retain hardware limitations. The upstream filter model is
present, but resonance/cutoff, filter routing, ring/sync and pulse width
editing are not exposed in this slice. The default patch uses the
unrouted voice path. Deterministic instance-local dither replaces the
upstream global rand() calls; lazy initialization is serialized.

Konami SCC/SCC+ uses emu2212 (MIT; revision
50964403e41272e5ef14b2a72650b03687addff0), clocked at 3579545 Hz using
quality mode, at the 223721 Hz integer intermediate rate. Five melodic
voices, 32-sample signed 8-bit wave RAM, 12-bit pitch and 4-bit volume
registers. Standard SCC D/E share a fixed square wave in this adapter
so an ordinary note never changes another active voice's wave. SCC+
exposes five independent factory waves. Mono output for both. No
commercial presets, ROMs or music.

The interpolated zero-crossing estimator replaces crossing-count pitch
measurement. New six-mode core tests compare against theoretical
register-quantized A4 and pitch bend, and verify exact block partition,
sustain, note-off, panic, four patches and all hardware voices. The
original 20 modes continue to be covered. This does not establish
physical hardware parity. ASan/UBSan passed for the full 26-mode
standalone fixture before the subsequent Blip precision adjustment.
Actual libobs capture, with an exclusive empty runtime root, passed
for all 26 modes. Measured A4 (Hz): 6581 PAL 440.029754; 8580 PAL
440.029774; 6581 NTSC 440.003173; 8580 NTSC 440.003656;
SCC and SCC+ 440.395363. Maximum error against the formula ~0.0015 Hz
for these six modes.

### Console clock precision

The improved pitch estimator revealed 16-bit Blip_Buffer clock-ratio
rounding at the 48 kHz intermediate rate. Increasing the fractional
precision to 20 bits fits the existing bounded 50 ms buffers and
preserves hardware period registers. A4 measurements (Hz):
NES 440.300 -> 440.394 (expected 440.396900);
Game Boy 439.839 -> 439.839 (expected 439.838926);
HuC6280 440.802 -> 440.425 (expected 440.396777).
The console pitch fixture now requires error below 0.06 Hz.
Final Linux regression suite: 84/84 passed, including actual OBS capture
for all 26 modes after the clock adjustment. The updated adapter and GME
cores passed the targeted ASan/UBSan run. Existing SoundFont/ALSA
lifecycle regression also passed. Staged install verified both new
upstream license/notice pairs. No desktop install or hardware comparison.

## OPLL, OPZ, VRC6 and POKEY expansion

Append seven modes without renumbering saved engine selections.
YM2413, YM2423, YMF281 and DS1001 (VRC7) use the pinned ymfm OPLL
cores at 3,579,545 Hz. The VRC7 adapter limits allocation to six
voices. The original shared user sine patch uses instrument 0;
the other presets select chip-specific upstream instrument-table
entries 13, 1 and 8. These upstream tables are copyright-free
reconstructions, not extracted commercial ROMs. They do not promise
bit-for-bit equivalence with every original instrument ROM. The
hardware shares one user patch and has 4-bit logarithmic volume;
individual custom patches per voice are not available.
Rhythm mode, raw registers and a full user-patch editor are not exposed.

YM2414 uses the real ymfm OPZ core with a 3,579,545 Hz integration
clock. The adapter selects the channel before keying and restores
its envelope settings because the upstream core's register 8
preset-load behavior can overwrite them. It uses the existing
four-operator original patches and the OPM-like keycode encoding.
The upstream model itself notes uncertainty about output routing,
so the current adapter duplicates output 0 to both OBS channels
and does not expose hardware pan. OPZ alternate operator waveforms,
fixed frequency, fine multiplier, dual LFO and envelope shift
are not yet user-editable. This is not full TX81Z patch compatibility.

VRC6 and POKEY use selected LGPL-2.1-or-later GME kernels at
1,789,773 Hz, with 48 kHz Blip intermediate output and the same
20-bit clock precision. VRC6 has two independently programmable
pulse duties and a fixed saw accumulator voice. Its saw rate
register controls amplitude/slope, not a general-purpose waveform.
POKEY exposes four independent 8-bit tone dividers at the 64 kHz
clock selection, with pure, poly4, poly17 and poly5-gated tone
patches; MIDI channel 10 selects noise. The 16-bit linked channel
and alternate clock/high-pass modes are not exposed. Both adapters
retain hardware frequency quantization rather than pitch correcting.

Core tests: all seven modes render exact output across 1/317-sample
partitioning, sustain, note-off, pitch bend, four presets, panic and
last hardware voice allocation. POKEY noise and VRC6 saw are also
exercised. Measured A4: OPLL 439.983167 Hz, OPZ 439.940929 Hz,
VRC6 440.394504 Hz (expected 440.396900), POKEY 437.808745 Hz
(expected 437.811399). No physical chip comparisons performed.

Final qualification: 84/84 registered Linux tests passed, including
actual libobs audio capture for all 33 modes using an empty external
runtime root. Existing FluidSynth/ALSA procedure and lifecycle tests
passed on the same module. The new OPZ, VRC6 and POKEY kernels and
adapter passed targeted ASan/UBSan with unchanged core objects reused.
Staged installation contains updated GME provenance. No live desktop
installation, cross-platform qualification or hardware listening test.

## Namco 163, Sunsoft 5B and Atari TIA expansion

Namco 163 and Sunsoft 5B use the actual selected GME kernels from the
existing pinned revision. Both run at the NES NTSC 1,789,773 Hz clock
and use the existing 20-bit Blip_Buffer conversion. Namco's long-period
resampled-duration multiplication needed a 64-bit intermediate to
avoid overflow with the increased Blip precision. No change to the
frequency formula. Eight Namco voices are enabled, with four 32-sample
4-bit factory waves occupying the lower 64 bytes of shared RAM and
the eight channel register sets in its upper half. The frequency
register is quantized to 18 bits; eight active voices limit the
highest representable pitch, and low frequencies are bounded to the
upstream core's supported minimum. The GME core approximates channel
multiplexing and does not claim exact DAC timing. The waveform
presets coexist and do not overwrite the neighboring channel's wave.
A user-editable shared RAM/waveform editor is not yet implemented.

The Sunsoft 5B adapter is explicitly tone-only: GME's FME7 core supports
three square-wave channels and logarithmic volume, not noise or the
envelope generator. Its four presets are level variations rather than
fictional extra waveforms. Its clock and pitch calculation follow the
upstream core's divider implementation.

Atari TIA uses Stella's actual two-channel audio state machine
(pinned revision 930fa6ea2338a54c1b6f80f756f70597a5d16ece,
GPL-2.0; copyright retained). Only the standalone AudioChannel
source is imported, with serialization dependencies removed.
Clock phases fire at color-clock positions 9, 37, 81 and 149
of each 228-clock scanline, at 3,579,545 Hz NTSC. The host adapter
band-limits the instantaneous summed DAC output with Blip_Buffer;
its nonlinear sum follows Stella's mono mixing formula. The
intermediate is 48 kHz, not a replacement oscillator clock.
The adapter offers pure tone, poly4, poly5-gated poly4 and poly9
register modes. Pure tone chooses the closest representable divisor
between the normal and divide-by-three mode. MIDI channel 10 selects
noise. Volume, pitch bend and sustain use the chip's limited registers;
noise pitch is not chromatic. No CPU, console ROMs or recordings.
The complete sixteen AUDC modes, direct register editor and PAL
variant are not yet exposed.

Core tests verified actual pitch, deterministic 1/317-sample partition
equality, bend, sustain, ordinary note release, four presets, all
hardware voices and panic for the three new modes. Measured A4 (Hz):
Namco 439.997546 (expected 440.000200), Sunsoft 440.393661
(expected 440.396900), TIA 436.101020 (expected 436.104410).
TIA's coarse pitch quantization is intentionally preserved.

Final qualification: 84/84 registered Linux tests passed, including
actual libobs audio capture for all 36 selectable modes. Targeted
ASan/UBSan passed with the new N163, FME7, Stella TIA and Blip
kernels instrumented and unchanged core objects reused.


### Register editor and instrument bank qualification

The standalone fixture renders all 521 chip/program pairs, verifies
identical constructor-selected and MIDI-program-selected audio across
1/317-sample blocks, nonzero RMS, and rejects exact duplicate new entries
at the test note. This is numerical distinction, not listening-based
patch quality or uniqueness across different chip models. One duplicate
GB recipe was corrected. The 24 SID filter probes additionally compare
factory selection, MIDI selection, explicit matching filter registers
and explicit bypass across all four SID modes. Each of the 36 modes also has a measured
register-override audio difference. A real libobs properties fixture
checks bank counts, applicable controls and ranges, measures FM level
edits and distinct Digital Organ/Glass Keys output, and invokes MIDI
program selection. A real ALSA subscription survives a patch edit.
The reSID filter regression exposed uninitialized per-instance bias and
8580 gate voltage in upstream initialization. Initialize fields before
setters read them and apply zero bias to each instance after shared table
initialization. The complete preset fixture passed targeted ASan/UBSan
with all reSID sources instrumented (unchanged other core objects reused);
the low/high 8580 cutoff comparison passed with repeated-instance
sample equality. See reSID provenance for the local correction.

Final Linux regression suite after SID initialization correction:
84/84 passed. The final actual module passed the separate SoundFont and
ALSA subscription/replacement test. Staged license/provenance and
runtime dependency checks passed. The tested binary was installed
without interrupting the existing OBS process, preserving speech assets
and a rollback copy; the running OBS session needs restart.

### Monophonic mode qualification

All 36 chip modes pass note replacement/restoration, sustain, cross-channel
note arbitration, percussion and panic with identical 1/317-sample
partition output against an explicit single-voice event sequence.
The focused ASan/UBSan test passes with the adapter instrumented and
unchanged core objects linked. Native libobs verifies the checkbox
visibility and actual YM2612 pitch separation in poly/mono/restored
states. The separate Linux SoundFont/ALSA fixture verifies that enabling
mono retains the subscription and subsequent playback. Full Linux suite
91/91 passed. Installed staged module byte parity, runtime dependencies
and preserved speech assets verified. Physical playing/listening and
other-platform qualification remain open.
