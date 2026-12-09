"""Opt-in Xvfb integration driver; never run against a user's desktop."""
import ctypes as c
import ctypes.util
import os
import re
import subprocess
import sys
import time

if os.environ.get("HYPERDSP_TEST_NATIVE_GUI") != "1":
    raise SystemExit("Native editor GUI interaction requires explicit test opt-in")

x = c.CDLL(ctypes.util.find_library("X11"))
t = c.CDLL(ctypes.util.find_library("Xtst"))
x.XOpenDisplay.restype = c.c_void_p
display = x.XOpenDisplay(None)
if not display:
    raise SystemExit("No test X11 display")
x.XCloseDisplay.argtypes = [c.c_void_p]
x.XSync.argtypes = [c.c_void_p, c.c_int]
t.XTestFakeMotionEvent.argtypes = [c.c_void_p, c.c_int, c.c_int, c.c_int, c.c_ulong]
t.XTestFakeButtonEvent.argtypes = [c.c_void_p, c.c_uint, c.c_int, c.c_ulong]
try:
    for _ in range(50):
        tree = subprocess.check_output(["xwininfo", "-root", "-tree"], text=True)
        window = next((line for line in tree.splitlines() if '"HyperDSP · Native draft editor"' in line), "")
        match = re.search(r"(\d+)x(\d+)[+-]\d+[+-]\d+\s+([+-]\d+)([+-]\d+)", window)
        if match:
            break
        time.sleep(.1)
    else:
        raise SystemExit("Native editor window not found")
    w, h, px, py = map(int, match.groups())
    time.sleep(.35)  # fixture GUI timer and silent process exchange
    discard = len(sys.argv) > 1 and sys.argv[1] == "discard"
    t.XTestFakeMotionEvent(display, 0, px + w * (3 if discard else 1) // 4, py + h - 22, 0)
    x.XSync(display, 0)
    t.XTestFakeButtonEvent(display, 1, 1, 0)
    x.XSync(display, 0)
    time.sleep(.05)
    t.XTestFakeButtonEvent(display, 1, 0, 0)
    x.XSync(display, 0)
finally:
    x.XCloseDisplay(display)
