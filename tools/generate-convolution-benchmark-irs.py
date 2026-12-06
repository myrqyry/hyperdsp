#!/usr/bin/env python3
"""Generate deterministic full-length synthetic IRs for the timing probe."""
import argparse
import array
import math
import random
import sys
import wave
from pathlib import Path

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("directory", type=Path)
args = parser.parse_args()
args.directory.mkdir(parents=True, exist_ok=True)
for rate in (48000, 96000):
    for channels in (1, 4):
        path = args.directory / f"ir-{rate}-{channels}.wav"
        if path.exists():
            raise FileExistsError(path)
        rng = random.Random(42)
        data = array.array("h")
        for i in range(4 * rate):
            for c in range(channels):
                amp = (.09 if c in (0, 3) else .035) * math.exp(-i / (rate * 1.5))
                value = round(32767 * amp * rng.uniform(-1, 1))
                if i == 0:
                    value = 8192 if c in (0, 3) else 2048
                if i == 4 * rate - 1:
                    value = 16
                data.append(value)
        if sys.byteorder != "little":
            data.byteswap()
        with wave.open(str(path), "wb") as output:
            output.setnchannels(channels)
            output.setsampwidth(2)
            output.setframerate(rate)
            output.writeframes(data.tobytes())
        print(path)
