# HyperDSP Surround

Inspired by the feature design of [Aeria Surround Upmix](https://obsproject.com/forum/resources/aeria-surround-upmix.2887/),
independently implemented against supported libobs source/filter APIs.
No master audio callback patch, private struct access, forced layout, or
upstream source copied. OBS settings determine the actual output layout.

## Usage and contracts

- Add HyperDSP Surround to an audio source. Bypass is the default.
- Configure OBS for 5.1 (FL FR C LFE RL RR) or 7.1 (adds SL SR).
  Other layouts, missing planes or unsupported sample rates bypass.
- Stereo-safe and Immersive explicitly interpret FL/FR as the stereo input;
  other existing planes are replaced. Do not apply these modes to material
  that should retain native surround. Direct preserves each existing plane
  and applies the shared output trim and per-speaker trim independently.
- Stereo-safe: M=(L+R)/2, S=(L-R)/2, center=C=cM, rear-left=spread*D(S)
  and rear-right its negative. D is a 15 ms integer delay rounded to the
  nearest sample. In 7.1 the rear pair uses 65% of spread and the side pair
  uses 35% of the current S. With k=1/sqrt(2), FL=L-k(C+RL+SL),
  FR=R-k(C+RR+SR); omit side terms in 5.1. This reconstructs the original
  stereo under those exact coefficients at unity output/channel trims.
  The LFE plane is excluded. Other downmix matrices and codec/receiver
  behavior are not guaranteed; this is not a certified Dolby upmixer.
- Immersive adds delayed mid to rear and current mid to side, removes
  the rear compensation, and applies front/back and left/right gain
  factors with sine/cosine endpoint targets normalized to unity at center.
  Total multichannel program power is not guaranteed constant (correlated
  signals, center, LFE and gain changes matter). No stereo-reconstruction
  claim in this mode. Pan positions and gains ramp over 10 ms.
- LFE is a second-order Butterworth TPT low-pass send (40–250 Hz), not
  full bass management: there is no main-channel high-pass crossover.
  Coefficients update only when cutoff changes. Mode/format changes reset
  history; ordinary settings edits preserve it. Fixed delay storage
  is preallocated and no latency is added to the entire source.
- Default global output trim -3 dB; set to 0 dB and speaker trims to 0 dB
  for the exact fold convention. At extreme spread, boosts or immersive
  panning more headroom may be required. No automatic limiter or true-peak
  guarantee. Samples above full scale are not clipped to 1; nonfinite
  inputs become zero and grossly out-of-range samples are bounded to ±16.
- Source-local procedure hyperdsp_surround_status_v1 returns available,
  channels and peak_*/rms_* fields (fl/fr/c/lfe/rl/rr/sl/sr; linear
  amplitude of most recent processed host block). Unsupported, stale
  (>500 ms), disabled, removed or superseded settings are unavailable.
  These are sample peaks, not true peak or loudness.

## Verification

Focused CTests: surround, surround-obs-2, surround-obs-6, surround-obs-8.
Four sample rates from 44.1–192 kHz, both surround layouts, exact delay,
common/antiphase inputs, fold error <= 5.97e-8, bass response, ramps,
packet partition equality, nonfinite handling and missing-plane bypass.
The surround render kernel is compiled without fused multiply-add
contraction so scalar and packet calls round identically.
Actual libobs tests include stereo source conversion to 5.1/7.1, native
multichannel direct trims, disabled and stale meter handling.

Linux callback timing probe (strict; opt-in; repeated identical-settings
publication and telemetry polling, not arbitrary changing settings):

```sh
LD_PRELOAD="$PWD/build/hyperdsp-benchmark-allocations.so" build/hyperdsp-benchmark-audio "$PWD/build/hyperdsp.so" "$PWD" --case surround --frames 120 --rate 96000 --channels 8 --telemetry
```

On local Ryzen 7 7700: 96 kHz/8ch/120 frames idle/edit p99 2.86/3.17 us,
48 kHz/6ch/480 frames p99 7.59/7.62 us. Across 8000 measured callbacks
zero observed allocation/free calls, overruns or analytic fold errors.
These are isolated measurements, not physical speaker/listening tests,
cross-platform qualification or hard realtime guarantees. Standalone native
filter only; graph integration and additional spatial automation are open.
