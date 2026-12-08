import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import shutil

scanner, probe, plugin = map(Path, sys.argv[1:])
with tempfile.TemporaryDirectory() as tmp:
    root=Path(tmp)
    first=root/"first";first.mkdir()
    second=root/"second";second.mkdir()
    if sys.platform == "win32":
        # Windows runners need not have permission to create symlinks.
        shutil.copy2(plugin, first / plugin.name)
        second=first / "."
    else:
        (first/("amp"+plugin.suffix)).symlink_to(plugin.resolve())
        (second/("alias"+plugin.suffix)).symlink_to(plugin.resolve())
    output=root/"catalog.json"
    env=dict(os.environ,LADSPA_PATH=os.pathsep.join(map(str,[first,second])))
    result=subprocess.run([sys.executable,str(scanner),"--probe",str(probe),"--output",str(output)],env=env,check=True,capture_output=True,text=True)
    data=json.loads(output.read_text())
    assert data["schema"]==1 and len(data["effects"])==2, result.stdout
    assert {e["label"] for e in data["effects"]}=={"amp_mono","amp_stereo"}
    assert not data["failed"]
    assert all(e["controls"][0]["port"]==0 and e["controls_complete"] for e in data["effects"])
    # A failed launch is an infrastructure error, not an empty inventory.
    broken_probe=root/"broken-probe.exe"
    broken_probe.write_bytes(b"not an executable")
    broken_probe.chmod(0o755)
    previous=output.read_bytes()
    def scan(probe_path, *paths):
        return subprocess.run([sys.executable,str(scanner),"--probe",str(probe_path),"--output",str(output),*map(str,paths)],env=env,capture_output=True,text=True)
    result=scan(broken_probe,first)
    assert result.returncode != 0 and output.read_bytes()==previous, result.stdout
    # Real probe failures must not erase the last known usable inventory.
    bad=root/("broken"+plugin.suffix)
    bad.write_bytes(b"not a shared library")
    result=scan(probe,bad)
    assert result.returncode != 0 and output.read_bytes()==previous, result.stdout
    # A mistyped explicit path is not an intentional empty scan.
    result=scan(probe,root/"missing")
    assert result.returncode != 0 and output.read_bytes()==previous, result.stdout
    # An entirely missing configured LADSPA_PATH is also an error.
    missing_env=dict(env,LADSPA_PATH=str(root/"missing"))
    result=subprocess.run([sys.executable,str(scanner),"--probe",str(probe),"--output",str(output)],env=missing_env,capture_output=True,text=True)
    assert result.returncode != 0 and output.read_bytes()==previous, result.stdout
    # A partial scan publishes working libraries but excludes failed ones.
    result=scan(probe,bad,first)
    assert result.returncode == 0, result.stderr
    partial=json.loads(output.read_text())
    assert len(partial["effects"])==2 and partial["failed"]==[bad.resolve().as_posix()]
    # Explicit path arguments override environment, and an empty scan is valid.
    empty=root/"empty";empty.mkdir()
    subprocess.run([sys.executable,str(scanner),"--probe",str(probe),"--output",str(output),str(empty)],env=env,check=True)
    assert json.loads(output.read_text())["effects"]==[]
    print("CATALOG_PATH_PASS=1")
