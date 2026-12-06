#!/usr/bin/env python3
"""Compile the pinned EmuSC effect kernels in isolation, without ROMs.

Feasibility test only. No installation, downloading, or upstream checkout
modification. Generated LGPL source copies stay in a temporary directory.
"""
import argparse
import os
from pathlib import Path
import sys
import shlex
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("checkout", type=Path)
parser.add_argument("--sanitize", action="store_true")
args = parser.parse_args()

with tempfile.TemporaryDirectory(prefix="hyperdsp-emusc-effects-") as directory:
    dest = Path(directory)
    subprocess.run([sys.executable, str(ROOT / "tools/prepare-emusc-effects.py"), str(args.checkout.resolve()), str(dest)], check=True)
    flags = ["-O2"]
    if args.sanitize:
        flags = ["-O1", "-g", "-fsanitize=address,undefined", "-fno-omit-frame-pointer", "-fno-pie", "-no-pie"]
    binary = dest / "verify"
    subprocess.run(shlex.split(os.environ.get("CXX", "c++")) +
        ["-std=c++20", *flags, "-I", str(dest),
         str(ROOT / "tests/verify-emusc-extraction.cpp"),
         str(dest / "reverb.cc"), str(dest / "chorus.cc"), "-o", str(binary)], check=True)
    subprocess.run([str(binary)], check=True)
