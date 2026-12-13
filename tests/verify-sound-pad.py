"""Generate a tiny licensed-independent PCM fixture, then exercise real libobs."""
import struct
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
    subprocess.run([*sys.argv[1:], str(sample)], check=True, timeout=12)
