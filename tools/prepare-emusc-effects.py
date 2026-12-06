#!/usr/bin/env python3
"""Extract the pinned LGPL effect kernels to a generated build directory."""
import argparse
from pathlib import Path
import re
import subprocess

REVISION = "f503c9be3368370920055472599af9f2df78f623"

def prepare(checkout, dest):
    dest.mkdir(parents=True, exist_ok=True)
    def source(name):
        return subprocess.check_output(["git", "-C", str(checkout.resolve()), "show",
            f"{REVISION}:libemusc/src/{name}"], text=True)
    for name in ("params.h", "reverb.h", "reverb.cc", "chorus.h", "chorus.cc"):
        content = source(name)
        if name in ("reverb.h", "chorus.h"):
            if content.count('#include "settings.h"') != 1:
                raise RuntimeError(f"Unexpected settings dependency: {name}")
            content = content.replace('#include "settings.h"', '#include "effect_settings.hpp"')
        content = re.sub(r"\bSettings\b", "EffectSettings", content)
        content = content.replace("namespace EmuSC", "namespace EmuSCEffectsProbe")
        (dest / name).write_text(content)
    (dest / "effect_settings.hpp").write_text("""#pragma once
#include "params.h"
#include <array>
#include <algorithm>
#include <cstdint>
namespace EmuSCEffectsProbe {
// Only the 12 effect controls read by the pinned kernels. This is a
// replacement parameter provider, not a simulated ROM or synthesizer.
class EffectSettings {
    std::array<uint8_t, 16> values_{};
    static unsigned index(PatchParam p) { return unsigned(p) - 0x130; }
public:
    EffectSettings() {
        set(PatchParam::ReverbCharacter,4);
        set(PatchParam::ReverbLevel,64);
        set(PatchParam::ReverbTime,64);
        set(PatchParam::ChorusLevel,64);
        set(PatchParam::ChorusFeedback,8);
        set(PatchParam::ChorusDelay,80);
        set(PatchParam::ChorusRate,3);
        set(PatchParam::ChorusDepth,19);
    }
    void set(PatchParam p,unsigned v) { values_.at(index(p))=uint8_t(std::min(v,127u)); }
    uint8_t get_param(PatchParam p) const { return values_.at(index(p)); }
};
}
""")
    for name in ("COPYING", "COPYING.LESSER"):
        (dest / name).write_bytes(subprocess.check_output(["git", "-C", str(checkout.resolve()), "show",
            f"{REVISION}:libemusc/{name}"]))
    (dest / "PROVENANCE.md").write_text("EmuSC v0.7.0 " + REVISION + "\n"
        "LGPL-2.1-or-later; original copyright notices preserved.\n"
        "Adapted namespace and Settings dependency; DSP bodies unchanged.\n"
        "Source: https://github.com/skjelten/emusc\n")

if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("checkout", type=Path)
    parser.add_argument("destination", type=Path)
    args = parser.parse_args()
    prepare(args.checkout, args.destination)
