# One HyperDSP build, separately installed external runtimes

All standard builds expose the same Retro Space, Opus Lab, Faust, Csound/Cabbage and
MIDI Instrument source/filter IDs. The previous build gates for these
features are removed. No need to rebuild HyperDSP after adding a runtime.
ROM-free LGPL-compatible EmuSC effect kernels ship as source with their
notices and are always available. Their full emulator ROMs are not included.

Faust, Csound and FluidSynth executable libraries are not linked or
redistributed in the main binary. HyperDSP includes pinned public API
declarations with their original license notices; the runtimes remain
independently installed and licensed. This is a packaging/dependency
boundary, not a claim that those libraries have incompatible licenses.

## Install a runtime

1. Add the desired filter or source in OBS. The Runtime section includes
   its requirements and the official download URL.
2. Click **Download [engine]** (standard Qt-enabled build) to open the
   upstream release page. Use a matching OS/architecture package and version.
3. Prefer your OS package manager or upstream installer for complete
   dependency/opcode/library support. Alternatively click **Add [engine]
   file…**, select the downloaded/extracted compatible local library and
   confirm the copy. The installer accepts only supported filenames for
   the chosen backend and refuses to overwrite an existing file. Use
   **Open [engine] folder** for additional dependencies, notices and manual
   replacement after closing OBS. No archive extraction or execution is
   performed by the import action.
4. Restart OBS, select the trusted local script or SoundFont and use it.
   Missing runtimes leave the two script filters dry and the instrument
   silent, with errors in source properties; saved IDs do not disappear.

| Runtime | Official downloads | Required ABI | Linux packages (Debian/Ubuntu family) |
|---|---|---|---|
| FluidSynth | https://github.com/FluidSynth/fluidsynth/releases | 2.x, libfluidsynth.so.3 | libfluidsynth3 |
| Csound | https://github.com/csound/csound/releases | 6.x, double precision | libcsound64-6.0 (plus standard opcode libraries) |
| Faust | https://github.com/grame-cncm/faust/releases | 2.x interpreter, libfaust.so.2 | libfaust2 or libfaust2t64 |

No automatic downloads, system installs, external executable execution or
arbitrary scene-defined library paths. Users must choose trusted packages.
Runtime folder is OBS's HyperDSP module config path under runtimes/<backend>.
On Linux a typical location is ~/.config/obs-studio/plugin_config/hyperdsp/
runtimes, depending on OBS configuration. Use the actual displayed path.

Runtime filenames searched in the backend directory and trusted OS loader
locations:

| Backend | Linux | Windows | macOS |
|---|---|---|---|
| fluidsynth | libfluidsynth.so.3 | libfluidsynth-3.dll, libfluidsynth.dll, fluidsynth.dll | libfluidsynth.3.dylib, libfluidsynth.dylib |
| csound | libcsound64.so.6.0, libcsound64.so.6 | csound64.dll, libcsound64.dll | libcsound64.6.0.dylib, libcsound64.dylib |
| faust | libfaust.so.2 | libfaust.dll, faust.dll | libfaust.2.dylib, libfaust.dylib |

Dependent libraries must also be resolvable by the OS loader. Copying one
library is not a replacement for installing its dependencies; standard
installers are recommended. Windows and macOS filenames are candidate
paths, not yet tested platform support. Linux system runtime loading
is qualified locally. Use an absolute HYPERDSP_RUNTIME_ROOT environment
variable for an exclusive alternate root (no system fallback), e.g. for
a portable installation or a hermetic test. Only the user controls this
environment or the global config directory; scenes cannot select code
library paths. Loaded runtimes remain alive until module unload.

Developer-only HYPERDSP_TEST_EXTERNAL_RUNTIMES and HYPERDSP_TEST_SOUNDFONT
select real-runtime test fixtures, not different feature sets. The
missing-runtime test and native Retro Space tests always run.

## Distribution boundary

Do not bundle original commercial ROMs, proprietary voice data, unknown
sample libraries or historical code without a compatible redistribution
license. Offer user-supplied local assets or independently installed
packages. Keep source IDs and settings consistent. Compatible upstream
DSP should ship normally with corresponding source and notices.
Do not make backend trust or missing-runtime checks disappear merely to
unify features. Opus Lab is included by default from a pinned source
archive; standalone RtAudio audition/DPF exports are
developer/export targets, not alternate required HyperDSP builds.


## Historical speech engines

Retro Speech includes SAM and Echo II in the same engine selector.
SAM uses a separately supplied ABI-v1 bridge in runtimes/sam; no authorized
redistributable binary download is established. The properties identify the
required library, provide an Add file action and open its folder. EchoTalk has an upstream download
link and Add file action for the runtimes/echotalk folder: say (say.exe on Windows), its
notices and a legally obtained Textalker disk. No original firmware is
provided. The older EchoTalk locations are still recognized outside
exclusive runtime-root mode. See [Retro Speech](retro-speech.md).

The import action checks filename, file type, readability and size (4 MiB
for Textalker disks, 512 MiB for other accepted files). It does not
authenticate binaries, establish licensing or prove ABI compatibility.
The normal runtime checks still apply when the user selects the engine.
On Unix, an imported EchoTalk say helper receives owner execute permission.

### Import qualification

Linux Qt-enabled OBS build: property registration, correct target copy,
duplicate refusal with original bytes preserved, rejected wrong backend
and relative roots, bounded disk size and helper execute permission.
The same import implementation copied real Faust 2.70.3, Csound 6.18.1,
FluidSynth 2.3.4 and the existing private SAM v1 bridge into an isolated
exclusive runtime directory. Actual libobs audio tests passed for each
copied library (including real ALSA sequencer input for FluidSynth).
No historical binary or ROM was added to the repository. The import
dialog was not manually exercised in the installed desktop OBS; the
shared import implementation and OBS property registration were tested.


## Optional VGZ decompression

Chip Lab's VGM parser is built in and requires no player or external
service. Compressed VGZ input additionally requires zlib detected by
CMake at build time (on Debian/Ubuntu/Mint, the development package is
`zlib1g-dev`). If zlib is unavailable, use a locally decompressed VGM
file; all other bank formats and native chip engines remain available.
The importer enforces a 16 MiB decoded-file limit.
See [VGM extraction](chip-lab.md#extract-fm-instruments-from-vgmvgz-logs).
