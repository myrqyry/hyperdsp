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
    masked = Path(folder) / "masked.wav"
    with wave.open(str(masked), "wb") as out:
        out.setparams((2, 2, 48000, 0, "NONE", ""))
        data = bytearray()
        for i in range(144000):
            t = i/48000
            v = .25*math.sin(2*math.pi*110*t)
            for onset in (.25,.75,1.25,1.75,2.25):
                dt = t-onset
                if 0 <= dt < .055:
                    v += .14*math.exp(-dt*45)*(.5*math.cos(2*math.pi*1700*dt)+.5*math.cos(2*math.pi*3300*dt))
            data += struct.pack("<hh", int(v*32767), -int(v*32767))
        out.writeframes(data)
    rhythm = Path(folder) / "rhythm.wav"
    with wave.open(str(rhythm), "wb") as out:
        out.setparams((1, 2, 48000, 0, "NONE", ""))
        out.writeframes(b"".join(struct.pack("<h", int(16000*math.exp(-p*110)*math.cos(2*math.pi*900*p)) if p<.04 else 0) for i in range(384000) for p in [(i%24000)/48000]))
    seam = Path(folder) / "seam.wav"
    with wave.open(str(seam), "wb") as out:
        out.setparams((1, 2, 48000, 0, "NONE", ""))
        out.writeframes(b"".join(struct.pack("<h", int(10000*math.sin(2*math.pi*440*i/48000+.7))) for i in range(48144)))
    subprocess.run([*sys.argv[1:], str(sample), str(loop), str(long), str(tone), str(masked), str(rhythm), str(seam)], check=True, timeout=25)
