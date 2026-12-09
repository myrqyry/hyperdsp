"""Validate the isolated PCM playback helper; never select a real output by default."""
import array
import json
import math
import struct
import time
import os
import subprocess
import sys

helper = sys.argv[1]

def run(*args, pcm=b"", **kwargs):
    return subprocess.run([helper, *args], input=pcm, capture_output=True, timeout=15, **kwargs)

assert run("--self-test").returncode == 0
assert run("--version").stdout.strip() == b"0.11.26"
for args, pcm in [
    (("--play", "", "48000", "2"), b"\0" * 4),
    (("--play", "missing", "0", "2"), b"\0" * 4),
    (("--play", "missing", "48000", "3"), b"\0" * 6),
    (("--play", "missing", "48000", "2"), b"\0" * 3),
    (("--play", "missing", "8000", "1"), b"\0" * (8000 * 8 * 2 + 2)),
    (("--play", "missing", "48000", "2"), b""),
    (("--play", "hyperdsp-nonexistent-device-id", "48000", "2"), b"\0" * 4),
]:
    assert run(*args, pcm=pcm).returncode != 0, args

listing = run("--list")
if listing.returncode == 0:
    devices = json.loads(listing.stdout)
    assert isinstance(devices, list)
    assert all(isinstance(d["id"], str) and d["id"] and isinstance(d["name"], str) and d["name"] for d in devices)
    assert len({d["id"] for d in devices}) == len(devices)
else:
    print("No accessible output backend in this environment:", listing.stderr.decode(errors="replace"))

# Explicit opt-in, only against a disposable null sink supplied by the caller.
sink = os.environ.get("HYPERDSP_AUDITION_TEST_SINK")
if sink:
    assert listing.returncode == 0 and any(d["id"] == sink for d in devices)
    result = run("--play", sink, "8000", "1", pcm=b"\0" * 1600)
    assert result.returncode == 0, result.stderr
    # Capture nonzero, distinct stereo channels from the explicitly chosen
    # virtual device. A successful exit alone would not prove PCM delivery.
    if sys.platform.startswith("linux"):
        recorder = subprocess.Popen(["parec", "--raw", "--device=" + sink + ".monitor",
                                     "--format=s16le", "--rate=48000", "--channels=2", "--latency-msec=20", "--process-time-msec=10"],
                                    stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        import threading
        recorded = []
        reader = threading.Thread(target=lambda: recorded.append(recorder.stdout.read()))
        reader.start()
        try:
            time.sleep(.5)
            pcm = b"".join(struct.pack("<hh", int(2000*math.sin(2*math.pi*i/48)),
                                       int(1000*math.sin(2*math.pi*i/48))) for i in range(24000))
            result = run("--play", sink, "48000", "2", pcm=pcm)
            assert result.returncode == 0, result.stderr
            time.sleep(.5)
        finally:
            recorder.terminate()
            recorder.wait(timeout=5)
            reader.join(timeout=5)
        assert recorded and len(recorded[0]) % 4 == 0
        samples = array.array("h", recorded[0])
        if sys.byteorder != "little":
            samples.byteswap()
        left, right = samples[::2], samples[1::2]
        assert max(map(abs, left), default=0) > 1500, (len(left), max(map(abs, left), default=0), recorder.stderr.read())
        energy_l, energy_r = sum(x*x for x in left), sum(x*x for x in right)
        assert energy_l > 1e9 and .20 < energy_r/energy_l < .30, (energy_l, energy_r)
        print(f"AUDITION_NULL_SINK_PCM frames={len(left)} energy_ratio={energy_r/energy_l:.4f}")
print("AUDITION_HELPER_PASS")
