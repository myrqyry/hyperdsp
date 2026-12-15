"""Test the real extracted package, including installed LADSPA tools."""
from pathlib import Path
import subprocess
import sys
import tarfile
import os

ROOT = Path(__file__).resolve().parents[1]
archive, build, version, output = sys.argv[1:]
build, output = Path(build).resolve(), Path(output).resolve()
module = "bin/64bit/hyperdsp.so" if version == "32.2.0" else "hyperdsp.so"
if version not in ("32.2.0", "33.0.3"):
    raise SystemExit("Unsupported version")
graphs = {p.relative_to(ROOT / "examples/graphs").as_posix(): p for p in (ROOT / "examples/graphs").rglob("*.json")}
expected = {module, "LICENSE", "data/LICENSE", "tools/hyperdsp-ladspa-probe",
            "tools/hyperdsp-effects", "tools/scan-ladspa.py", "tools/hyperdsp-clap-probe",
            "tools/scan-clap.py", "tools/hyperdsp-lv2-probe", "tools/scan-lv2.py", "data/licenses/lv2/LICENSE", "data/licenses/lv2/PROVENANCE.md", "tools/hyperdsp-clap-editor", "tools/hyperdsp-audition-playback", "data/licenses/miniaudio/LICENSE", "data/licenses/miniaudio/PROVENANCE.md", "data/licenses/clap/LICENSE", "data/licenses/clap/PROVENANCE.md"} | {f"data/graphs/{n}" for n in graphs}
runtime_line = next(line for line in (build / "CMakeCache.txt").read_text().splitlines()
                    if line.startswith("HYPERDSP_RETRO_RUNTIME_DIR:INTERNAL="))
runtime = Path(runtime_line.split("=", 1)[1])
runtime_assets = {"data/retro-runtime/" + p.relative_to(runtime).as_posix(): p
                  for p in runtime.rglob("*") if p.is_file()}
if not runtime_assets or not (runtime / "espeak-ng").is_file():
    raise SystemExit("Missing bundled voice runtime")
expected.update(runtime_assets)
for name in ("LICENSE", "THIRD_PARTY_LICENSES.md", "PROVENANCE.md"):
    expected.add("data/licenses/tms5220/"+name)
for name in ("COPYING.txt", "PROVENANCE.md"):
    expected.add("data/licenses/fftconvolver/"+name)
for component in ("emusc", "runtime-headers"):
    for name in ("COPYING", "COPYING.LESSER", "PROVENANCE.md"):
        expected.add(f"data/licenses/{component}/{name}")
expected.update(("data/licenses/opus/COPYING", "data/licenses/opus/PROVENANCE.md"))
expected.update(("data/licenses/ymfm/LICENSE", "data/licenses/ymfm/PROVENANCE.md"))
expected.update(("data/licenses/emu76489/LICENSE", "data/licenses/emu76489/PROVENANCE.md"))
expected.update(("data/licenses/gme-chip/COPYING", "data/licenses/gme-chip/COPYING.LESSER", "data/licenses/gme-chip/PROVENANCE.md"))
expected.update(("data/licenses/resid/COPYING", "data/licenses/resid/PROVENANCE.md", "data/licenses/emu2212/LICENSE", "data/licenses/emu2212/PROVENANCE.md"))
expected.update(("data/licenses/stella-tia/License.txt", "data/licenses/stella-tia/PROVENANCE.md"))
expected.update(("data/licenses/cvdsp/LICENSE", "data/licenses/cvdsp/PROVENANCE.md"))
for component in ("dspark", "nncomp", "tinyexpr"):
    for name in ("LICENSE", "PROVENANCE.md"):
        expected.add(f"data/licenses/{component}/{name}")
expected = {f"hyperdsp/{name}" for name in expected}
with tarfile.open(archive, "r:gz") as tar:
    members = tar.getmembers()
    if any(not m.isfile() for m in members) or len(members) != len(expected) or {m.name for m in members} != expected:
        actual = {m.name for m in members}
        raise SystemExit(f"Unexpected installed package inventory: missing={sorted(expected-actual)}, extra={sorted(actual-expected)}, entries={len(members)}, expected={len(expected)}")
    output.mkdir()
    tar.extractall(output, filter="data")
plugin = output / "hyperdsp"
for name in ("LICENSE", "THIRD_PARTY_LICENSES.md", "PROVENANCE.md"):
    if (plugin/"data/licenses/tms5220"/name).read_bytes() != (ROOT/"third_party/tms5220"/name).read_bytes():
        raise SystemExit("TMS5220 notice mismatch: "+name)
for name in ("COPYING.txt", "PROVENANCE.md"):
    if (plugin/"data/licenses/fftconvolver"/name).read_bytes() != (ROOT/"third_party/fftconvolver"/name).read_bytes():
        raise SystemExit("FFTConvolver notice mismatch: "+name)
for component, source_dir in (("emusc", "emusc-effects"), ("runtime-headers", "runtime-headers")):
    for name in ("COPYING", "COPYING.LESSER", "PROVENANCE.md"):
        if (plugin / "data/licenses" / component / name).read_bytes() != (ROOT / "third_party" / source_dir / name).read_bytes():
            raise SystemExit(f"Runtime license mismatch: {component}/{name}")
for name, source in (("COPYING", build / "deps/opus-1.6.1-src/opus-1.6.1/COPYING"),
                     ("PROVENANCE.md", ROOT / "third_party/opus/PROVENANCE.md")):
    if (plugin / "data/licenses/opus" / name).read_bytes() != source.read_bytes():
        raise SystemExit("Opus notice mismatch: " + name)
for name in ("LICENSE", "PROVENANCE.md"):
    if (plugin / "data/licenses/ymfm" / name).read_bytes() != (ROOT / "third_party/ymfm" / name).read_bytes():
        raise SystemExit("ymfm notice mismatch: " + name)
for name in ("LICENSE", "PROVENANCE.md"):
    if (plugin / "data/licenses/emu76489" / name).read_bytes() != (ROOT / "third_party/emu76489" / name).read_bytes():
        raise SystemExit("emu76489 notice mismatch: " + name)
for name in ("COPYING", "COPYING.LESSER", "PROVENANCE.md"):
    if (plugin / "data/licenses/gme-chip" / name).read_bytes() != (ROOT / "third_party/gme-chip" / name).read_bytes():
        raise SystemExit("GME notice mismatch: " + name)
for component, names in (("resid", ("COPYING", "PROVENANCE.md")), ("emu2212", ("LICENSE", "PROVENANCE.md"))):
    for name in names:
        if (plugin / "data/licenses" / component / name).read_bytes() != (ROOT / "third_party" / component / name).read_bytes():
            raise SystemExit(f"Chip notice mismatch: {component}/{name}")
for name in ("License.txt", "PROVENANCE.md"):
    if (plugin / "data/licenses/stella-tia" / name).read_bytes() != (ROOT / "third_party/stella-tia" / name).read_bytes():
        raise SystemExit("Stella TIA notice mismatch: " + name)
for name in ("LICENSE", "PROVENANCE.md"):
    if (plugin / "data/licenses/cvdsp" / name).read_bytes() != (ROOT / "third_party/cvdsp" / name).read_bytes():
        raise SystemExit("CV_DSP notice mismatch: " + name)
for name in ("LICENSE", "PROVENANCE.md"):
    if (plugin / "data/licenses/clap" / name).read_bytes() != (ROOT / "third_party/clap" / name).read_bytes():
        raise SystemExit("CLAP notice mismatch: " + name)
for component in ("dspark", "nncomp", "tinyexpr"):
    for name in ("LICENSE", "PROVENANCE.md"):
        if (plugin / "data/licenses" / component / name).read_bytes() != (ROOT / "third_party" / component / name).read_bytes():
            raise SystemExit(f"Runtime notice mismatch: {component}/{name}")
for name, source in runtime_assets.items():
    if (plugin / name).read_bytes() != source.read_bytes():
        raise SystemExit(f"Voice runtime asset mismatch: {name}")
if not os.access(plugin / "data/retro-runtime/espeak-ng", os.X_OK):
    raise SystemExit("Voice renderer executable mode lost")
# Xvfb and its helpers must start with the host PATH. Only the actual
# libobs child gets the hermetic speech environment.
subprocess.run(["xvfb-run", "-a", "/usr/bin/env", "PATH=/nonexistent",
                "ESPEAK_DATA_PATH=/nonexistent",
                str(build / "verify-retro-speech-obs"), str(plugin / module),
                str(plugin / "data"), "OFF", "ON"], check=True)

for name in ("LICENSE", "data/LICENSE"):
    if (plugin / name).read_bytes() != (ROOT / "LICENSE").read_bytes():
        raise SystemExit("License mismatch")
for name, source in graphs.items():
    if (plugin / "data/graphs" / name).read_bytes() != source.read_bytes():
        raise SystemExit(f"Preset mismatch: {name}")
if (plugin / "tools/scan-ladspa.py").read_bytes() != (ROOT / "tools/scan-ladspa.py").read_bytes():
    raise SystemExit("Scanner script mismatch")
if (plugin / "tools/scan-clap.py").read_bytes() != (ROOT / "tools/scan-clap.py").read_bytes():
    raise SystemExit("CLAP scanner script mismatch")
for tool in ("hyperdsp-ladspa-probe", "hyperdsp-effects", "hyperdsp-clap-probe", "hyperdsp-clap-editor", "hyperdsp-audition-playback", "hyperdsp-lv2-probe", "scan-lv2.py"):
    if not os.access(plugin / "tools" / tool, os.X_OK):
        raise SystemExit(f"Tool executable mode lost: {tool}")
subprocess.run(["xvfb-run", "-a", str(build / "verify-catalog-obs"), str(plugin / module), str(plugin / "data"), "/usr/lib/ladspa/amp.so"], check=True)
catalog = output / "catalog.json"
subprocess.run([sys.executable, str(plugin / "tools/scan-ladspa.py"), "--probe", str(plugin / "tools/hyperdsp-ladspa-probe"), "--output", str(catalog), "/usr/lib/ladspa/amp.so"], check=True)
subprocess.run([sys.executable, str(ROOT / "tests/verify-library-cli.py"), str(plugin / "tools/hyperdsp-effects"), str(catalog)], check=True)
subprocess.run([sys.executable, str(ROOT / "tests/verify-clap-probe.py"), str(plugin / "tools/hyperdsp-clap-probe"), str(build / "hyperdsp-clap-fixture.clap")], check=True)
subprocess.run([sys.executable, str(ROOT / "tests/verify-clap-discovery.py"), str(plugin / "tools/scan-clap.py"), str(plugin / "tools/hyperdsp-clap-probe"), str(build / "hyperdsp-clap-fixture.clap")], check=True)
subprocess.run([sys.executable, str(ROOT / "tests/verify-audition-playback.py"), str(plugin / "tools/hyperdsp-audition-playback")], check=True)
subprocess.run([sys.executable, str(ROOT / "tests/verify-lv2-probe.py"), str(plugin / "tools/hyperdsp-lv2-probe"), str(plugin / "tools/scan-lv2.py"), str(build / "hyperdsp-test.lv2")], check=True)
print(f"Verified extracted {version} layout, installed scanner, effect CLI and {len(graphs)} presets")
