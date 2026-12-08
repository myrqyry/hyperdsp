"""Exercise real CLAP ABI loading and processing via the public probe CLI."""
import json
import subprocess
import sys
from pathlib import Path

probe, plugin = map(Path, sys.argv[1:])
def invoke(*args):
    return subprocess.run([str(probe), *map(str,args)],capture_output=True,text=True)
def good(*args):
    result=invoke(*args)
    assert result.returncode == 0, (result.stdout,result.stderr)
    return json.loads(result.stdout)
info=good("list",plugin)
assert info["plugins"] == [{"id":"org.hyperdsp.test.gain","name":"Fixture gain","vendor":"HyperDSP"}], info
detail=good("inspect",plugin,"org.hyperdsp.test.gain")
assert detail["inputs"]==[2] and detail["outputs"]==[2], detail
assert detail["parameters"][0]["id"]==17 and detail["parameters"][0]["default"]==1,detail
unity=good("check",plugin,"org.hyperdsp.test.gain",17,1)
half=good("check",plugin,"org.hyperdsp.test.gain",17,0.5)
assert abs(unity["output_rms"]/unity["input_rms"]-1)<1e-6,unity
assert abs(half["output_rms"]/half["input_rms"]-.5)<1e-6,half
assert invoke("check",plugin,"org.hyperdsp.test.gain",17,9).returncode != 0
assert invoke("check",plugin,"missing").returncode != 0
assert invoke("list",plugin.parent/"missing.clap").returncode != 0
print("CLAP_ABI_AUDIO_PASS=1")
