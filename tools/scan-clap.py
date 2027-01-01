#!/usr/bin/env python3
"""Discover trusted CLAP descriptors in isolated native probe processes."""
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
MAX_PLUGINS = 20000


def text(value, limit=4096):
    return isinstance(value, str) and 0 < len(value) <= limit and not any(c in value for c in "\0\t\r\n")


def finite_number(value):
    if type(value) not in (int, float):
        return False
    try:
        return math.isfinite(value)
    except OverflowError:
        return False


def probe(program, *args):
    # Bounded probe: cap stdout/stderr, stop timed-out probes, then
    # validate JSON instead of copying it barely checked.
    with tempfile.TemporaryFile() as out, tempfile.TemporaryFile() as err:
        p = subprocess.Popen([str(program), *map(str, args)], stdout=out, stderr=err,
                             cwd=tempfile.gettempdir())
        deadline = time.monotonic() + 5
        try:
            while p.poll() is None:
                if time.monotonic() >= deadline:
                    raise TimeoutError("probe timeout")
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
            raise ValueError(f"probe exit {p.returncode}")
        out.seek(0)
        raw = out.read(MAX_OUTPUT + 1)
        if len(raw) > MAX_OUTPUT:
            raise ValueError("probe output limit")
        result = json.loads(raw)
        if not isinstance(result, dict):
            raise ValueError("invalid probe result")
        return result


def valid_parameters(params):
    if not isinstance(params, list) or len(params) > 4096:
        return False
    seen = set()
    for p in params:
        if not isinstance(p, dict):
            return False
        pid, flags = p.get("id"), p.get("flags")
        if type(pid) is not int or not 0 <= pid < 0xFFFFFFFF or pid in seen:
            return False
        if type(flags) is not int or not 0 <= flags <= 0xFFFFFFFF:
            return False
        if not text(p.get("name"), 1024) or not isinstance(p.get("module", ""), str) or len(p.get("module", "")) > 1024:
            return False
        values = [p.get(k) for k in ("min", "default", "max")]
        if any(not finite_number(v) for v in values) or not values[0] <= values[1] <= values[2]:
            return False
        seen.add(pid)
    return True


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
    probe_path = args.probe.resolve()
    if not probe_path.is_file():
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
            entries = probe(probe_path, "list", path)["plugins"]
            if not isinstance(entries, list) or len(entries) > 4096:
                raise ValueError("invalid descriptor list")
            ids = set()
            for entry in entries:
                if not isinstance(entry, dict) or not text(entry.get("id")) or not text(entry.get("name")) or not isinstance(entry.get("vendor"), str) or len(entry["vendor"]) > 4096 or entry["id"] in ids:
                    raise ValueError("invalid descriptor")
                ids.add(entry["id"])
        except OSError as exc:
            print(f"Could not launch CLAP probe: {exc}; catalog unchanged", file=sys.stderr)
            return 1
        except TimeoutError:
            failed.append({"path": path.as_posix(), "reason": "timeout"})
            continue
        except (ValueError, KeyError, TypeError):
            failed.append({"path": path.as_posix(), "reason": "invalid probe output"})
            continue
        completed += 1
        if len(plugins) + len(entries) > MAX_PLUGINS:
            print("CLAP catalog descriptor limit exceeded; catalog unchanged", file=sys.stderr)
            return 1
        plugins.extend(dict(path=path.as_posix(), id=e["id"], name=e["name"], vendor=e["vendor"]) for e in entries)
    if args.inspect:
        for entry in plugins:
            entry["inspected"] = False
            try:
                info = probe(probe_path, "inspect", entry["path"], entry["id"])
            except OSError as exc:
                print(f"Could not launch CLAP inspection: {exc}; catalog unchanged", file=sys.stderr)
                return 1
            except TimeoutError:
                entry["inspection_error"] = "timeout"
                continue
            try:
                if type(info.get("effect_layout_supported")) is not bool or type(info.get("instrument_layout_supported", False)) is not bool:
                    raise ValueError("invalid layout flags")
                if not info["effect_layout_supported"] and not info.get("instrument_layout_supported", False):
                    entry["inspection_error"] = "not a matching audio effect or instrument"
                    continue
                outputs = info.get("outputs")
                if not isinstance(outputs, list) or len(outputs) != 1 or type(outputs[0]) is not int or not 1 <= outputs[0] <= 8:
                    raise ValueError("invalid output layout")
                if not valid_parameters(info.get("parameters")):
                    raise ValueError("invalid parameters")
                params = [p for p in info["parameters"] if not p["flags"] & 12] # hidden or readonly
                if len(params) > 256 and not info.get("instrument_layout_supported", False):
                    raise ValueError("too many writable parameters")
                entry.update(inspected=True, channels=outputs[0], parameters=params[:256], instrument=bool(info.get("instrument_layout_supported", False)))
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
            payload = json.dumps(dict(schema=1, plugins=plugins, failed=failed), ensure_ascii=True, allow_nan=False)
            if len(payload) > 16 * 1024 * 1024:
                print("CLAP catalog size limit exceeded; catalog unchanged", file=sys.stderr)
                return 1
            handle.write(payload)
        os.replace(temp, args.output)
    finally:
        if temp is not None:
            temp.unlink(missing_ok=True)
    print(f"{len(plugins)} CLAP descriptors from {completed} libraries; {len(failed)} failures; {args.output}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
