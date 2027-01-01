"""Real descriptor discovery plus failure-safe catalog replacement."""
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

scanner, probe, plugin = map(Path, sys.argv[1:])
with tempfile.TemporaryDirectory() as tmp:
    root = Path(tmp)
    nested = root / "nested"
    nested.mkdir()
    fixture = nested / "gain.clap"
    shutil.copy2(plugin, fixture)
    if sys.platform != "win32":
        (root / "alias.clap").symlink_to(fixture)
    output = root / "catalog.json"
    def run(*paths, worker=probe):
        return subprocess.run([sys.executable, str(scanner), "--probe", str(worker),
                               "--output", str(output), *map(str, paths)], capture_output=True, text=True)
    def success(*paths, worker=probe):
        result = run(*paths, worker=worker)
        assert result.returncode == 0, result.stderr
        return json.loads(output.read_text())
    data = success(root)
    assert data["schema"] == 1 and len(data["plugins"]) == 3 and not data["failed"], data
    assert data["plugins"][0]["id"] == "org.hyperdsp.test.gain", data
    detailed=success("--inspect",root)
    entry=next(p for p in detailed["plugins"] if p["id"]=="org.hyperdsp.test.gain")
    synth=next(p for p in detailed["plugins"] if p["id"]=="org.hyperdsp.test.synth")
    assert synth["instrument"] and synth["channels"]==2 and synth["parameters"][0]["id"]==17,synth
    mono=next(p for p in detailed["plugins"] if p["id"]=="org.hyperdsp.test.mono")
    assert mono["instrument"] and mono["channels"]==1,mono
    assert entry["inspected"] and entry["channels"]==2 and entry["parameters"][0]["id"]==17,entry
    previous = output.read_bytes()
    bad = root / "bad.clap"
    bad.write_bytes(b"not a plugin")
    assert run(bad).returncode != 0 and output.read_bytes() == previous
    assert run(root/"missing").returncode != 0 and output.read_bytes() == previous
    broken = root/"bad-probe.exe"
    broken.write_bytes(b"not an executable")
    broken.chmod(0o755)
    assert run(root,worker=broken).returncode != 0 and output.read_bytes() == previous
    mixed = success(root)
    assert len(mixed["plugins"]) == 3 and len(mixed["failed"]) == 1, mixed
    empty = root/"empty"
    empty.mkdir()
    assert success(empty)["plugins"] == []
    # Barely-validated probe output must not enter the catalog:
    # invalid channels / oversized parameter values fail inspection.
    fake = root / "fake-probe"
    fake.write_text("#!/usr/bin/env python3\nimport json,sys\n"
                    "mode=sys.argv[1]\n"
                    "print(json.dumps({'plugins':[{'id':'urn:fake','name':'Fake','vendor':'F'}]}) if mode=='list' else "
                    "json.dumps({'effect_layout_supported':True,'instrument_layout_supported':False,'outputs':[99],"
                    "'parameters':[{'id':1,'flags':0,'name':'Gain','module':'','min':0,'default':10**400,'max':2}]}))\n")
    fake.chmod(0o755)
    fake_data = success("--inspect", root, worker=fake)
    assert fake_data["plugins"] and all(not p["inspected"] and p["inspection_error"] for p in fake_data["plugins"]), fake_data
    print("CLAP_DISCOVERY_PASS=1")
