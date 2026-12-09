# EmuSC integration decision and feasibility evidence

Reference: https://github.com/skjelten/emusc/tree/v0.7.0
Pinned revision f503c9be3368370920055472599af9f2df78f623.
libEmuSC LGPL-2.1-or-later; desktop application GPL-3.0-or-later.

## Decision

Do not add the complete synthesizer to the existing Space or Time engines.
Use the real reverse-engineered SC-55 effect kernels as an independent
ROM-free Retro Space backend first. Keep the existing generic Space, Time
and convolution effects unchanged. The original SystemEffects mono-folds
each send bus and combines chorus-to-reverb send at the native 32 kHz
clock. Preserve that topology in the first adapter; document stereo
input folding rather than claiming independent stereo processing. Offer
separate dry gain, chorus/reverb send levels and wet return mix.

The complete MIDI instrument should be a later optional source, not an
audio filter or a dependency of every HyperDSP build. The full Synth
takes midiMutex during rendering and allocates Note objects for new
notes. Keep all MIDI and rendering on one owning worker, with bounded
timestamped MIDI and audio queues. User supplies compatible CPU,
control and PCM ROMs; no ROMs downloaded or bundled. v0.7.0 identifies
support for SC-55 mkI v1.21 and mkII v1.01, with known envelope,
portamento, aftertouch and polyphony limitations. GS-GM/MT32 sound-map
options are not equivalent to emulation of other hardware.

For a ROM-free playable instrument path, consider FluidSynth with local
licensed/user-supplied SoundFonts. It is a distinct renderer, not an
SC-55 emulator. The workstation has libfluidsynth.so.3, librtmidi.so.6
and GM SoundFonts; development headers and asset redistribution terms
were not qualified. SpectMorph belongs in a distinct spectral synthesis
backend, not the Sound Canvas effect code. Native MIDI transport can
eventually be shared by these instrument backends and DPF exports.

## Reproducible probe

Full upstream libEmuSC shared library built in an isolated Release build.
No ROM was used, so that build is not a synthesizer playback test.

The following probe reads the exact upstream Git objects, adapts only the
Settings dependency and namespace in temporary copies of chorus/reverb,
and links the original DSP algorithm bodies against a 12-parameter
ROM-independent provider. No ROM, upstream changes, network, or install
needed to execute the probe with a prepared checkout.

    python3 tools/probe-emusc-effects.py /path/to/emusc
    python3 tools/probe-emusc-effects.py /path/to/emusc --sanitize

Both runs passed on Linux. The unadapted API fails to compile the fixture.
The optimized and ASan/UBSan adapted runs verify distinct responses for
all eight characters, finite bounded output on the tested impulse,
zero wet output at level zero, exact quarter-energy at half level,
delay-time-dependent onset, stereo chorus, chorus level and nonzero
chorus-to-reverb send. At native 32 kHz, character 6 with time 64
and feedback 32 had first significant output at sample 7182 (224.44 ms),
character 7 at 3598 (112.44 ms). These are fixture measurements, not
hardware comparisons or guaranteed algorithmic latency. No physical
listening, arbitrary parameter stability or callback timing claim.

## Implementation sequence

1. Establish a reviewed, pinned LGPL source acquisition and patch path.
   Separate the two kernels from ROM-backed Settings via explicit typed
   parameters. Keep upstream notices and modifications, document
   redistribution/relinking obligations; do not copy GPLv3 frontend.
2. Build a streaming 32 kHz adapter with bounded preallocated input and
   output resampling; use existing libsamplerate where its actual
   streaming latency and callback cost qualify. Preserve filter state
   over arbitrary host partitions and ordinary control changes. Determine
   fixed host-rate latency and align dry path. Use control cadence of
   256 native samples, not host samples. Validate mono/stereo input and
   explicit channel-pair mapping before claiming surround.
3. Expose native Retro Space filter and preset characters. Provide wet
   return mix, input/output trim, native 0–127 parameter controls,
   chorus send and ROM-free defaults. Separate character changes from
   continuous edits; qualify safe reset/crossfade, bounded feedback,
   nonfinite rejection and control transitions. Upstream character
   change resets the ring immediately; upstream TODO describes firmware
   fade/silence not currently reproduced.
4. Test native-rate reference parity, 44.1/48/96 kHz reblocking,
   latency, tails, extreme controls and real libobs audio; audit
   callback allocations and deadline timing. Only then admit a graph
   node with known latency and expose shared metadata / DPF adapters.
5. Add optional MIDI instrument worker separately, with note-off/panic,
   program/bank changes, SysEx bounds, missing-ROM errors, bounded
   queues and actual playback from a user-supplied valid ROM set.
   Do not claim hardware fidelity without comparison.

## Follow-through

The native Retro Space filter and streaming 32 kHz adapter are now
implemented. See [Retro Space](retro-space.md) for build, controls,
numerical/OBS/allocator evidence and remaining qualifications. The full
EmuSC synthesizer is still a separate future backend. ROM-free Retro Space
is now built by default. The initial
[shared MIDI instrument source](midi-instrument.md) now uses FluidSynth
with actual local SoundFont and ALSA/OBS verification.

Retro Space reverb character changes now fade the old reverb return over 256 native samples (8 ms at 32 kHz), reset the character only at zero return, and fade in over another 256 samples. Dry and chorus returns are not faded. Reverting the request before the switch restores the old return without resetting its tail. This is a host-side smoothing policy, not exact firmware timing. The native PCM regression compares the old tail against its expected gain envelope and verifies silence at the switch.
