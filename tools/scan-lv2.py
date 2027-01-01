#!/usr/bin/env python3
"""Qualify trusted Linux LV2 bundles in isolated processes."""
import argparse
import json
import math
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time

MAX_OUTPUT = 2 * 1024 * 1024


def probe(program, *args):
    # An exited helper is not automatically proof of valid output. Bound
    # stdout, stop timed-out probes, then validate JSON.
    with tempfile.TemporaryFile() as out, tempfile.TemporaryFile() as err:
        p = subprocess.Popen([str(program), *map(str, args)], stdout=out, stderr=err,
                             cwd=tempfile.gettempdir())
        deadline = time.monotonic() + 5
        try:
            while p.poll() is None:
                if time.monotonic() >= deadline:
                    raise ValueError("probe timeout")
                if max(os.fstat(out.fileno()).st_size, os.fstat(err.fileno()).st_size) > MAX_OUTPUT:
                    raise ValueError("probe output limit")
                time.sleep(.01)
        finally:
            if p.poll() is None:
                try:
                    p.kill()
                except ProcessLookupError:
                    pass
                p.wait()
        if p.returncode:
            err.seek(0)
            diagnostic = err.read(512).decode("utf-8", "replace").strip()
            raise ValueError(f"probe exit {p.returncode}: {diagnostic}")
        out.seek(0)
        raw = out.read(MAX_OUTPUT + 1)
        if len(raw) > MAX_OUTPUT:
            raise ValueError("probe output limit")
        result = json.loads(raw)
        if not isinstance(result, dict):
            raise ValueError("invalid probe result")
        return result


def bundles(roots):
    result = set()
    for root in roots:
        if not root.is_dir():
            raise ValueError(f"Not a directory: {root}")
        choices = [root] if root.suffix == ".lv2" else root.iterdir()
        for p in choices:
            if p.suffix == ".lv2" and p.is_dir():
                path = p.resolve(strict=True)
                if path.suffix == ".lv2" and (path / "manifest.ttl").is_file():
                    result.add(path)
                elif root == p:
                    raise ValueError(f"Missing bundle manifest: {p}")
    return sorted(result)


def default_roots():
    if "LV2_PATH" in os.environ:
        return [Path(p).expanduser() for p in os.environ["LV2_PATH"].split(os.pathsep) if p]
    return [p for p in (Path.home()/".lv2", Path("/usr/local/lib/lv2"),
                         Path("/usr/lib/lv2"), Path("/usr/lib64/lv2")) if p.is_dir()]


def text(value, limit=4096):
    return isinstance(value, str) and 0 < len(value) <= limit and not any(c in value for c in "\0\t\r\n")


def finite_number(value):
    # JSON can carry integers too large for float(); math.isfinite on
    # those raises OverflowError and would abort the whole scan.
    if type(value) not in (int, float):
        return False
    try:
        return math.isfinite(value)
    except OverflowError:
        return False


def details(info):
    params = info.get("parameters")
    if type(info.get("channels")) is not int or not 1 <= info["channels"] <= 8 or not isinstance(params, list) or len(params) > 256:
        raise ValueError("invalid effect layout")
    keys = set()
    for p in params:
        if not isinstance(p, dict) or not text(p.get("key"), 64) or not text(p.get("name")) or p["key"] in keys:
            raise ValueError("invalid parameter identity")
        values = [p.get(k) for k in ("min", "default", "max")]
        if any(not finite_number(v) for v in values) or not values[0] <= values[1] <= values[2] or type(p.get("stepped")) is not bool:
            raise ValueError("invalid parameter range")
        if type(p.get("cv", False)) is not bool:
            raise ValueError("invalid CV control flag")
        scaled = p.get("sample_scaled", False)
        choices = p.get("choices", [])
        if type(scaled) is not bool or not isinstance(choices, list) or len(choices) > 256 or (scaled and (choices or p["stepped"])):
            raise ValueError("invalid scaled or enumerated control")
        if choices:
            seen = set()
            for c in choices:
                if not isinstance(c, dict) or not text(c.get("label"), 256):
                    raise ValueError("invalid choice label")
                v = c.get("value")
                if not finite_number(v) or not values[0] <= v <= values[2] or v in seen or (p["stepped"] and v != round(v)):
                    raise ValueError("invalid choice value")
                seen.add(v)
            if values[1] not in seen:
                raise ValueError("invalid choice default")
        keys.add(p["key"])
    aux = {key: info.get(key, 0) for key in ("unconnected_ports", "discarded_cv_outputs")}
    if any(type(v) is not int or not 0 <= v <= 256 for v in aux.values()):
        raise ValueError("invalid auxiliary port count")
    reports = info.get("reports_latency", False)
    if type(reports) is not bool:
        raise ValueError("invalid latency declaration")
    state = info.get("state_interface", False)
    if type(state) is not bool:
        raise ValueError("invalid state interface declaration")
    return {"channels": info["channels"], "parameters": params, "reports_latency": reports, "state_interface": state, **aux}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--probe", type=Path, default=Path(__file__).with_name("hyperdsp-lv2-probe"))
    parser.add_argument("--output", type=Path, default=Path(os.environ.get("XDG_CONFIG_HOME") or Path.home()/".config")/"obs-studio/plugin_config/hyperdsp/lv2-catalog.json")
    parser.add_argument("paths", type=Path, nargs="*")
    args = parser.parse_args()
    try:
        executable = args.probe.resolve(strict=True)
        if not executable.is_file() or not os.access(executable, os.X_OK):
            raise ValueError("LV2 probe is not executable")
        paths = bundles(args.paths or default_roots())
        plugins, failed, completed = [], [], 0
        for path in paths:
            try:
                entries = probe(executable, "list", path).get("plugins")
                if not isinstance(entries, list) or not entries or len(entries) > 4096:
                    raise ValueError("invalid descriptor list")
                ids = set()
                for e in entries:
                    if not isinstance(e, dict) or not text(e.get("id")) or not text(e.get("name")) or e["id"] in ids:
                        raise ValueError("invalid descriptor")
                    ids.add(e["id"])
            except (ValueError, UnicodeError) as exc:
                failed.append({"path": str(path), "reason": str(exc)})
                continue
            completed += 1
            for e in entries:
                if len(plugins) >= 20000:
                    raise ValueError("catalog descriptor limit exceeded")
                entry = dict(path=str(path), id=e["id"], name=e["name"], qualified=False)
                try:
                    meta = details(probe(executable, "inspect", path, e["id"]))
                    pcm = probe(executable, "check", path, e["id"])
                    if pcm.get("frames") != 16384 or pcm.get("channels") != max(2, meta["channels"]):
                        raise ValueError("invalid PCM qualification result")
                    for field in ("input_rms", "output_rms"):
                        if not finite_number(pcm.get(field)) or pcm[field] < 0:
                            raise ValueError("invalid PCM RMS")
                    if pcm["input_rms"] <= 0:
                        raise ValueError("invalid input RMS")
                    known = pcm.get("latency_known")
                    samples = pcm.get("latency_samples")
                    if type(known) is not bool or known != meta["reports_latency"] or type(samples) is not int or not 0 <= samples <= 16384 or (not known and samples):
                        raise ValueError("invalid latency qualification")
                    entry.update(meta, qualified=True, qualification=pcm, latency_known=known, latency_samples=samples)
                except (ValueError, UnicodeError) as exc:
                    entry["reason"] = str(exc)
                plugins.append(entry)
        if failed and not completed:
            raise ValueError("all bundle probes failed")
        output = args.output
        output.parent.mkdir(parents=True, exist_ok=True)
        payload = json.dumps({"schema": 1, "plugins": plugins, "failed": failed}, ensure_ascii=True, allow_nan=False, indent=2)
        if len(payload) > 16 * 1024 * 1024:
            raise ValueError("catalog size limit exceeded")
        with tempfile.NamedTemporaryFile(mode="w", encoding="utf-8", dir=output.parent, delete=False) as f:
            pending = Path(f.name)
            try:
                f.write(payload + "\n")
                f.flush()
                os.fsync(f.fileno())
            except BaseException:
                pending.unlink(missing_ok=True)
                raise
        try:
            os.replace(pending, output)
        finally:
            pending.unlink(missing_ok=True)
        print(f"LV2 catalog: {sum(p['qualified'] for p in plugins)}/{len(plugins)} qualified; {len(failed)} failed bundles")
        return 0
    except (OSError, ValueError) as exc:
        print(f"LV2 scan failed: {exc}; existing catalog retained", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
