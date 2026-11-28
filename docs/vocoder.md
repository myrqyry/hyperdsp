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

An independently routed external PCM carrier, voiced/unvoiced detection,
per-band controls/meters, MIDI/polyphony, and graph-node integration are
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
