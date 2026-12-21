#!/usr/bin/env python3
"""Explicit, out-of-process LADSPA discovery; never loads libraries in OBS."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile
import sysconfig
import sys
import math

def category(name):
    groups = {
        "Dynamics": ("compress", "limit", "gate", "expander", "duck"),
        "EQ / Filter": ("equaliz", "eq", "filter", "pass", "shelf"),
        "Delay / Reverb": ("delay", "echo", "reverb"),
        "Modulation": ("chorus", "flanger", "phaser", "tremolo", "vibrato"),
        "Distortion": ("distort", "saturat", "overdrive", "clip", "tube"),
        "Pitch": ("pitch", "transpose", "harmon"),
        "Utility": ("amplif", "gain", "balance", "pan", "meter", "invert"),
    }
    return next((group for group, terms in groups.items() if any(t in name.lower() for t in terms)), "Other")

def default_catalog():
    home = Path.home()
    if sys.platform == "win32":
        config = Path(os.environ.get("APPDATA") or home / "AppData/Roaming") / "obs-studio"
    elif sys.platform == "darwin":
        config = home / "Library/Application Support/obs-studio"
    else:
        config = Path(os.environ.get("XDG_CONFIG_HOME") or home / ".config") / "obs-studio"
    return config / "plugin_config/hyperdsp/ladspa-catalog.json"

def default_roots():
    home = Path.home()
    if sys.platform == "win32":
        return [Path(os.environ.get("LOCALAPPDATA") or home / "AppData/Local") / "LADSPA",
                Path(os.environ.get("ProgramFiles") or "C:/Program Files") / "LADSPA"]
    if sys.platform == "darwin":
        return [home / "Library/Audio/Plug-Ins/LADSPA", Path("/Library/Audio/Plug-Ins/LADSPA"),
                Path("/opt/homebrew/lib/ladspa"), Path("/usr/local/lib/ladspa")]
    roots = [home / ".ladspa", home / ".local/lib/ladspa",
             Path("/usr/lib/ladspa"), Path("/usr/local/lib/ladspa"), Path("/usr/lib64/ladspa")]
    if multiarch := sysconfig.get_config_var("MULTIARCH"):
        roots += [Path("/usr/lib") / multiarch / "ladspa", Path("/usr/local/lib") / multiarch / "ladspa"]
    return roots

def library_candidates(roots):
    suffixes = {".dll"} if sys.platform == "win32" else {".so", ".dylib"} if sys.platform == "darwin" else {".so"}
    paths = set()
    for root in roots:
        if root.is_file():
            paths.add(root.resolve())
        elif root.is_dir():
            paths.update(p.resolve() for p in root.iterdir() if p.suffix.lower() in suffixes and p.is_file())
    return sorted(paths)

def main():
    if sys.platform == "win32":
        # These are unattended CLI processes. Pass the setting down to
        # probes so invalid images and missing DLLs fail without a dialog.
        import ctypes
        kernel = ctypes.WinDLL("kernel32")
        kernel.GetErrorMode.restype = ctypes.c_uint
        kernel.SetErrorMode.argtypes = [ctypes.c_uint]
        kernel.SetErrorMode.restype = ctypes.c_uint
        kernel.SetErrorMode(kernel.GetErrorMode() | 0x0001 | 0x0002)  # FAILCRITICALERRORS | NOGPFAULTERRORBOX
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--probe", type=Path, default=Path(__file__).with_name("hyperdsp-ladspa-probe.exe" if sys.platform == "win32" else "hyperdsp-ladspa-probe"))
    parser.add_argument("--output", type=Path, default=default_catalog())
    parser.add_argument("paths", nargs="*", type=Path)
    args = parser.parse_args()
    if not args.probe.is_file():
        parser.error("build hyperdsp-ladspa-probe and pass --probe")
    configured = os.environ.get("LADSPA_PATH")
    roots = args.paths or ([Path(p).expanduser() for p in configured.split(os.pathsep) if p] if configured is not None else default_roots())
    if args.paths and any(not (p.is_file() or p.is_dir()) for p in roots):
        print("Explicit LADSPA scan path missing or inaccessible; catalog unchanged", file=sys.stderr)
        return 1
    if not args.paths and configured is not None and roots and not any(p.is_file() or p.is_dir() for p in roots):
        print("No configured LADSPA_PATH roots accessible; catalog unchanged", file=sys.stderr)
        return 1
    paths = library_candidates(roots)
    effects, failed = [], []
    completed = 0
    for path in paths:
        if "\t" in str(path) or "\n" in str(path):
            continue
        try:
            proc = subprocess.run([str(args.probe.resolve()), str(path)], stdout=subprocess.PIPE,
                                  stderr=subprocess.DEVNULL, text=True, encoding="utf-8", errors="replace", timeout=3,
                                  cwd=tempfile.gettempdir())
        except OSError as exc:
            # A worker launch failure is not evidence about any plugin. Do not
            # publish a partial or empty catalog from an unreliable scan.
            print(f"Could not launch LADSPA probe: {exc}; catalog unchanged", file=sys.stderr)
            return 1
        except subprocess.TimeoutExpired:
            failed.append(path.as_posix())
            continue
        if proc.returncode:
            failed.append(path.as_posix())
            continue
        completed += 1
        current = None
        expected = None
        def finish():
            if current is not None and expected is not None:
                current["controls_complete"] = len(current["controls"]) == expected
        for line in proc.stdout.splitlines():
            parts = line.split("\t")
            if len(parts)==6 and parts[0]=="C" and current is not None and expected is not None:
                try:
                    port, flags, lo, hi = int(parts[1]), int(parts[3]), float(parts[4]), float(parts[5])
                    if (0<=port<256 and 0<=flags<=65535 and math.isfinite(lo) and math.isfinite(hi)
                        and len(current["controls"])<256 and not any(c["port"]==port for c in current["controls"])):
                        current["controls"].append(dict(port=port,name=parts[2] or "Control",flags=flags,lower=lo,upper=hi))
                except ValueError:
                    pass
                continue
            finish()
            current, expected = None, None
            if len(parts) not in (4,5) or parts[3] not in ("1","2") or not parts[0] or not parts[1]:
                continue
            label,name,maker,channels = parts[:4]
            current=dict(path=path.as_posix(), label=label, name=name, maker=maker,
                         channels=int(channels), category=category(name+" "+label))
            if len(parts)==5 and parts[4].isdigit() and int(parts[4])<=256:
                expected=int(parts[4]);current["controls"]=[]
            effects.append(current)
        finish()
    if failed and not completed:
        print(f"All {len(failed)} LADSPA probes failed; catalog unchanged", file=sys.stderr)
        return 1
    effects.sort(key=lambda e: (e["name"].casefold(), e["path"], e["label"]))
    args.output.parent.mkdir(parents=True,exist_ok=True)
    temp = None
    try:
        with tempfile.NamedTemporaryFile(mode="w", encoding="utf-8", dir=args.output.parent, delete=False) as f:
            temp = f.name
            json.dump(dict(schema=1, effects=effects, failed=failed), f, ensure_ascii=True)
        os.replace(temp, args.output)
        temp = None
    finally:
        if temp is not None:
            Path(temp).unlink(missing_ok=True)
    print(f"{len(effects)} compatible descriptors from {len(paths)} libraries; {len(failed)} probes failed/skipped; {args.output}")
if __name__ == "__main__":
    sys.exit(main())
