#!/usr/bin/env python3
"""Build the separately packaged offline eSpeak renderer from pinned source."""
import argparse
import hashlib
from pathlib import Path
import shutil
import subprocess
import tarfile
import tempfile
import urllib.request

VERSION = "1.52.0"
ARCHIVE = f"espeak-ng-{VERSION}.tar.gz"
URL = f"https://codeload.github.com/espeak-ng/espeak-ng/tar.gz/refs/tags/{VERSION}"
SHA256 = "bb4338102ff3b49a81423da8a1a158b420124b055b60fa76cfb4b18677130a23"

def run(*args):
    subprocess.run([str(arg) for arg in args], check=True)

def patch_compat_headers(source):
    """Keep native include-next on GCC/Clang; select shims on MSVC."""
    for name in ("endian", "unistd", "getopt"):
        header = source / "src/include/compat" / (name + ".h")
        contents = header.read_text()
        old = f"#if __has_include_next(<{name}.h>)"
        if contents.count(old) != 1 or not contents.rstrip().endswith("#endif"):
            raise SystemExit(f"Unexpected upstream compatibility header: {name}")
        contents = contents.replace(old,
            "#if defined(__has_include_next)\n"
            "#define HYPERDSP_ESPEAK_HAS_INCLUDE_NEXT(h) __has_include_next(h)\n"
            "#else\n"
            "#define HYPERDSP_ESPEAK_HAS_INCLUDE_NEXT(h) 0\n"
            "#endif\n"
            f"#if HYPERDSP_ESPEAK_HAS_INCLUDE_NEXT(<{name}.h>)", 1)
        if name == "endian":
            # On Darwin use the SDK's byte-order API, not a potentially
            # incompatible endian.h discovered by Clang's include search.
            for condition in ("#if HYPERDSP_ESPEAK_HAS_INCLUDE_NEXT(<endian.h>)",
                              "#elif __has_include(<sys/endian.h>)"):
                if contents.count(condition) != 1:
                    raise SystemExit("Unexpected upstream endian selection")
                directive, expression = condition.split(" ", 1)
                contents = contents.replace(condition, directive + " !defined(__APPLE__) && " + expression, 1)
        before, end = contents.rsplit("#endif", 1)
        header.write_text(before + "#undef HYPERDSP_ESPEAK_HAS_INCLUDE_NEXT\n#endif" + end)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    parser.add_argument("--archive", type=Path, help="Already downloaded pinned source archive")
    args = parser.parse_args()
    output = args.output.resolve()
    if output.exists() and (not output.is_dir() or any(output.iterdir())):
        raise SystemExit(f"Refusing to overwrite {output}")
    output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="hdsp-") as temp:
        work = Path(temp)
        archive = work / ARCHIVE
        if args.archive:
            shutil.copyfile(args.archive, archive)
        else:
            with urllib.request.urlopen(URL, timeout=60) as response, archive.open("wb") as file:
                shutil.copyfileobj(response, file)
        if hashlib.sha256(archive.read_bytes()).hexdigest() != SHA256:
            raise SystemExit("eSpeak source checksum mismatch")
        with tarfile.open(archive, "r:gz") as tar:
            tar.extractall(work, filter="data")
        source = work / f"espeak-ng-{VERSION}"
        # Upstream 1.52.0 probes/fetches sonic even with USE_LIBSONIC=OFF.
        # Skip that unused dependency so no unpinned download is involved.
        deps = source / "cmake/deps.cmake"
        old = "if (SONIC_LIB AND SONIC_INC)"
        contents = deps.read_text()
        if contents.count(old) != 1:
            raise SystemExit("Unexpected upstream dependency configuration")
        deps.write_text(contents.replace(old,
            "if (DEFINED USE_LIBSONIC AND NOT USE_LIBSONIC)\n  set(HAVE_LIBSONIC OFF)\nelseif (SONIC_LIB AND SONIC_INC)", 1))
        patch_compat_headers(source)
        build = work / "build"
        run("cmake", "-S", source, "-B", build,
            "-DCMAKE_BUILD_TYPE=Release", "-DCMAKE_POLICY_VERSION_MINIMUM=3.5",
            "-DBUILD_SHARED_LIBS=OFF", "-DBUILD_TESTING=OFF",
            "-DUSE_MBROLA=OFF", "-DUSE_LIBSONIC=OFF", "-DUSE_LIBPCAUDIO=OFF",
            "-DUSE_ASYNC=OFF", "-DUSE_KLATT=ON", "-DUSE_SPEECHPLAYER=ON")
        run("cmake", "--build", build, "--config", "Release", "--target", "data", "--parallel", "4")
        import os
        binary_name = "espeak-ng.exe" if os.name == "nt" else "espeak-ng"
        candidates = [p for p in (build / "src").rglob(binary_name) if p.is_file() and not p.is_symlink()]
        if len(candidates) != 1:
            raise SystemExit(f"Expected one built renderer, got {candidates}")
        runtime = work / "runtime"
        runtime.mkdir()
        shutil.copy2(candidates[0], runtime / binary_name)
        # Preserve all compiled dictionary and voice data from the exact
        # release, rather than silently using the host's data directory.
        shutil.copytree(build / "espeak-ng-data", runtime / "espeak-ng-data")
        licenses = runtime / "licenses"
        licenses.mkdir()
        for file in sorted(source.glob("COPYING*")):
            shutil.copy2(file, licenses / file.name)
        shutil.copy2(archive, runtime / ARCHIVE)
        # Include corresponding modified source build recipe in the package.
        shutil.copy2(Path(__file__), runtime / "build-retro-runtime.py")
        (runtime / "SOURCE.txt").write_text(
            f"eSpeak NG {VERSION}\nSource: {URL}\nSHA256: {SHA256}\n"
            "Separate GPL-3.0-or-later executable; no linking to HyperDSP.\n"
            "Corresponding source archive and build recipe included.\n", encoding="utf-8")
        # Publish only after a real local render from this exact directory.
        result = subprocess.run([str(runtime / binary_name), "--path=" + str(runtime),
            "--stdin", "--stdout", "-v", "en-us+klatt"], input=b"HELLO THERE",
            stdout=subprocess.PIPE, stderr=subprocess.PIPE, check=True, timeout=10)
        if len(result.stdout) < 1000 or result.stdout[:4] != b"RIFF":
            raise SystemExit("Bundled renderer did not produce speech")
        if output.exists():
            output.rmdir()  # Ninja may create the empty output directory.
        # Build in a short path: upstream phoneme compiler has fixed path buffers.
        with tempfile.TemporaryDirectory(prefix=".stage-", dir=output.parent) as staging:
            ready = Path(staging) / "runtime"
            shutil.copytree(runtime, ready)
            ready.rename(output)
        print(f"RETRO_RUNTIME_BUILT {output}", flush=True)

if __name__ == "__main__":
    main()
