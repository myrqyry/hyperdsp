"""Generate a tiny licensed-independent PCM fixture, then exercise real libobs."""
import struct
import math
import subprocess
import sys
import tempfile
import wave
from pathlib import Path

with tempfile.TemporaryDirectory(prefix="hyperdsp-pad-") as folder:
    sample = Path(folder) / "sample.wav"
    with wave.open(str(sample), "wb") as out:
        out.setparams((1, 2, 48000, 0, "NONE", ""))
        out.writeframes(struct.pack("<h", 8192) * 4800)
    loop = Path(folder) / "transients.wav"
    with wave.open(str(loop), "wb") as out:
        out.setparams((1, 2, 48000, 0, "NONE", ""))
        out.writeframes(b"".join(struct.pack("<h", 8192 if 4800 <= i < 7200 or 14400 <= i < 16800 or 24000 <= i < 26400 else 0) for i in range(48000)))
    long = Path(folder) / "long.wav"
    with wave.open(str(long), "wb") as out:
        out.setparams((1, 2, 48000, 0, "NONE", ""))
        out.writeframes(struct.pack("<h", 8192) * 480000)
    tone = Path(folder) / "tone.wav"
    with wave.open(str(tone), "wb") as out:
        out.setparams((1, 2, 48000, 0, "NONE", ""))
        out.writeframes(b"".join(struct.pack("<h", int(12000*math.sin(2*math.pi*440*i/48000))) for i in range(48000)))
    subprocess.run([*sys.argv[1:], str(sample), str(loop), str(long), str(tone)], check=True, timeout=20)
