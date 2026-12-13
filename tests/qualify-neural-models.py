"""Optional independent PyTorch/ONNX Runtime qualification; no downloaded code."""
import argparse
import importlib.util
import json
from pathlib import Path
import subprocess
import numpy as np
import torch

root=Path(__file__).resolve().parents[1]
spec=importlib.util.spec_from_file_location("neural_model",root/"tools/neural-model.py")
m=importlib.util.module_from_spec(spec);spec.loader.exec_module(m)

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("probe",type=Path);p.add_argument("catalog",type=Path)
    args=p.parse_args()
    torch.set_num_threads(1)
    x=np.random.default_rng(7).uniform(-.75,.75,(1024,2)).astype(np.float32)
    source="\n".join(" ".join(format(float(n),".9g") for n in row) for row in x)
    rows=[]
    for path in sorted(args.catalog.glob("*.hnn")):
        kind,h,l,_=model=m.read_hnn(path);net=m.load_torch(model)
        state=torch.zeros(l,2,h)
        with torch.no_grad():
            expected=net(torch.from_numpy(x[:,:,None]),state,state.clone() if kind=="lstm" else None)[0].numpy()[:,:,0]
        actual=np.fromstring(subprocess.check_output([str(args.probe),str(path),"samples"],input=source,text=True),sep=" ").reshape(-1,2)
        error=float(np.max(np.abs(expected-actual)))
        if error>5e-5:raise AssertionError((path.name,error))
        median,worst=map(float,subprocess.check_output([str(args.probe),str(path),"benchmark"],text=True).split())
        rows.append(dict(model=path.name,max_abs_error=error,median_ms=median,max_ms=worst))
        print(f"{path.name} parity={error:.2g} median={median:.3f}ms max={worst:.3f}ms")
    if not rows:raise ValueError("empty model catalog")
    print(json.dumps({"models":len(rows),"worst_error":max(r["max_abs_error"] for r in rows),"median_range_ms":[min(r["median_ms"] for r in rows),max(r["median_ms"] for r in rows)]}))
if __name__=="__main__":main()
