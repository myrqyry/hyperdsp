#!/usr/bin/env python3
"""Discover trusted CLAP descriptors in isolated native probe processes."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile


def default_roots():
    home = Path.home()
    if sys.platform == "win32":
        roots = [
            Path(os.environ.get("COMMONPROGRAMFILES") or "C:/Program Files/Common Files") / "CLAP",
            Path(os.environ.get("LOCALAPPDATA") or home / "AppData/Local") / "Programs/Common/CLAP",
        ]
    elif sys.platform == "darwin":
        roots = [home / "Library/Audio/Plug-Ins/CLAP", Path("/Library/Audio/Plug-Ins/CLAP")]
    else:
        roots = [home / ".clap", Path("/usr/lib/clap"), Path("/usr/local/lib/clap")]
    roots.extend(Path(p).expanduser() for p in os.environ.get("CLAP_PATH", "").split(os.pathsep) if p)
    return roots


def default_catalog():
    home = Path.home()
    if sys.platform == "win32":
        config = Path(os.environ.get("APPDATA") or home / "AppData/Roaming") / "obs-studio"
    elif sys.platform == "darwin":
        config = home / "Library/Application Support/obs-studio"
    else:
        config = Path(os.environ.get("XDG_CONFIG_HOME") or home / ".config") / "obs-studio"
    return config / "plugin_config/hyperdsp/clap-catalog.json"


def candidates(roots):
    paths = set()
    unsupported = set()
    for root in roots:
        if root.is_file():
            if root.suffix.lower() != ".clap":
                raise ValueError(f"Not a CLAP file: {root}")
            paths.add(root.resolve())
            continue
        if not root.is_dir():
            continue
        if sys.platform == "darwin" and root.suffix.lower() == ".clap":
            unsupported.add(root.resolve())
            continue
        def raise_error(error):
            raise error
        for directory, dirs, files in os.walk(root, onerror=raise_error, followlinks=False):
            if sys.platform == "darwin":
                for name in list(dirs):
                    if name.lower().endswith(".clap"):
                        unsupported.add((Path(directory) / name).resolve())
                        dirs.remove(name)
            for name in files:
                path = Path(directory) / name
                if path.suffix.lower() == ".clap" and path.is_file():
                    paths.add(path.resolve())
    return sorted(paths), sorted(unsupported)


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
    parser.add_argument("--probe", type=Path, default=Path(__file__).with_name("hyperdsp-clap-probe.exe" if sys.platform == "win32" else "hyperdsp-clap-probe"))
    parser.add_argument("--output", type=Path, default=default_catalog())
    parser.add_argument("--inspect", action="store_true", help="Inspect effect layouts and parameters in separate processes")
    parser.add_argument("paths", type=Path, nargs="*")
    args = parser.parse_args()
    probe = args.probe.resolve()
    if not probe.is_file():
        parser.error("Build hyperdsp-clap-probe or pass --probe")
    roots = args.paths or default_roots()
    if args.paths and any(not p.exists() for p in roots):
        print("Explicit CLAP path missing; catalog unchanged", file=sys.stderr)
        return 1
    try:
        paths, unsupported = candidates(roots)
    except (OSError, ValueError) as exc:
        print(f"CLAP discovery failed: {exc}; catalog unchanged", file=sys.stderr)
        return 1
    plugins, failed, completed = [], [], 0
    for path in paths:
        try:
            result = subprocess.run([str(probe), "list", str(path)], capture_output=True,
                                    text=True, encoding="utf-8", errors="replace", timeout=5,
                                    cwd=tempfile.gettempdir())
        except OSError as exc:
            print(f"Could not launch CLAP probe: {exc}; catalog unchanged", file=sys.stderr)
            return 1
        except subprocess.TimeoutExpired:
            failed.append({"path": path.as_posix(), "reason": "timeout"})
            continue
        if result.returncode:
            failed.append({"path": path.as_posix(), "reason": f"probe exit {result.returncode}"})
            continue
        try:
            entries = json.loads(result.stdout)["plugins"]
            if not isinstance(entries, list) or len(entries) > 4096:
                raise ValueError("invalid descriptor list")
            ids = set()
            for entry in entries:
                if not isinstance(entry, dict) or any(not isinstance(entry.get(k), str) for k in ("id", "name", "vendor")) or not entry["id"] or not entry["name"] or entry["id"] in ids:
                    raise ValueError("invalid descriptor")
                ids.add(entry["id"])
        except (ValueError, KeyError, TypeError):
            failed.append({"path": path.as_posix(), "reason": "invalid probe output"})
            continue
        completed += 1
        plugins.extend(dict(path=path.as_posix(), id=e["id"], name=e["name"], vendor=e["vendor"]) for e in entries)
    if args.inspect:
        for entry in plugins:
            entry["inspected"] = False
            try:
                detail = subprocess.run([str(probe), "inspect", entry["path"], entry["id"]],
                                        capture_output=True, text=True, encoding="utf-8", errors="replace",
                                        timeout=5, cwd=tempfile.gettempdir())
            except OSError as exc:
                print(f"Could not launch CLAP inspection: {exc}; catalog unchanged", file=sys.stderr)
                return 1
            except subprocess.TimeoutExpired:
                entry["inspection_error"] = "timeout"
                continue
            if detail.returncode:
                entry["inspection_error"] = f"probe exit {detail.returncode}"
                continue
            try:
                info = json.loads(detail.stdout)
                if not info["effect_layout_supported"] and not info.get("instrument_layout_supported", False):
                    entry["inspection_error"] = "not a matching audio effect or instrument"
                    continue
                params = [p for p in info["parameters"] if not p["flags"] & 12] # hidden or readonly
                if len(params) > 256 and not info.get("instrument_layout_supported", False):
                    raise ValueError("too many writable parameters")
                entry.update(inspected=True, channels=info["outputs"][0], parameters=params[:256], instrument=bool(info.get("instrument_layout_supported", False)))
            except (ValueError, KeyError, TypeError, IndexError):
                entry["inspection_error"] = "invalid inspection output"
    failed.extend({"path": p.as_posix(), "reason": "macOS bundle loading not supported by this probe"} for p in unsupported)
    if failed and not completed:
        print("All CLAP probes failed or are unsupported; catalog unchanged", file=sys.stderr)
        return 1
    plugins.sort(key=lambda e: (e["name"].casefold(), e["path"], e["id"]))
    args.output.parent.mkdir(parents=True, exist_ok=True)
    temp = None
    try:
        with tempfile.NamedTemporaryFile(mode="w", dir=args.output.parent, delete=False, encoding="utf-8") as handle:
            temp = Path(handle.name)
            json.dump(dict(schema=1, plugins=plugins, failed=failed), handle, ensure_ascii=True)
        os.replace(temp, args.output)
    finally:
        if temp is not None:
            temp.unlink(missing_ok=True)
    print(f"{len(plugins)} CLAP descriptors from {completed} libraries; {len(failed)} failures; {args.output}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
