# Retro Speech — native OBS audio source

Status: native TMS5220 LPC playback and typed speech analysis, optional experimental native SAM, and seven bundled eSpeak voices.
Builds on Voice Synth Lab rather than starting another speech engine.

## User experience

Add Retro Speech as an audio source, enter text, select a historical engine,
adjust its voice parameters, and speak or replay. Expose every supported
engine control in native theme-aware properties; provide useful defaults
without hiding advanced settings. Prefer explicit Speak/Stop/Replay and
optional repeat behavior rather than speaking on every property edit. New sources include starter text; speech still requires an explicit action. Engine-specific controls hide when irrelevant, and worker status changes refresh the open properties panel.
The resulting audio can use ordinary OBS routing, HyperDSP filters,
sidechains and graph effects. Timeline-triggered announcements and text
inputs are follow-up integration opportunities.

For SAM, expose text/phonetic mode, pitch, speed, mouth, throat and singing
mode. Distinguish historically faithful rendering from optional creative
processing. Clearly display backend availability and render failures.

## Existing engine foundation

Voice Synth Lab contains an original Rust phoneme synthesizer and separate
working SAM C-port, Klatt and VOSIM reference adapters. Its original
procedural engine is not a recreation of any particular historical voice.
SAM already accepts arbitrary supported text; the existing Klatt reference
requires numerical frames, and VOSIM currently produces musical vocal
tones rather than intelligible text-to-speech. Historical IBM 704 and
specific Dandy 704 preset fidelity are distinct unfinished research targets.

The local SAM native experiment preserves the tested reference PCM for
HELLO THERE (16,187 samples at 22,050 Hz, byte-identical to the reference).
A sanitizer audit reproduced an output-buffer overflow in the old port;
the bounded experimental bridge rejects oversized renders, and 56
sanitizer cases passed (50 rendered, six rejected). This is not exhaustive
parser, concurrency or production safety qualification. The experiment
and historical references remain separately held, not bundled here.

## Computer voice families

**SAM** retains the optional native C-port reference path. **Klatt 1–5**, **Classic**, and **Anika Robot**
are actual eSpeak NG voices, not imitations of proprietary
Chipspeech presets or the original 1980 Klatt parameter-frame engine.
The latter and Csound VOSIM references remain separate in Voice Synth Lab;
the former takes numerical parameter frames, and VOSIM currently
renders vocal tones rather than text. Dandy 704 remains a specific
research target and is not represented by any of these names.

Linux and macOS builds (including DSP-only builds), and Qt-enabled Windows builds, automatically build eSpeak NG 1.52.0 from
a SHA-256-pinned source archive and package the statically linked
speech renderer, voice data, corresponding source archive, build
recipe and license notices under data/retro-runtime. The renderer
is a separate GPLv3-or-later executable, not linked into HyperDSP.
No user installation, PATH discovery, service, or runtime download.
New sources in bundled builds default to Klatt 1; existing explicit
engine selections remain unchanged. SAM is still an optional private
research backend and is not included in release packages.
The module resolves the renderer only from its own OBS data path and
passes that directory explicitly for voice data. Missing files fail
clearly without falling back to the host installation. The worker
bounds rendering time and output and validates mono PCM16 WAV.
The build requires Python 3 for `tools/build-retro-runtime.py`, which
downloads the pinned source unless CMake is configured with
`-DHYPERDSP_RETRO_RUNTIME_ARCHIVE=/path/to/espeak-ng-1.52.0.tar.gz`.
The recipe verifies the checksum in either case. Developers can disable
the renderer with `-DHYPERDSP_BUILD_RETRO_RUNTIME=OFF`; Windows DSP-only builds still omit it. On POSIX, the speech worker uses a native subprocess runner instead of Qt; the native file dialogs and download/import UI remain optional frontend features.

In the installed 1.51 reference and bundled 1.52.0 OBS tests, output for HELLO was distinct across
these seven voices; Klatt 6 matched Klatt 1 byte for byte and is not
listed as a separate voice (1.51 reference observation).

The common pitch/speed values map to eSpeak pitch 0–99
(64 maps to 50) and 80–300 words/minute (72 maps to 175).
Mouth/throat are SAM-specific, and SAM singing or phonetic input
is rejected for eSpeak rather than silently substituted. Speech
sequences, repeat, volume and DAC coloration apply to both families.
The cache stores PCM16: SAM samples are widened exactly from
unsigned PCM8, while eSpeak retains all 16 bits. Select 16-bit DAC
resolution for full eSpeak playback precision; the existing 8-bit
default and 3 dB playback headroom remain unchanged.

## Klatt-80 cascade/parallel formant synthesizer

**Klatt-80 — clean-room cascade/parallel frames** (engine ID `klatt80`) is a
clean-room C++20 implementation of the published Klatt (1980) JASA
cascade/parallel formant equations (*J. Acoust. Soc. Am.* 67(3), 971–995).
It uses original default frame parameters and contains no third-party code or
proprietary ROM/voice tables.

The synthesizer renders mono PCM16 at the classic 10 kHz native rate on the
background worker thread with cooperative cancellation and strict bounds
(up to 256 frames, 9 seconds total, 32 KiB script). Its signal path includes:

- Glottal voicing impulse train with low-pass/zero shaping resonators and
  optional sinusoidal voicing (`f0`, `av`, `avs`).
- Deterministic aspiration and frication noise sources (`ah`, `af`, `ab`).
- Second-order digital resonators (`R1`–`R5` cascade, `R1`–`R6` parallel) and
  nasal anti-resonator/resonator pair (`fnz`/`bnz`, `fnp`/`bnp`).
- Cascade/parallel vocal tract switch (`sw=0` cascade with parallel frication,
  `sw=1` all-parallel with alternating polarity), linear parameter
  interpolation across each frame, and first-difference lip radiation.

Each non-comment line in `klatt80_script` defines one frame of
whitespace-separated `key=value` pairs (unspecified parameters inherit from the
previous frame; `#` starts a comment): `dur`/`ms` (5–2000), `f0` (0 or
40–500 Hz), `av`/`avs`/`ah`/`af`/`ab`/`a1`–`a6` (0–80 dB),
`f1`–`f6`/`fnz`/`fnp` (50–4950 Hz), `b1`–`b6`/`bnz`/`bnp` (10–2000 Hz), and
`sw` (0 or 1). Malformed or out-of-range scripts are rejected without replacing
the cached render. Sequence, singing, and SAM phonetic modes are rejected for
this manual frame engine.

Global overrides leave the script untouched when set to their neutral defaults:
`klatt80_mode` (`-1` follow script, `0` force cascade, `1` force all-parallel),
`klatt80_pitch_scale` (`0.5`–`2.0`, default `1.0`), `klatt80_rate` (`0.5`–`2.0`,
default `1.0`), and `klatt80_breathiness` (`-20` to `+20` dB offset on `ah`,
clamped to `0`–`80` dB, default `0`). Selecting an entry in `klatt80_preset`
never overwrites the script box until you click **Load selected Klatt-80 preset**.

## SC-01-style analog formant synthesizer

**SC-01-style — clean-room analog formants** (engine ID `sc01_style`) is a
clean-room C++20 analog formant synthesizer inspired by published SC-01-style
glottal and formant block diagrams. It uses original numeric phoneme parameter
tables and contains no third-party code or proprietary mask ROM dumps.

The synthesizer renders mono PCM16 at 10 kHz native rate on the background
worker thread with cooperative cancellation and strict bounds (up to 128
phoneme tokens, 9 seconds total, 8 KiB script). Its signal path includes:

- Soft-clipped glottal-closure sawtooth voicing source with 2-bit-style stepped
  inflection levels (`0`–`3`) scaled around `sc01_pitch` (50–320 Hz).
- Clocked pseudo-random LFSR frication noise and aspiration excitation.
- Four-formant analog-modeled cascade filter bank (`F1`–`F4`) with RC-style
  transition smoothing, nasal pole/anti-resonator shaping, plosive closure and
  release bursts, and first-difference lip radiation.

Each whitespace-separated token in `sc01_script` accepts `TOKEN`,
`TOKEN:inflection` (`0`–`3`), or `TOKEN:inflection:dur_mult` (`0.25`–`4.0`).
Optional inline directives `pitch` (50–320 Hz), `rate`/`clock` (0.5–2.0), and
`infl` (0–3) override defaults; `#` starts a comment. Supported classes include
vowels (`AA`–`UW`), nasals (`M`, `N`, `NG`), fricatives (`F`–`HH`), plosives
(`P`–`G`), affricates (`CH`, `JH`), liquids/glides (`L`, `R`, `W`, `Y`), and
pauses (`PA0`, `PA1`, `PA2`, `SIL`). Malformed or out-of-range scripts are
rejected without replacing the cached render. Sequence, singing, and SAM
phonetic modes are rejected for this manual phoneme engine.

Chip-specific controls leave default output unchanged at neutral settings:
`sc01_pitch` (`50`–`320` Hz, default `110`), `sc01_rate` (`0.5`–`2.0`, default
`1.0`), `sc01_formant_shift` (`0.75`–`1.35`, default `1.0`, clamped safely
below Nyquist), `sc01_smooth` (`0.25`–`2.5`, default `1.0`, scales RC transition
smoothing time constants), and `sc01_inflection_depth` (`0.0`–`2.0`, default
`1.0`, scales 2-bit pitch inflection step spread). **Insert SC-01 sample script**
loads the starter phrase on click.

## SP0256-style 12-pole LPC allophone synthesizer

**SP0256-style — clean-room 12-pole LPC allophones** (engine ID `sp0256_style`)
is a clean-room C++20 all-pole LPC allophone synthesizer inspired by published
six-stage cascaded second-order (12-pole) architectures. It uses original
numeric allophone coefficient tables derived from formant frequencies and
bandwidths (`a1 = -2*r*cos(w)`, `a2 = r^2` with pole radius strictly below
1) and contains no third-party code or proprietary SP0256 mask ROM data.

The synthesizer renders mono PCM16 at 10 kHz native rate on the background
worker thread with cooperative cancellation and strict bounds (up to 128
allophone tokens, 9 seconds total, 8 KiB script). Its signal path includes:

- Periodic glottal impulse/pulse excitation driven by pitch period in samples
  and a deterministic pseudo-random LFSR noise source for unvoiced segments.
- Six cascaded second-order all-pole LPC filter stages (12 poles total) with
  per-sample coefficient interpolation between adjacent allophones and Schur
  stability clamping.
- Plosive stop closure and release bursts, plus mild first-difference output
  radiation shaping.

Each whitespace-separated token in `sp0256_script` accepts `TOKEN`,
`TOKEN:pitch_mult` (`0.5`–`2.0`), or `TOKEN:pitch_mult:dur_mult` (`0.25`–`4.0`).
Optional inline directives `pitch` (50–320 Hz) and `rate`/`clock` (0.5–2.0)
override defaults; `#` starts a comment. Supported classes include pauses
(`PA1`–`PA5`, `SIL`), vowels (`AA`–`UW`), nasals (`MM`, `NN`, `NG`), fricatives
(`FF`–`HH`), plosives (`PP`–`GG`), affricates (`CH`, `JH`), and liquids/glides
(`LL`, `RR`, `WW`, `YY`). Malformed or out-of-range scripts are rejected
without replacing the cached render. Sequence, singing, and SAM phonetic modes
are rejected for this manual allophone engine.

Chip-specific controls leave default output unchanged at neutral settings:
`sp0256_pitch` (`50`–`320` Hz, default `115`), `sp0256_rate` (`0.5`–`2.0`,
default `1.0`), `sp0256_formant_shift` (`0.75`–`1.35`, default `1.0`, applied
before pole conversion and Schur clamping), `sp0256_bandwidth_scale`
(`0.5`–`2.0`, default `1.0`, always clamped to pole radius `<= 0.990`), and
`sp0256_noise_level` (`0.25`–`2.0`, default `1.0`, scales LFSR excitation).
**Insert SP0256 sample script** loads the starter phrase on click.

## Kelly–Lochbaum oral tract (experimental)

A separate, self-contained native physical-model engine implements the
Kelly–Lochbaum waveguide approach behind early IBM 704 speech synthesis.
Ten one-sample bidirectional tube sections at 20 kHz correspond to a
nominal 17.15 cm tract at 343 m/s. Each area discontinuity scatters
power-normalized pressure waves using
r = (A_left - A_right)/(A_left + A_right) and t = sqrt(1-r*r).
A positive glottal reflection and negative lip reflection establish
the closed/open resonator. Each step includes bounded propagation
loss; the mouth output uses a simple radiation derivative.

Select **Kelly–Lochbaum — manual phoneme score**, then enter a
phoneme score. For example:

```text
HH:100:125 EH:180:125 L:80:125 OW:250:125
```

Each token is PHONE:duration_ms:pitch_Hz, with whitespace separators.
For an explicit linear-Hz pitch glide within a phoneme, use
PHONE:duration_ms:start_Hz:end_Hz, for example:

```text
HH:100:100 EH:300:100:175 L:100:175 OW:600:175:250
```

Both endpoints must be 50–500 Hz. The four-field syntax sets the
instantaneous glottal frequency from the first to the last internal
sample, retaining oscillator phase across boundaries. The legacy
three-field syntax retains its existing up-to-30-ms pitch transition.
Geometry, excitation, and velum transitions are independent. This is
manual contour control, not automatic prosody or a beat-grid editor.
Supported phones (34):
- Vowels: AA AH AE EH IY IH OW UW UH ER AO.
- Approximants: L W Y R.
- Nasals: M N NG.
- Fricatives: HH S SH F Z ZH V TH DH.
- Stops: P B T D K G.
- Silence: SIL.
Durations 20–2000 ms, pitch 50–500 Hz, up to 64 segments and nine
seconds. The example is an approximate "hello" score, not a verified
recording of that utterance. Individual tokens set timing and pitch
independently for speaking or singing. Adjacent oral shapes, pitch,
and source amplitudes interpolate over up to 30 ms; voiced phones
use a phase-continuous raised-cosine glottal pulse and unvoiced
constrictions use deterministic noise at a selected tube section.
A seven-section nasal cavity (nominal 12 cm) is coupled to the oral
tract after section four through a three-port scattering junction.
The effective velum area is interpolated alongside the oral areas.
The junction scatters incoming power-normalized waves using
S_ij = 2 sqrt(A_i A_j) / sum(A) - delta_ij; the closed-velum oral
path is unchanged. Nasal radiation contributes separately to the
mouth output. M, N and NG constrict different oral sections while
opening the velum. Voiced fricatives combine glottal excitation and
localized noise. Stops have a near-closed constriction and a final
release of up to 20 ms, opening toward the next phone (or AH at
the end) and emitting a shaped noise burst rather than continuous
noise. The effective aperture, simplified nasal cavity, near-closure
and release envelope are approximations, not a measured airflow model.
SIL reduces excitation to zero. The score is rendered and validated
before replacing the cache; playback stays at its native 20 kHz.
The common repeat, replay, DAC and volume controls apply. Set DAC
resolution to 16 and sample hold to 1 for least extra coloration.
Other text modes and SAM-specific switches are separate.

The coarse area targets are original illustrative geometry, not
recovered historical data. The default fixed oral length, simplified glottal
source, simplified nasal geometry, loss and lip radiation limit
the phoneme set. Optional physical controls below add variable length
and experimental boundary/lateral models. The optional text mode below maps English phonemes to this approximate
inventory. There is no original IBM parameter score or Dandy
704 preset reproduction yet. Do not conflate the actual physical
mechanism with historical voice identity.

Model reference: Julius O. Smith III, Physical Audio Signal Processing,
"Singing Kelly-Lochbaum Vocal Tract,"
https://www.dsprelated.com/freebooks/pasp/Singing_Kelly_Lochbaum_Vocal_Tract.html
and "Digital Waveguide Theory,"
https://www.dsprelated.com/freebooks/pasp/Digital_Waveguide_Theory.html.
The implementation is new; no proprietary waveform or voice bank used.
The uniform-tube regression verifies quarter-wave resonance peaks at
500, 1500, and 2500 Hz relative to inter-resonance points. Actual
OBS playback, deterministic scores, invalid-score rejection and
cache replay are verified. Nasal regression checks exact oral-only
response with the branch closed, independent nasal radiation and changed
oral response when opened, and nasal dominance with an oral constriction.
Stop regression verifies closure then release, all fourteen new phonemes
render distinct sample sequences, and actual OBS nasal score playback
passes. Historical listening comparison remains open.

## MRI-derived anchor vowel geometry

The optional **Vocal tract geometry → MRI-derived anchor vowels
(experimental)** profile replaces IY (/i/), AA (/ɑ/) and UW (/u/)
with geometry based on one male speaker's published MRI measurements.
Both manual score and automatic text use the same profile, including
transitions toward these vowels. The original illustrative geometry
remains the default; all other phone targets are unchanged.

Source: B. H. Story, I. R. Titze and E. A. Hoffman, "Vocal tract area
functions from magnetic resonance imaging", JASA 100 (1996), 537–554,
doi:10.1121/1.415960. Numerical areas transcribed from the authors'
April 1996 NCVS Status and Progress Report 9, Table 3, and recorded
formant references from Table 4:
https://ncvs.org/archive/ProgressReports/NCVS%20Status%20%26%20Progress%20Report%20Vol.%209%2C%20April%201996%20copy.pdf

The 42/44-section measured area functions (0.396825 cm spacing) are
normalized to the existing fixed 17.15 cm oral tract and reduced to
ten equal sections by overlap-weighted harmonic averaging. This
preserves series acoustic inertance in the reduction, but not the
full measured geometry or original length. No fitted formant filters,
third-party voice samples or proprietary data are included.

Native waveguide impulse-response peaks, sampled at 5 Hz intervals:

| Phone | Recorded F1/F2/F3 (Hz) | Original | MRI-derived |
|---|---|---|---|
| IY | 333/2332/2986 | 255/2425/2715 | 220/2395/3255 |
| AA | 754/1195/2685 | 775/1520/2545 | 875/1265/2845 |
| UW | 389/987/2299 | 280/995/2680 | 400/975/2680 |

Mean absolute relative error across the nine peaks decreases from
13.01% to 10.46%. Some individual peaks worsen, particularly IY F1
and AA F1. This is not an intelligibility or listening result; the
model's coarse resolution, fixed length, approximate boundaries,
radiation and source still matter. Higher-resolution waveguides
using original measured lengths and further measured vowels are
a better next target than further hand-tuning these three profiles.
The measured speaker is not IBM 704 or Dandy 704 voice data.

## Higher-resolution MRI-derived geometry (experimental)

Select **MRI-derived 40-section waveguide (experimental)** in Vocal
tract geometry, for either manual score or typed speech. This is an
opt-in profile; the original illustrative and ten-section measured
profiles are unchanged. A shared power-normalized scattering solver
runs at a nominal 80 kHz internally with 40 oral and 28 nasal sections. The
default oral length remains 17.15 cm and the nasal branch remains
at 40% of the oral tract; the measured speaker's original differing
tract lengths are not reconstructed. The same 42/44-section IY/AA/UW
measurements are reduced to 40 sections using the existing
inertance-preserving harmonic average. Other phones and nasal cavity
are piecewise expansions of the illustrative shapes, not new
measurements. Propagation loss is adjusted per section to preserve
the original attenuation over physical distance. Noise excitation and
the radiation derivative are scaled for the internal sample rate.

A centered offline 127-tap Blackman-windowed sinc low-pass at 8 kHz
returns 20 kHz PCM, preserving duration, the existing packet clock
and score/replay/repeat semantics. Calculated filter response is
-78.5 dB at 10 kHz. No runtime download or external synthesizer is
needed for manual scores. The text mode continues to use only
pronunciation symbols from the bundled offline helper.

Measured response using the same native impulse-response peak
procedure and reference formants above (Hz):

| Phone | Recorded F1/F2/F3 | Ten-section MRI | 40-section MRI |
|---|---|---|---|
| IY | 333/2332/2986 | 220/2395/3255 | 215/2400/3445 |
| AA | 754/1195/2685 | 875/1265/2845 | 820/1210/2885 |
| UW | 389/987/2299 | 400/975/2680 | 380/925/2725 |

Mean absolute relative error: illustrative 13.01%, ten-section
MRI 10.46%, 40-section MRI 10.92%. The higher spatial resolution
improves AA's first two peaks but does not improve every formant.
It is not a generally more accurate speaker model or a demonstrated
intelligibility improvement. The following physical controls add
experimental variable length, boundary damping and lateral articulation;
speaker-specific measured geometry and listening comparisons remain open. Do not fit unrelated physics to these three
vowels solely to minimize the aggregate error.

All three native tract profiles now check the source's cancellation
generation at bounded sample intervals during synthesis, decimation,
normalization and PCM conversion. Cancelled or rejected work does not
replace the previous successful PCM cache. No change to the historical
SAM renderer's interruptibility.

Local verification: the native audio regression exercises manual
and typed high-resolution rendering, explicit rise/fall glides in all
profiles, deterministic output, bounds, rejection and cooperative
cancellation. Eight representative legacy PCM renders are byte-identical
to the previous source compiled with the same compiler. A standalone
ASan/UBSan stress probe rendered all 34 phones and a maximum-length
nine-second score, and cancelled during decimation without modifying
the cached PCM. Physical listening, exact historical voice fidelity,
native platform builds and desktop UI qualification remain open.

## Physical voice shaping (all tract profiles)

The **Physical voice controls (Kelly–Lochbaum)** property group applies
to manual scores, typed phrases, and typed speech sequences. Settings
are captured at Speak time; changing them does not automatically speak
or rerender a cached Replay. Other engines are unaffected.

| Control | Default | Range / behavior |
|---|---|---|
| Oral tract length | 17.15 cm | 14–22 cm; also scales nasal and lateral path lengths proportionally |
| Glottal open quotient | 60% | 30–85% of the excitation cycle |
| Glottal breath noise | 0% | 0–100% of the bounded aspiration control |
| Nasal coupling strength | 100% | 0–200% of each phone's existing velum target |
| Frequency-dependent lip and nose reflection | Off | Aperture-dependent low-pass reflection |
| Lateral /L/ articulation | Off | Parallel equivalent lateral acoustic passage |

Length changes the internal propagation rate to round(c N / L), with
c=343 m/s and N=10 or 40. The glottal oscillator and all timing use
that rate. Cumulative phone boundaries are rounded once on the
internal sample grid. A centered 127-tap, 256-phase windowed-sinc
resampler (one phase for integer ratios) returns the exact requested
duration at the existing 20 kHz PCM output clock. The low-pass cutoff
is min(8 kHz, 0.4 times internal rate). Propagation attenuation is
normalized per distance; noise and radiation derivative are scaled
with the internal rate. This models a global length adjustment, not
independently measured lengths for each vowel, nor a variable-length
tract during a single utterance. With the constant-reflection uniform
tube, first resonance measured 610, 500 and 390 Hz at 14, 17.15 and
22 cm respectively. Rendered 125 Hz tones retain periodicity and
duration across all three profiles and length endpoints.

The open quotient modifies the raised-cosine excitation, independently
of the phase-continuous pitch control. A separate deterministic noise
stream adds glottal aspiration gated by the voiced open pulse.
Nasal coupling scales the existing phoneme-specific acoustic velum
aperture (bounded to 3 cm²); it does not nasalize a vowel with a
closed velum. This is acoustic wave scattering, not fluid simulation.

The optional open-end approximation uses a one-pole reflection with
pole exp(-c/(r fs)), where r is circular-equivalent aperture radius
and fs is the internal rate. Negative DC reflection remains -0.92
at the mouth and -0.90 at the nose; magnitude decreases with
frequency. The mouth aperture follows the interpolated geometry and
the nasal aperture is fixed. This is a new simple heuristic inspired
by frequency-dependent waveguide reflectances (J. O. Smith,
[Passive Reflectances](https://www.dsprelated.com/freebooks/pasp/Passive_Reflectances.html)),
not a calibrated radiation impedance or a measured human boundary.
Fixed-area reflection is passive; no general time-varying
passivity proof. The outgoing-wave radiation derivative remains
approximate. At 80 kHz internal rate, measured reflection magnitude
for a 5 cm² aperture was 0.919 at 200 Hz and 0.543 at 6 kHz,
versus 0.894 at 6 kHz for a 0.2 cm² aperture.

The optional lateral model creates an extra uniform bidirectional
tube of four coarse section lengths (16 sections in the 40-section
model) between the junctions after the sixth and ninth coarse oral
sections, bypassing the near-closed tongue section for L. Both
junctions use power-normalized three-port scattering. The side area
interpolates toward 0.8 cm² on L and toward zero on other phones.
Isolated branch energy is cleared when fully closed; it is not a
nasal path. The geometry is illustrative, not measured bilateral
tongue morphology. In an occluded uniform tube the mouth impulse
energy changed from 0.2414 to 1.2552 when opening the bypass, with
zero nasal output. The default L and oral-only vowels are preserved
when the relevant controls are off.

All six settings default to the prior behavior. Fifteen representative
default renders (five scores across all three profiles, including
pitch glides) were byte-identical to the previous compiled source.
The real libobs test checks reflection, length, pitch and duration,
lateral/nasal isolation, parameter bounds, and actual manual/text
playback with combined controls. A standalone ASan/UBSan stress probe
rendered all 34 phones in 18 combinations of profile, length and
open-quotient endpoints, with radiation, lateral, aspiration and
nasal coupling enabled, plus a nine-second maximum-length score.
Cancellation and invalid settings left output intact. Subjective
intelligibility, measured speaker-specific articulation and historical
voice fidelity are still unqualified.

## Kelly–Lochbaum typed speech (experimental)

Select **Kelly–Lochbaum — text (experimental)** and type English
in the ordinary text field. The bundled eSpeak engine is invoked
with quiet phoneme output, explicitly separated mnemonic tokens
(-q -x --sep=_). It supplies only pronunciation symbols; no eSpeak
PCM is rendered into the vocal tract voice. A bounded native mapper
translates known symbols into the physical tract's manual score.
Diphthongs and affricates use successive area targets, primary and
secondary stress increase duration and pitch, clause boundaries add
rests, and the common Pitch/Speed controls set baseline frequency
and duration. Added approximate R, ER and AO targets. Unknown
tokens or oversized scores reject the phrase rather than silently
drop sounds. The existing manual score remains independent of
eSpeak. Automatic mode uses the bundled offline helper, including
the existing sequence, tempo-relative rests and repeat controls.
SAM-specific phonetic/singing switches remain separate; manual
scores support precise pitches and durations. This is a new English
pronunciation front end, not recovered IBM or Dandy data, and its
pronunciation and acoustic quality require listening qualification.

## TI TMS5220: typed speech (new analysis front end)

Choose **TI TMS5220 — text (new LPC encoder)** to synthesize ordinary
supported English text using the native chip. The bundled Classic eSpeak
voice supplies temporary speech PCM, never the final output. The native
encoder resamples it to 8 kHz with a windowed-sinc anti-alias filter,
analyzes 25 ms frames with a 37.5 ms Hamming window, estimates voiced
pitch by normalized correlation, and calculates reflection coefficients
using stabilized Levinson-Durbin recursion (10 voiced / 4 unvoiced).
The energy, pitch and reflection indices are selected from the exact
TMS5220 coefficient tables; energy uses the prediction residual and
actual chirp/noise amplitude estimate. Silence uses zero-energy frames.
The packed LPC data is validated and decoded by the same native
TMS5220 implementation as the raw mode. Final PCM is cached at 8 kHz.
No new executable or runtime setup is needed beyond the included speech
runtime. Missing runtime is reported explicitly.

Text pitch and speed are applied to the analysis voice. This mode shares
the existing phrase sequence, rest, repeat, replay and playback controls.
Each phrase is bounded to nine seconds of input and under ten seconds
of decoded PCM; aggregate sequence cap is 20 seconds. There is no
separate original TI pronunciation dictionary or commercial voice
bank. This is a new speech analysis front end to authentic chip
synthesis, not the original Echo II, Speak & Spell or Textalker voice.
Intelligibility and fidelity to historical recordings still need
listening tests. Background worker only; not a new real-time effect.

For encoder context, see BlueWizard
(https://github.com/patrick99e99/BlueWizard) and speakie
(https://github.com/raphlinus/speakie), which document independently
developed TMS5220 speech encoders. Our implementation uses its existing
vendored chip tables and standard LPC mathematics, not copied encoder
source.

## TI TMS5220: native speech chip synthesis

Select **TI TMS5220 — native LPC frames** and supply hexadecimal
SPEAK EXTERNAL frame bytes (LSB-first within bytes; fields encoded
most-significant bit first). Whitespace between bytes is allowed.
The native MAME-derived standalone C core from EchoTalk is compiled
into HyperDSP, including the TMS5220 coefficient and chirp tables,
FIFO and lattice-filter synthesis. The output is rendered at the
chip's nominal 8 kHz (640 kHz clock), then sent to OBS at that rate.
The wrapper validates frames, limits duration to under ten seconds,
requires an explicit stop frame and retains the last successful render
on rejection. No text conversion, external executable, vocabulary ROM
or Textalker binary is involved. Sequence mode and SAM-specific
phonetic/singing settings are rejected in this mode. Pitch/speed and
mouth/throat text controls do not rewrite LPC parameters. Playback
volume, repeat, sample hold and DAC resolution remain available.
Set DAC resolution to 16, sample hold to 1 and volume to 1 to avoid
extra coloration; playback retains the normal 3 dB headroom.

Original synthetic regression fixture (not a historical phrase):

```text
c328263cdc1c4f631ad398c634a6318d694c631ad398c634a6118062c223108108442002f0
```

The independently compiled upstream core rendered 4801 samples,
FNV-1a of little-endian PCM16 f34a0e686d649aef; the integrated
renderer exactly matched it. Actual OBS captured 28710 frames at
48 kHz. This establishes reference-core parity for that fixture,
not full hardware or Echo II/Textalker voice parity. The pinned
upstream C core is unchanged, including its MAME-compatible fast-start
behavior and omitted external VSM interface. See
third_party/tms5220/PROVENANCE.md and its original license notices.

The Echo II Textalker TTS software supplies its own original rules
and voice data; emulating the chip does not recreate those tables.
A faithful text front end and independent hardware recordings remain
separate research milestones. No Textalker or proprietary voice ROM
is bundled.

## Using the first implementation

Add **HyperDSP Retro Speech** as an audio input, activate/enable it,
enter supported text and select Speak. Edits and scene loading never
automatically speak. Replay uses the last successful render with the currently selected playback coloration and repeat settings; Stop cancels
queued work and further audio packets. Refresh status reports asynchronous
render/playback state. A missing backend is explicitly unavailable; no
substitute voice is generated.

The experimental SAM v1 library is separately supplied, never compiled
into HyperDSP. Use **Add SAM v1 historical bridge file…** or its folder button in Retro Speech and place the
trusted local bridge under runtimes/sam, named libvoice_sam_experimental.so
(Linux), voice_sam_experimental.dll (Windows), or
libvoice_sam_experimental.dylib (macOS). Restart OBS. It must export
voice_sam_abi_version (returns 1) and voice_sam_render (ABI below).
The standard build loads it lazily on Speak; no scene-controlled library
path or system-wide search is accepted. No redistributable bridge download
is offered because historical source licensing remains unresolved.

```cpp
unsigned voice_sam_abi_version();
int voice_sam_render(const char* text, unsigned pitch, unsigned speed,
    unsigned mouth, unsigned throat, int sing, int phonetic,
    uint8_t* out, size_t capacity, size_t* written);
```

A successful render returns 0 and 1–220500 unsigned mono 8-bit samples
at 22050 Hz. Text is limited to 1–80 supported ASCII characters (at least
one letter or digit); the four controls are 1–255. SAM backend rendering is
serialized on source workers, with one latest request per source. Playback
uses 20 ms timestamped packets at the original sample rate and a fixed
3 dB headroom before OBS resampling. The reference PCM remains unchanged
until this output conversion. OBS routes the audio normally. Stop or
deactivation cancels delivery at packet boundaries; a native render already
executing must return before its worker can exit. The historical parser
is experimental, not exhaustively safe or interruptible. Do not enable
this backend for unattended or untrusted text. No backend code or binary
is bundled here.

## Retro playback and repeats

The original render is cached losslessly as signed PCM16. SAM unsigned 8-bit samples are widened exactly.
DAC resolution (2–16 bits), sample hold (1–16 native samples), and
playback volume (0–1) apply only to playback. Lower DAC resolution
truncates low bits; holding samples produces a stepped, lower-rate
texture without changing phrase duration. Defaults retain the original
SAM 8-bit texture, no sample hold, and existing 3 dB headroom.

Play count (1–16) and repeat pause (0–5000 ms) reuse the cached render,
not additional engine calls. Speak renders the edited text; Replay
can use new playback controls even if the text has since changed.
Each explicit request snapshots its settings. No autoplay or
unbounded loop. Stop cancels pending repeats and wakes the timed pause;
deactivation also cancels. The output is delivered in normal OBS audio
packets; the pause does not itself emit additional silence packets.

## Programmable speech sequences

Enable **Use speech sequence** and enter one phrase per line.
The ordinary text field and native voice controls remain available.
Each phrase begins with the current voice settings; a directive
can change subsequent phrases:

```text
SYSTEM READY.
@pause 250
@voice 100 60 128 128
PLEASE ENTER YOUR COMMAND.
@pause 150
@voice 64 72 128 128
THANK YOU.
```

The four voice values are pitch, speed, mouth and throat (1–255).
The pause is milliseconds (0–5000) and emits silence in the rendered
sequence. Blank lines and surrounding whitespace are ignored.
Global singing/phonetic mode, DAC resolution, sample hold, volume
and bounded repeat controls also apply. The per-phrase 80-character
limit remains; a sequence supports up to eight phrases, 32 lines,
2048 characters, and 20 seconds total cached native PCM including
pauses. Each phrase is rendered through the same bounded native backend.

The complete sequence is validated and rendered before playback.
Malformed directives and excessive duration reject the whole request,
without playing partial speech or replacing the successful cache.
Replay uses the previous complete render with current playback
controls. Stop cancels future cue rendering and audio delivery; an
already executing native render still must return. This is phrase-level
scripting, not arbitrary code execution, per-phoneme timing, or a
historical voice-bank recreation.

### Rhythmic sequences

Three additional directives support tempo-relative rests and retriggers:

```text
@tempo 120
@repeat 2
SYSTEM
@rest 2
READY
@rest 4
```

Tempo is 40–300 BPM (default 120). Each rest tick is one sixteenth
note, with 1–32 ticks per directive; at 120 BPM four ticks is 500 ms.
Repeat applies only to the next phrase, repeats its native PCM without
a second synthesis call, and counts toward the existing eight-phrase
budget. No extra gap is inserted between retriggers. A dangling or
duplicate repeat directive rejects the sequence. Rests are rounded to
the nearest native sample, and all cues still share the 20-second
total render limit. Tempo controls rest duration, not automatic
time-stretching or placement of speech on a musical beat grid.

## Remaining integration milestones

1. Extend the private backend parser and lifetime audit, particularly
   malformed phonemes, extreme parameters, and bounded render cancellation.
2. Fixed Speak/Replay/Stop actions and manual pitch glides are implemented; extend dynamic text-input integration, phoneme editing and automatic prosody.
3. Qualify real desktop audio, existing filter routing and native platforms.
   Verify the native UI under host themes, including Colorway geometry.
4. Extend independently qualified engines, editable phoneme timing and
   musical controls as their rendering contracts mature. Consider Votrax,
   Klatt speech and IBM 704 research without promising exact commercial
   preset parity.

Keep historical code, ROMs and voice-bank redistribution decisions
separate from local fidelity research. Never silently replace a missing
historical engine with a vaguely robotic voice. No third-party reference
source, binary or commercial voice asset is included in the HyperDSP repository.

## Verified local checkpoint

The registration test failed against the previous module (no Retro Speech
source). The native build then captured 35,203 frames of the HELLO THERE
phrase at OBS's 48 kHz rate. Before the playback-headroom correction,
two resampled samples exceeded full scale; after correction, zero invalid
samples. Speak, replay, stop, invalid text recovery, two concurrently
playing sources and source deletion during replay passed actual libobs
tests. Full Linux Release suite: 61/61, exact required inventory,
45.62 seconds. A separate default build without the reference library
passed the missing-backend test with zero emitted frames. Native-platform
and installed desktop checks remain open. These tests do not establish
arbitrary-input safety of the experimental reference.

The separate [Vocoder filter](vocoder.md) can process Retro Speech directly. The combined local libobs regression captures actual SAM replay through the vocoder, rather than substituting a synthetic speech waveform.

### Native source actions

Compatible local OBS plugins (for example Aftermarket and Timeline) can
discover these fixed actions through `mqr_source_actions_v1(out string json)`
and request one using `mqr_source_action_v1(string id, out bool accepted)`:

| ID | Action |
|---|---|
| speak | Speak configured phrase or score |
| replay | Replay last successful render with current playback settings |
| stop | Stop speech and cancel pending work |

Speak and replay require an active, enabled source. Replay additionally
requires cached successful PCM. No arbitrary text, paths, or shell commands
are passed to the action interface. Speak/replay use the same generation
replacement policy as the source's buttons; accepted means admitted to the
worker, not successfully rendered. Stop invalidates the current generation.
Existing status procedure reports the rendering/playback outcome.

Verification (2026-11-30): missing action discovery reproduced with the
previous module; the updated DSP-only candidate passed the actual libobs
native LPC speak/replay/stop/recovery test, including disabled/inactive
and invalid action refusals. The entire configured 60-test DSP-only suite
passed. This does not qualify additional optional voice packages or the
desktop Builder configuration.

## Expressive speech controls

Kelly–Lochbaum **Text expression** (0–100%) adds phrase-level pitch
declination, stress accents, a late rising question contour, higher
exclamation onset, and continuation contours. The original spelling
and terminal punctuation are used alongside eSpeak's phoneme-only
output; internal punctuation is associated with clause breaks only
when their counts agree. Pitch glides share endpoints inside each
clause; manual scores and the original text mapping are unchanged.
Expression zero is the compatibility default. This is a deterministic
prosody heuristic, not learned natural prosody or a historical voice
reconstruction. Timing remains the existing stress-weighted phone
duration and clause pause model.

Klatt, Classic, Anika Robot and TMS5220 text now expose **Pitch range**
(0–99, default 50) and **Extra word gap** (0–30, units of 10 ms at
normal speed, default zero), mapped to the bundled eSpeak renderer's
actual -P and -g controls. The native raw LPC and SAM paths do not use
these controls. Changes take effect on Speak, not cached Replay.

Core qualification: the same 651 ms phoneme phrase at pitch 64 and
expression 100 ends at 105 Hz for a statement and 177 Hz for a
question; exclamation onset is 167 Hz. Verified identical duration,
continuous pitch endpoints within each clause, deterministic PCM,
bounded extreme settings, and rejection without replacing the score.
Actual OBS source test confirmed distinct statement/question output,
additional Klatt word separation, and no invalid samples. No listening
or intelligibility claim.

## Historical engine assets: SAM and Echo II

The SAM native v1 reference is loaded from the fixed user runtime folder
by the standard HyperDSP module. The local bounded C adaptation is
experimental, not original C64 hardware parity. It is never included in
the public package. The actual external bridge passed the libobs speech
fixture with no build-time SAM flag (873,447 captured frames, zero invalid
samples, including simultaneous instances, replay and rhythmic rests).
See [Runtime setup](runtime-setup.md). Do not distribute the historical
bridge unless redistribution rights are established.

**Echo II — original Textalker emulation (local assets)** uses the
separately built BSD-licensed EchoTalk `say` helper:
https://github.com/dengopaiv/echotalk-gui .
The local reference checkout used for qualification is fcfa728. Its native
helper and firmware-independent text preparation, chunker and disk tests
built and passed. Click **Download EchoTalk / Textalker** to visit upstream and
**Add EchoTalk / Textalker file…** to import into runtimes/echotalk. Place the compatible
say helper (say.exe on Windows), its LICENSE and THIRD_PARTY_LICENSES.md,
and your legally obtained original textalker.dsk there. Linux is the only
platform exercised here. Existing legacy package helper and module-config
disk locations are still supported when no exclusive runtime root is set.
Neither firmware nor helper is automatically downloaded or bundled.
Missing helper/disk is reported without falling back to eSpeak or the
approximate LPC encoder.

The adapter invokes the actual Textalker emulator with its default
6502 engine, 8 kHz output, mapped pitch (24 at the default common pitch)
and independent speed (1x at the default common speed). Phrases are
rendered to a private temporary file on the existing worker, with bounded
time, output size, generation cancellation and strict mono PCM16 WAV
validation. Use DAC resolution 16 and sample hold 1 for least added
coloration. Sequences, rests, replay and repeat use the existing native
playback path. SAM phonetic and singing switches are not supported by
this backend. The original TMS5220 text and raw LPC modes are unchanged.

Qualification boundary: the real SAM-enabled OBS test passed with
1,637,465 captured frames and zero invalid samples, with the actual EchoTalk
helper available but no Textalker firmware. No authentic Echo II audio
render or hardware parity claim is possible until a suitable disk is
supplied and the integration is exercised against it. The SC-01-style and SP0256-style engines above are clean-room approximations, not original ROM-backed hardware emulations. Authentic historical ROM/voice data and other families such as DECtalk are outside this implementation; their code licenses and original voice/ROM rights are separate.

### Native POSIX speech subprocess

Linux and macOS use an absolute executable from the existing fixed runtime
locations with posix_spawn and literal argv, not a shell or PATH lookup.
The worker creates private temporary input files, sets the executable's
working directory and packaged voice-data environment for that child,
and drains stdout with a bounded buffer. Cancellation, a four-second
deadline, output limit, nonzero exit or malformed WAV cannot publish
partial speech. The child is started in its own process group and is
killed/reaped on cancellation or failure. EchoTalk's private WAV file
also has a monitored size limit; its authentic audio still requires
the user's original Textalker disk. This is bounded process ownership
of trusted executables, not an OS security sandbox. The Windows Qt
subprocess path remains available and Windows DSP-only support is
not yet implemented. macOS compilation and runtime qualification
remain pending.
