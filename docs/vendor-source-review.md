# Vendored source qualification review — 2026-12-06

Publication checkpoint 030fa99. All 137 scanner findings in 36 files were matched against the exact committed lines and the pinned upstream source (whitespace normalized for comparison). Four upstream source trees were read at their recorded Git revisions; runtime SDK declarations were retrieved at the pinned release/revision. This establishes inherited-line provenance, not equivalence of every surrounding algorithm or hardware fidelity.

56 findings are register-bit notation, five are hardware/DSP terminology, and 76 are upstream notes or approximations requiring retention. Do not edit the original annotations to make a lexical scan pass. No blanket exemption, scanner change or push bypass was applied.

## Known boundaries

- EmuSC: firmware reverb character transition timing is not reproduced exactly.
- GME: upstream Game Boy output-level and PC Engine noise/LFSR assumptions remain; Atari SAP filtering has documented limits.
- reSID: filter measurements, 8580 model and sampling/implementation notes remain as supplied upstream.
- ymfm: OPQ timers and OPZ fixed-frequency/reverb details have unresolved upstream annotations; OPX/OPZ internal register mappings are implementation representations, not claims of measured hardware parity.
- Runtime SDK headers: inherited documentation and platform capability notes remain intact.

The adapter and instrument regression tests establish actual synthesis, routing and continuity for their exercised cases, not chip-exact equivalence across all registers.

## Reviewed committed file digests

| File | SHA-256 | Matched lines/findings |
|---|---|---:|
| `third_party/emusc-effects/reverb.cc` | `9a0042272163c60ffe9562916f3cf57aab5671f283abc3ebae62f89779512155` | 1 |
| `third_party/gme-chip/Blip_Buffer.h` | `cf903642c69c5037cf9de99cf3321a04717a1c85405a17df9415e80676b005a6` | 1 |
| `third_party/gme-chip/Gb_Apu.cpp` | `717f1e3b9f9afd0ec7a100d6d66ab4b09eeaf4edf0b4715ebf4b36d4c25cca78` | 2 |
| `third_party/gme-chip/Hes_Apu.cpp` | `bd81a8fa7d646b69e719e8716caa40db0c5750e3dea36f106aaef49daab0303e` | 3 |
| `third_party/gme-chip/Nes_Apu.cpp` | `2d6438af46833c8c093e1002891f3086a8eee3f082fb88c4441e085057f9499f` | 1 |
| `third_party/gme-chip/Nes_Apu.h` | `bd98171f18e41e25cad6c6c758b43393429addfb7eae78813da5258853854dec` | 1 |
| `third_party/gme-chip/Nes_Oscs.cpp` | `3a46144ac516b7bb497a06c8942f76ebea1072362ebb0810e8788213ed42dc4a` | 3 |
| `third_party/gme-chip/Sap_Apu.cpp` | `5556fbc9ba5b25b42e1eab09e20830e5070a42fe5d9d42873c23907802f681ef` | 2 |
| `third_party/gme-chip/blargg_source.h` | `ec7a8d1b5f119a9565547084c98a6e622acc299b152e21f8882602be4905d933` | 1 |
| `third_party/resid/dac.cc` | `1b1133be332283dad798234fad913094e3ac222bb49f5be6a14d58e9842034fb` | 1 |
| `third_party/resid/envelope.cc` | `35a0c17737ec37aeb40a929ddac28a4f20885e73e4478e8aacd15f50ba172dc9` | 1 |
| `third_party/resid/envelope.h` | `52fdf21883cd05110e78a7fbb98f215cb950c2eb83574153e38bf0d9f1e7c0da` | 1 |
| `third_party/resid/filter.cc` | `ab6d96909324ca93f9606d830d7d363750f0c3af31211c34d64d30b776277ffc` | 7 |
| `third_party/resid/filter.h` | `61eb34bb7f104cc4a14e73eb940a0e5737b94e0c126075320702e426624b89ef` | 6 |
| `third_party/resid/filter8580new.cc` | `9cf74ffd24177d64f8b47583740b47830a84c804f9b1968715ccccedf05bbf92` | 3 |
| `third_party/resid/filter8580new.h` | `74d305bf371360948376b0a67144e9d563862e0e10f675156e0bba6b31812cd0` | 2 |
| `third_party/resid/sid.cc` | `a8b780d55c3a2ee8c34e1fd3c669ad25c35b585e3275043d0cd68efd57b8958c` | 3 |
| `third_party/resid/sid.h` | `68ca9a9ff517115b0b25d79d3aea66e7fea993fa722cd1c68ca21e40bd4fdc62` | 1 |
| `third_party/resid/wave.h` | `8b916531e274c97d5eb651ed546c02ec5f8ac7a6a024d6a4db97602dd147cf9f` | 1 |
| `third_party/runtime-headers/csound/sysdep.h` | `d816a677446e585ed57498ffc665131c76cb483fa40878651834c6924adc23a8` | 1 |
| `third_party/runtime-headers/csound/text.h` | `dbec69f201745c63f4bec200206d34d025b30fbbb01b3c40910fc16b7ab72823` | 1 |
| `third_party/runtime-headers/fluidsynth/fluidsynth/audio.h` | `14cb3bce21b26404f8284b32fbf01176f690dbc90a6347ceb4610730035b82c3` | 1 |
| `third_party/runtime-headers/fluidsynth/fluidsynth/settings.h` | `d23291193357fcaaa8e60b30b6a493e916eb7d9d2e7a45cf35d5ee93417c72e9` | 2 |
| `third_party/ymfm/src/ymfm_adpcm.cpp` | `74e5ded129ea7e532112e5b637d0a7bd4e127fd83331f1fac32011723051d4e0` | 3 |
| `third_party/ymfm/src/ymfm_adpcm.h` | `5933691971493b853a9be443f6e6fd74f63869aa21225f66dd89fc20de20914d` | 3 |
| `third_party/ymfm/src/ymfm_fm.ipp` | `4fb7fe59d4494a19e9f9c7888eb644a63d86e109fdefb27a8117bf6a5f6ab4b9` | 2 |
| `third_party/ymfm/src/ymfm_opl.h` | `b01d13720c61cf040d10a2e68ee3e002e4467b9c795978514d58be6245dcbda5` | 6 |
| `third_party/ymfm/src/ymfm_opm.h` | `cab750257fe757cdab52fcf01917777c2b926ffa4c0aa2c8c9c714784e9aee7b` | 6 |
| `third_party/ymfm/src/ymfm_opn.cpp` | `8734c6d5a6e1bf49a08eeb33d260d39c17cd1d26f5db506e5d0d3e416913b489` | 1 |
| `third_party/ymfm/src/ymfm_opn.h` | `1950990c3ea0c6d492a20f66a683a372a7367ef39f7830aa65b20a20d1bcbef5` | 11 |
| `third_party/ymfm/src/ymfm_opq.cpp` | `3c02b56e89fd8f07df0460b0795809cc1cd9d69a748bbc4f27861a9c1df39fde` | 1 |
| `third_party/ymfm/src/ymfm_opq.h` | `d2502d688f98004172b2b74065bd3a6a88dd517341ef14e90e2d8f936b02260b` | 11 |
| `third_party/ymfm/src/ymfm_opx.h` | `8264cafdb86e2e635e99bdc7cca712e5354a93008f50ce63c013a9cf822fe02b` | 13 |
| `third_party/ymfm/src/ymfm_opz.cpp` | `9df7d0abc85beb49c1f54597b0d05058fd4d06cad970e4bee3fff05fc520d273` | 3 |
| `third_party/ymfm/src/ymfm_opz.h` | `448eaebae814c8c398d708903ca1981a2724dbdbb0a51de949bb0b8a3832d9e6` | 18 |
| `third_party/ymfm/src/ymfm_pcm.h` | `d738b45f9406da413d29334ec062f217c42811af68ffa599ae4a2dc839cc2200` | 13 |

Full line-by-line evidence retained in the local reconciliation receipt, SHA-256 `e1d60f613f03d7b77b2d9ac56f31eff96e55397b40bb25da45f625fca8c8b2e2`. This review does not authorize changing the global guard.
