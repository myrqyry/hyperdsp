# TMS5220 native core
Four-file standalone C core with local unsigned-shift fixes in
tms5220_core.c so negative excitation/clip/output values are never
left-shifted (UB); bit patterns and chip behavior unchanged. From from EchoTalk
https://github.com/dengopaiv/echotalk-gui
commit fcfa72813902c0b0f77e9339f649c2bfd3b312b3,
third_party/tms5220_core. Derived from MAME's BSD-3-Clause
TMS5220 implementation. Original notices retained.
No Textalker binaries, vocabulary ROMs or proprietary voice banks included.
