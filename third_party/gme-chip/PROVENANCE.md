Game Music Emu https://github.com/libgme/game-music-emu
Pinned revision 579fc3b64ae20fe3c1adbd4561c44c9f222136b9.
Selected NES APU, Game Boy APU, PC Engine PSG, Blip_Buffer and shared headers.
LGPL-2.1-or-later per included core source notices. Corresponding source is
included; whitespace normalized only. No emulator CPU, music, BIOS or ROMs.
HyperDSP clock-precision adjustment: BLIP_BUFFER_ACCURACY 16 -> 20;
the adapter's fixed 50 ms buffer fits within the 32-bit time capacity.
No chip waveform, register or oscillator algorithms changed.

Added Nes_Vrc6_Apu and Sap_Apu from the same pinned revision, LGPL-2.1-or-later per source notices; whitespace normalized only.

Added Nes_Namco_Apu and Nes_Fme7_Apu from the same pinned revision. Namco period computation widens the Blip factor multiplication to 64 bits before dividing to support 20-bit clock precision; the underlying hardware frequency formula is unchanged. Whitespace normalized.
