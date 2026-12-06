#!/usr/bin/env python3
"""Compile the pinned EmuSC effect kernels in isolation, without ROMs.

Feasibility test only. No installation, downloading, or upstream checkout
modification. Generated LGPL source copies stay in a temporary directory.
"""
import argparse
import os
from pathlib import Path
import re
import shlex
import subprocess
import tempfile

REVISION = "f503c9be3368370920055472599af9f2df78f623"
ROOT = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("checkout", type=Path)
parser.add_argument("--sanitize", action="store_true")
args = parser.parse_args()

def source(name):
    return subprocess.check_output(
        ["git", "-C", str(args.checkout.resolve()), "show",
         f"{REVISION}:libemusc/src/{name}"], text=True
    )

with tempfile.TemporaryDirectory(prefix="hyperdsp-emusc-effects-") as directory:
    dest = Path(directory)
    for name in ("params.h", "reverb.h", "reverb.cc", "chorus.h", "chorus.cc"):
        content = source(name)
        if name in ("reverb.h", "chorus.h"):
            if content.count('#include "settings.h"') != 1:
                raise RuntimeError(f"Unexpected settings dependency: {name}")
            content = content.replace('#include "settings.h"', '#include "effect_settings.hpp"')
        content = re.sub(r"\bSettings\b", "EffectSettings", content)
        content = re.sub(r"\bEmuSC\b", "EmuSCEffectsProbe", content)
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
    flags = ["-O2"]
    if args.sanitize:
        flags = ["-O1", "-g", "-fsanitize=address,undefined", "-fno-omit-frame-pointer", "-fno-pie", "-no-pie"]
    binary = dest / "verify"
    subprocess.run(shlex.split(os.environ.get("CXX", "c++")) +
        ["-std=c++20", *flags, "-I", str(dest),
         str(ROOT / "tests/verify-emusc-extraction.cpp"),
         str(dest / "reverb.cc"), str(dest / "chorus.cc"), "-o", str(binary)], check=True)
    subprocess.run([str(binary)], check=True)
