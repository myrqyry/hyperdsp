Stella https://github.com/stella-emu/stella
Pinned revision 930fa6ea2338a54c1b6f80f756f70597a5d16ece.
Selected src/emucore/tia/AudioChannel.hxx and .cxx, GPL-2.0 per
upstream License.txt. Original copyright retained. Adapted to remove
serialization/emulator dependencies, isolate namespace and use C++20
standard integer types. No changes to divider, pulse or noise logic;
unreachable switch default uses break for C++20. No console ROMs.
The HyperDSP adapter clocks the two channel phases at Stella's
documented color-clock positions and uses a Blip_Buffer mono output
with the same nonlinear summed-DAC formula as Stella Audio.cxx.
