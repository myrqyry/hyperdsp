# HyperDSP Faust (trusted DSP)

The source is part of the standard HyperDSP build. Install the compatible
Faust 2.x interpreter runtime separately; no SDK, special HyperDSP build or
bundled compiler binaries are required. See [Runtime setup](runtime-setup.md).

Add **HyperDSP Faust (trusted DSP)**, enable trusted local DSP, and select a
local .dsp file. A mono 1-in/1-out program runs independently on each stream
channel; otherwise the program must match the stream's input/output count.
The interpreter compiles on the serialized control path, discovers up to 64
active UI controls and makes them available in OBS. Initial values are
applied immediately. Live continuous slider edits ramp over 10 ms, with a
16-sample control cadence independent of host callback partitioning and
shared across all mono instances. Buttons, checkboxes and integral-grid
sliders remain immediate. The interpreter's ordinary 256-sample chunk
path is retained when no continuous ramp is active. Fine slider steps
are treated as UI precision, not discrete modes. A rejected edit preserves the last accepted processor;
disable trust or clear the path to bypass. Updating settings rereads the source
file; edits to imported files alone are not automatically detected. Parameters
are keyed by source-content hash and declaration index, so source edits reset
controls to the defaults declared by that source. Optional include directory is passed
to the compiler. Install Faust standard libraries separately for imports.

Only reviewed/trusted local code is supported. This is not a sandbox; source
size, channel count and control limits do not bound compiler or interpreter
resource use. Soundfile UI widgets are rejected; no file picker, MIDI, bargraph
display, graph-node integration, JIT backend, or automatic hot reload is
provided. Script processing does not guarantee real-time deadlines or known
latency. Input/output scratch is preallocated. Engine creation/destruction
occurs off the audio path and failures preserve the last valid engine.
Changes to control metadata or error status request a deferred property
refresh through the [property notification worker](effect-graph.md#property-refresh-lifecycle).

Tested with installed libfaust 2.70.3 (matching upstream headers), using
the actual C interpreter API. Core and libobs tests check dynamic compilation,
parameter metadata, stereo replication, invalid script/layout rejection,
live updates, failed replacement retention, and trust-disabled bypass.
Faust compiler is LGPL-2.1-or-later; review imported library and script terms
separately. Shared system dependency is not redistributed by this build.
