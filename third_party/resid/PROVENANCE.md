reSID https://github.com/libsidplayfp/resid
Pinned revision 3bf8eff22bc81743d2d5fa089eaf2414bf3ed6e4.
GPL-2.0-or-later per source headers, compatible with HyperDSP GPL-2.0.
siddefs.h generated from upstream template (portable inline configuration,
new 8580 filter enabled); wave*.h generated from included measured waveform
tables via upstream samp2src.pl. No ROM, music or commercial presets.
HyperDSP changes: deterministic instance-local xorshift dither (19-bit
noise preserved; reset index on reset), whitespace normalization.
The original .dat tables are included with the generated headers.

HyperDSP filter initialization correction: initialize per-instance filter fields before calling upstream setters; apply zero DAC bias for every instance after one-time table generation. This initializes both MOS6581 bias and MOS8580 gate voltage consistently instead of only initializing the first instance. No filter algorithm replacement.
