import json
import math
import os
import subprocess
import sys
import tempfile
from pathlib import Path

probe, scanner, bundle = map(lambda p: str(Path(p).resolve()), sys.argv[1:])
gain, unsupported = "urn:hyperdsp:lv2:gain", "urn:hyperdsp:lv2:unsupported"


def run(*args):
    return subprocess.run([probe, *args], capture_output=True, timeout=5)


def read(*args):
    result = run(*args)
    assert result.returncode == 0, result.stderr
    return json.loads(result.stdout)


assert {p["id"] for p in read("list", bundle)["plugins"]} == {gain, unsupported, "urn:hyperdsp:lv2:delay"}
info = read("inspect", bundle, gain)
assert info["channels"] == 1 and not info["latency_known"] and info["state_interface"]
params = {p["key"]: p for p in info["parameters"]}
assert params["gain"]["default"] == 1 and not params["gain"]["stepped"]
assert params["fault"]["stepped"] and "meter" not in params and "freewheel" not in params
assert params["scaled"]["sample_scaled"] and params["cv"]["cv"]
assert info["unconnected_ports"] == 1 and info["discarded_cv_outputs"] == 1
assert "sidechain" not in params and "cv_out" not in params
assert math.isclose(read("check", bundle, gain, "cv", "-0.5")["output_rms"]/read("check", bundle, gain)["input_rms"], .5, rel_tol=1e-6)
assert {c["value"]: c["label"] for c in params["mode"]["choices"]} == {-1:"Half", .5:"Normal", 2:"Double"}
delay = "urn:hyperdsp:lv2:delay"
assert read("inspect", bundle, delay)["reports_latency"]
assert read("check", bundle, delay, "delay", "23")["latency_samples"] == 23
# Non-finite output is sanitized, not fatal.
assert read("check", bundle, gain, "fault", "1")["output_rms"] == 0
# Latency drift is degraded, not fatal: check succeeds and reports it.
assert read("check", bundle, delay, "drift", "1")["latency_samples"] == 17  # prepared latency; drift is degraded, not fatal
result = read("check", bundle, gain, "gain", ".5")
assert result["frames"] == 16384 and result["channels"] == 2
assert math.isclose(result["output_rms"] / result["input_rms"], .5, rel_tol=1e-6)
for args in [
    ("inspect", bundle, unsupported),
    ("inspect", bundle, "urn:other"),
    ("check", bundle, gain, "gain", "nan"),
    ("check", bundle, gain, "gain", "99"),
    ("check", bundle, gain, "mode", "0"),
    ("check", bundle, gain, "scaled", "12000"),
    ("list", "relative.lv2"),
]:
    assert run(*args).returncode != 0, args

with tempfile.TemporaryDirectory() as tmp:
    output = Path(tmp) / "catalog.json"
    scan = [sys.executable, scanner, "--probe", probe, "--output", str(output)]
    assert subprocess.run([*scan, bundle], timeout=15).returncode == 0
    original = output.read_bytes()
    entries = json.loads(original)["plugins"]
    assert len(entries) == 3
    by_id = {p["id"]: p for p in entries}
    assert by_id[gain]["qualified"] and by_id[gain]["channels"] == 1
    assert by_id["urn:hyperdsp:lv2:delay"]["latency_known"] and by_id["urn:hyperdsp:lv2:delay"]["latency_samples"] == 17
    assert not by_id[unsupported]["qualified"] and by_id[unsupported]["reason"]
    assert subprocess.run([*scan, str(Path(tmp)/"missing")], timeout=5).returncode != 0
    assert output.read_bytes() == original
    no_runtime = dict(os.environ, HYPERDSP_RUNTIME_ROOT=str(Path(tmp)/"empty-runtime"))
    assert subprocess.run([*scan, bundle], env=no_runtime, timeout=5).returncode != 0
    assert output.read_bytes() == original
    # Preserve the real fixture but declare a requirement we cannot provide.
    import shutil
    unknown = Path(tmp)/"unknown-option.lv2"
    shutil.copytree(bundle, unknown)
    ttl = unknown/"gain.ttl"
    original_ttl = ttl.read_text()
    ttl.write_text(original_ttl.replace("<http://lv2plug.in/ns/ext/parameters#sampleRate> ;",
                                        "<urn:fixture:unsupported-option> ;"))
    result = run("inspect", str(unknown), gain)
    assert result.returncode != 0 and b"Unsupported required LV2 option" in result.stderr
    ttl.write_text(original_ttl.replace("buf-size#boundedBlockLength", "buf-size#fixedBlockLength"))
    result = run("inspect", str(unknown), gain)
    assert result.returncode != 0 and b"fixedBlockLength" in result.stderr
    ttl.write_text(original_ttl.replace("lv2:isSideChain, lv2:connectionOptional", "lv2:isSideChain"))
    result = run("inspect", str(unknown), gain)
    assert result.returncode != 0 and b"Required LV2 sidechain" in result.stderr
    broken = Path(tmp)/"broken.lv2"
    broken.mkdir()
    (broken/"manifest.ttl").write_text("not RDF")
    assert subprocess.run([*scan, str(broken)], timeout=5).returncode != 0
    assert output.read_bytes() == original
    assert subprocess.run([*scan, bundle, str(broken)], timeout=15).returncode == 0
    catalog = json.loads(output.read_text())
    assert len(catalog["plugins"]) == 3 and len(catalog["failed"]) == 1
    # Corrupted probe output with an integer too large for float()
    # must fail that entry, not abort the scan with OverflowError.
    fake = Path(tmp) / "fake-probe"
    fake.write_text("#!/usr/bin/env python3\nimport json,sys\n"
                    "mode=sys.argv[1]\n"
                    "print(json.dumps({'plugins':[{'id':'urn:fake','name':'Fake'}]}) if mode=='list' else "
                    "json.dumps({'channels':2,'parameters':[{'key':'gain','name':'Gain','min':10**400,'default':1,'max':2,'stepped':False}]}))\n")
    fake.chmod(0o755)
    fake_output = Path(tmp) / "fake-catalog.json"
    result = subprocess.run([sys.executable, scanner, "--probe", str(fake), "--output", str(fake_output), bundle],
                            capture_output=True, text=True, timeout=15)
    assert result.returncode == 0, result.stderr
    fake_entries = json.loads(fake_output.read_text())["plugins"]
    assert len(fake_entries) == 1 and not fake_entries[0]["qualified"] and fake_entries[0]["reason"]
print("LV2_PROBE_AND_CATALOG_PASS")
