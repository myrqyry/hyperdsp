# Formula bindings pilot

This standalone experiment exposes the exact production HyperDSP
compile_formula_curve implementation to JavaScript. No changes to
the OBS module, TinyExpr source, normal build, or installed plugin.
It is not yet an npm package or a consumer integration.

Native Linux Node-API version 8, without NAN or npm dependencies:
load the compiled formula.node using require/createRequire.
Its compileFormula(expression) returns a new Float32Array of
256 periodic samples, or null for an invalid expression.
The browser ESM loader compileWasmFormula(bytes) returns the same
synchronous compileFormula function after initialization. It uses
a local WASI reactor, not Emscripten, and neither wrapper evaluates
arbitrary JavaScript. Use from a settings/control worker rather
than an audio or render callback. Formula semantics remain those
documented in ../../docs/formula-modulation.md.

```js
import { compileWasmFormula } from './wasm.mjs';
const compileFormula = await compileWasmFormula(
  await fetch('./formula.wasm').then(r => r.arrayBuffer())
);
const curve = compileFormula('sin(2*pi*p)^3');
if (curve === null) throw new Error('Invalid formula');
```

The WASM loader accepts only the small expected WASI host-I/O
import allowlist and throws if any of those functions is invoked.
No host filesystem, process or network access is provided. Inputs
are bounded to 256 UTF-8 bytes; invalid grammar and nonfinite
samples return null, non-string arguments throw TypeError. A
successful call returns independent JS-owned storage. The
reactor has an 8 MiB linear memory maximum and traps on C++ OOM;
it is not a hardened adversarial-input security boundary.

## Reproduce on Linux

Requires GCC/C++20, Node with matching Node-API headers,
Clang 18 and a locally extracted Ubuntu noble WASI sysroot.
No OBS SDK required. The following downloads packages into a
new directory, not a system-wide installation. Use a drive
with available space. Package versions can be selected from the
configured APT index; see exact recorded package hashes below.

```sh
mkdir -p /path/to/work/debs /path/to/work/sdk
cd /path/to/work/debs
apt-get download wasi-libc lld-18 libc++-18-dev-wasm32 \
  libc++abi-18-dev-wasm32 libclang-rt-18-dev-wasm32
for f in *.deb; do dpkg-deb -x "$f" ../sdk; done
cd /path/to/hyperdsp
tools/formula-bindings/build-linux.sh /path/to/work/sdk/usr /path/to/work/output
python3 tools/formula-bindings/verify-browser.py /path/to/work/output
```

The output directory must be new. NODE_INCLUDE_DIR may override
the default headers next to the active Node executable. The build
script compiles upstream TinyExpr separately as C, then uses the
unchanged production C++ compiler source for both targets.
The WASI distro libc++ has throwing allocation code without a
compatible linked exception runtime; the reactor supplies scalar
new/delete backed by malloc/free with fail-stop OOM semantics.
This workaround is WASM-only. It does not change native C++.

## Qualification (2026-12-11)

Linux native addon built with Node-API v8 on Node 24.20.0;
same binary passed Node 20.19.4, 22.18.0 and 26.8.2 too.
Actual headless Chromium loaded the WASM and ES module over
loopback HTTP under a self-only CSP. Compared all 3072 values
from 12 valid formulas to the native reference: max error 0
(observed, not a universal cross-platform bit-parity guarantee).
14 invalid expressions, non-string inputs and buffer ownership
passed in each test. The existing production formula CTest passed.
Only six fixture requests, all loopback. No browser application
integration, npm publication, Windows/macOS native addon, or
system-wide toolchain installation. Full plugin suite was not rerun:
production source and build definitions are unchanged.

Qualified toolchain package SHA256 (downloaded from the configured
APT repository, saved without installation):
- 02049e11cdd233324d889c7ee317e05ef5ba0e09cdea0e6d74683897eebdcdf3  libc++-18-dev-wasm32_1%3a18.1.3-1ubuntu1_all.deb
- 873e3a1310e9853ef16960ba2c2df19e8640e087518934c1f1f90af21aa3aa5f  libc++abi-18-dev-wasm32_1%3a18.1.3-1ubuntu1_all.deb
- a88121b16973981e9e15d923b666455f87ba981344424120e0382e052addfc89  libclang-rt-18-dev-wasm32_1%3a18.1.3-1ubuntu1_all.deb
- c574594d714bf445f4c2323fa99374c05b79be09a3899edbf9d4b7265c9ccc57  lld-18_1%3a18.1.3-1ubuntu1_amd64.deb
- 27d110012b8f82a92f5c8b5d0e959cd4d7edb23359577c37b92f7ba49eec6bd1  wasi-libc_0.0~git20230113.4362b18-3_all.deb

Receipts, binaries, and extracted packages remain in local storage.
The existing repository and vendored dependency license terms apply;
do not publish these binaries independently without packaging and
license review.
