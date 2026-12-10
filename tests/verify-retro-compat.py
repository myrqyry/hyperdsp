#!/usr/bin/env python3
"""Check pinned eSpeak headers with and without the include-next extension."""
import hashlib
import importlib.util
from pathlib import Path
import subprocess
import sys
import tarfile
import tempfile

sys.dont_write_bytecode = True
root = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("retro_recipe", root / "tools/build-retro-runtime.py")
recipe = importlib.util.module_from_spec(spec)
spec.loader.exec_module(recipe)
archive = Path(sys.argv[1])
assert hashlib.sha256(archive.read_bytes()).hexdigest() == recipe.SHA256
compiler = sys.argv[2] if len(sys.argv) > 2 else "cc"
with tempfile.TemporaryDirectory() as directory:
    work = Path(directory)
    with tarfile.open(archive) as tar:
        tar.extractall(work, filter="data")
    source = work / ("espeak-ng-" + recipe.VERSION)
    recipe.patch_compat_headers(source)
    compat = source / "src/include/compat"
    fallback = work / "fallback/sys"
    fallback.mkdir(parents=True)
    (fallback / "endian.h").write_text("#define FALLBACK_ENDIAN_PRESENT 1\n")
    def compile(text, *flags):
        subprocess.run([compiler, "-fsyntax-only", "-x", "c", "-I" + str(compat),
                        *flags, "-"], input=text, text=True, check=True)
    includes = "#include <unistd.h>\n#include <getopt.h>\n#include <endian.h>\n"
    compile(includes + "int main(void){return getpid()==0;}\n")
    compile(includes + """#ifndef FALLBACK_ENDIAN_PRESENT
#error Expected fallback
#endif
#ifdef HYPERDSP_ESPEAK_HAS_INCLUDE_NEXT
#error Leaked private macro
#endif
int main(void){struct option o;return sizeof(o)==0;}
""", "-U__has_include_next", "-I" + str(fallback.parent))
    # Apple must select its SDK byte-order shim even if another include
    # directory advertises a non-SDK endian.h.
    apple = work / "apple-sdk"
    (apple / "libkern").mkdir(parents=True)
    (apple / "libkern/OSByteOrder.h").write_text(
        "#define APPLE_BYTE_ORDER_PRESENT 1\n#define OSSwapHostToBigInt16(x) (x)\n")
    (apple / "endian.h").write_text("#error Wrong non-SDK endian header\n")
    compile("""#include <endian.h>
#ifndef APPLE_BYTE_ORDER_PRESENT
#error Apple byte order shim not selected
#endif
int main(void){return htobe16(1)!=1;}
""", "-nostdinc", "-D__APPLE__=1", "-I" + str(apple))
print("RETRO_COMPAT_PASS")
