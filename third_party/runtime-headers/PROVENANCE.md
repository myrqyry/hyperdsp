# External runtime SDK declarations

No executable code or third-party runtime binaries are bundled here.
Headers from the upstream public SDKs used in the real local integration tests:
- Faust v2.70.3: https://github.com/grame-cncm/faust/tree/2.70.3/architecture/faust
- Csound 6.18.1: https://github.com/csound/csound/tree/6.18.1/include
  Double-precision generated float-version.h and version.h match that release.
- FluidSynth v2.3.4 (5ecdc4568e45123216c6888892caad07918ef127):
  https://github.com/FluidSynth/fluidsynth/tree/v2.3.4/include
  fluidsynth.h and version.h generated from upstream CMake templates.
Original copyright/license notices retained. Whitespace normalized only
outside the generated configuration headers. See individual headers for
LGPL-2.1-or-later, exceptions and other applicable terms.
External libraries remain user-provided and separately licensed.
