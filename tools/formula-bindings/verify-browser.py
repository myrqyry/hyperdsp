#!/usr/bin/env python3
"""Run actual Chromium using a loopback-only fixture and a disposable profile."""
import argparse
import http.server
import os
from pathlib import Path
import subprocess
import tempfile
import threading

p=argparse.ArgumentParser()
p.add_argument("output",type=Path)
p.add_argument("--chromium",default="chromium")
args=p.parse_args()
out=args.output.resolve()
root=Path(__file__).resolve().parent
native=subprocess.check_output(["node","--input-type=module","-e", """
import {createRequire} from 'node:module';
import {formulas,invalid} from './vectors.mjs';
const lib=createRequire(import.meta.url)(process.argv[1]);
console.log(JSON.stringify(Object.fromEntries(formulas.filter(f=>!invalid.includes(f)).map(f=>[f,Array.from(lib.compileFormula(f))]))));
""",str(out/"formula.node")],cwd=root)
files={"/":("text/html",b"<!doctype html><body>pending<script type=module src=/verify-browser.mjs></script>"),
       "/native.json":("application/json",native),
       "/formula.wasm":("application/wasm",(out/"formula.wasm").read_bytes())}
for name in ("wasm.mjs","vectors.mjs","verify-browser.mjs"):
    files["/"+name]=("text/javascript",(root/name).read_bytes())
requests=[]
class Handler(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        requests.append(self.path)
        if self.path not in files:
            self.send_error(404);return
        mime,data=files[self.path]
        self.send_response(200)
        self.send_header("Content-Type",mime)
        self.send_header("Content-Security-Policy","default-src 'none'; script-src 'self' 'wasm-unsafe-eval'; connect-src 'self'")
        self.send_header("Content-Length",str(len(data)))
        self.end_headers()
        self.wfile.write(data)
    def log_message(self,*args):pass
with http.server.ThreadingHTTPServer(("127.0.0.1",0),Handler) as server:
    thread=threading.Thread(target=server.serve_forever,daemon=True)
    thread.start()
    try:
        with tempfile.TemporaryDirectory(prefix="chromium-formula-",dir=out) as profile:
            proc=subprocess.run([args.chromium,"--headless","--disable-gpu","--disable-background-networking",
                "--no-first-run","--no-default-browser-check",f"--user-data-dir={profile}",
                "--virtual-time-budget=5000","--dump-dom",f"http://127.0.0.1:{server.server_port}/"],
                capture_output=True,text=True,timeout=40,env={**os.environ,"XDG_CACHE_HOME":profile})
        (out/"browser.log").write_text(proc.stdout+"\n"+proc.stderr)
        if proc.returncode or "BROWSER_FORMULA_PASS=1" not in proc.stdout:
            raise RuntimeError(proc.stdout[-1000:]+proc.stderr[-1000:])
        assert set(files)<=set(requests),requests
        print(proc.stdout.strip(), "\nFixture requests:", requests)
    finally:
        server.shutdown()
