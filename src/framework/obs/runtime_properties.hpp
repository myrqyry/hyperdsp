#pragma once
#include <obs-module.h>
#include "platform/runtime_library.hpp"
namespace hyperdsp::obs_runtime {
struct Info {const char* id;const char* title;const char* url;const char* instructions;};
inline constexpr Info fluid{"fluidsynth","FluidSynth 2.x","https://github.com/FluidSynth/fluidsynth/releases",
    "Install FluidSynth 2.x with your OS package manager (Linux: libfluidsynth3), or place the matching native library and its dependencies in the runtime folder. No SoundFonts are bundled."};
inline constexpr Info csound{"csound","Csound 6 (double precision)","https://github.com/csound/csound/releases",
    "Install Csound 6 with its standard opcode libraries (Linux: libcsound64-6.0). Csound 7 and single precision are not supported by this adapter."};
inline constexpr Info faust{"faust","Faust 2.x interpreter","https://github.com/grame-cncm/faust/releases",
    "Install the Faust 2.x interpreter runtime (Linux: libfaust.so.2, usually libfaust2 or libfaust2t64). Compiler executables alone are not sufficient."};
inline constexpr Info sam{"sam","SAM v1 historical bridge",nullptr,
    "Add your own legally obtained ABI-v1 bridge (libvoice_sam_experimental.so on Linux, voice_sam_experimental.dll on Windows, libvoice_sam_experimental.dylib on macOS). No redistributable bridge download is provided. Experimental; trusted text only."};
inline constexpr Info echo{"echotalk","EchoTalk / Textalker","https://github.com/dengopaiv/echotalk-gui",
    "Place the compatible say helper (say.exe on Windows), its notices and your legally obtained original textalker.dsk in the runtime folder. Firmware is not distributed."};
void add(obs_properties_t* p,const Info& info,const char* prefix="");
}
