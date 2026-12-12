# LV2 qualification

HyperDSP's initial Linux LV2 host supports qualified effects in the OBS
Effect Builder and live Graph filter, as well as offline qualification. It loads the installed
Lilv ABI (liblilv-0.so.0) dynamically through the existing trusted runtime
loader. The ISC public headers are vendored with provenance; neither Lilv
nor any third-party plugin implementation is redistributed. A missing
runtime is reported rather than causing the OBS module to fail loading.

## Qualification tools

Build the hyperdsp-lv2-probe target and use an absolute bundle directory:

    build/hyperdsp-lv2-probe list /usr/lib/lv2/amp-swh.lv2
    build/hyperdsp-lv2-probe inspect /usr/lib/lv2/amp-swh.lv2 http://plugin.org.uk/swh-plugins/amp
    build/hyperdsp-lv2-probe check /usr/lib/lv2/amp-swh.lv2 http://plugin.org.uk/swh-plugins/amp gain -6.0206
    python3 tools/scan-lv2.py --probe build/hyperdsp-lv2-probe --output /tmp/lv2-catalog.json /usr/lib/lv2/amp-swh.lv2

With no explicit paths, the scanner uses LV2_PATH when defined, otherwise
existing conventional Linux locations. It discovers direct .lv2 bundle
directories, not arbitrary nested directories. The default output is the
HyperDSP module config directory under OBS, lv2-catalog.json. No scan is
run automatically during OBS startup. All catalog entries retain exact
absolute bundle path and plugin URI. Unsupported plugins retain a reason.
Each bundle listing and each descriptor's inspection and bounded PCM test
run in separate subprocesses with five-second deadlines and output limits.
Infrastructure failure or all failed bundle probes preserve the previous
catalog; a successful partial scan publishes diagnostics and results
atomically. The scanner is for trusted installed native plugins; isolation
is a crash boundary, not a security sandbox.

## Initial supported contract

- Audio effects with matching input/output counts, 1–8 channels.
  Mono effects are independently instantiated per host channel.
- Ordinary float audio and scalar control input/output ports, finite
  numeric ranges and defaults, and integer/toggle validation.
- The standard hardRTCapable declaration or the explicitly declared
  legacy SWH pluginProperty/hardRtCapable spelling. Metadata declarations
  are admission hints, not demonstrated real-time performance.
- Required URID map/unmap, options and boundedBlockLength features are
  supported. Advertised block lengths are 1–256 frames (nominal 256);
  sample rate is the actual instance rate. Unknown required features or
  options, fixed/power-of-two block requirements, unsupported required port
  types are rejected. CV inputs and outputs
  and explicitly optional disconnected ports are supported. Continuous sample-rate-scaled
  controls and named enumerations are supported, but combining sample-rate
  scaling with discrete controls is not supported. Host-designated freewheel inputs are connected
  to zero (live processing semantics, including offline audition) and
  excluded from user controls.
- Explicit latency-reporting control ports are supported; effects without such a port retain unknown latency.
- Private preallocated input/output buffers, bounded chunks of at most
  256 frames, no audio-path Lilv discovery, allocation or locks in the host.
  Nonfinite input is replaced by silence; nonfinite plugin output latches
  a fault and silences the complete block and subsequent processing.
  Preparation and retirement serialize discovery and lifecycle work.

The check renders 16,384 frames of deterministic, channel-distinct 997 Hz
tone at 48 kHz. RMS is evidence of finite processing, not proof of intended
effect quality, audible output, tail behavior or hard real-time safety.
Silence is allowed because a gate/delay may legitimately produce no output
during the bounded test. GUI, state, presets, instruments, event/atom/worker
support and other operating systems are
outside this initial contract.

## Local verification

Fixture tests exercise channel isolation, nonfinite recovery, invalid
controls, unsupported extensions, exact bundle/URI, discovery failures,
missing runtime, and catalog preservation. The actual installed SWH
amplifier at -6.0206 dB rendered 16,384 frames with input RMS
0.0698807858 and output RMS 0.0349403904. A representative scan of 14
installed bundles listed 52 descriptors and qualified 10; the other 42
were rejected with reasons. The full installed library was not scanned.
The four focused LV2/CLAP tests and staged helper/catalog verification
passed, and the Linux CI inventory has 112 configured tests.

## Effect Builder and live graph

Use **Effects → Scan LV2**; the catalog refreshes automatically when scanning finishes. The
library only exposes entries with a valid qualification record, and marks
incompatible channel layouts or missing bundles unavailable. Search by
name or LV2, add a node, and edit controls using the generated inspector.
The graph saves the exact bundle and plugin URI (lv2: followed by the
absolute bundle path, TAB, and URI). Graph preparation revalidates the
layout, controls, and identity against the locally qualified catalog;
an imported graph cannot authorize an arbitrary plugin. Direct parameter
edits remain draft-only until Apply. Continuous input controls are
bindable to macros; discrete controls are not. Existing graph/preset
storage persists numerical settings and supported native state snapshots.

Preview and Audition prepare independent approved instances. These are
tone/PCM comparisons, not a claim of linear response. Unknown external
latency is indicated in the results. Fixed-latency budgets require known latency. LV2 rack bypass remains excluded, even with a valid report.
A nonfinite plugin output latches a fault; the affected node becomes
silent and status identifies the LV2 failure. Apply replaces the failed
instance. Invalid candidate graphs retain the last accepted graph.
The live plugin is trusted native code in the OBS process, not a
crash-sandboxed plugin. Qualification does not prove real-time safety.

The scanner's current probe inherits its scanner process group, so
OBS shutdown can stop both. A per-probe deadline kills the direct
helper. This is process ownership, not containment of arbitrary code.

## Extended host features

Every instance owns its feature descriptors, terminated options array,
and a preallocated URI table for 512 distinct URIs of up to 1,023 bytes
each (about 512 KiB per instance). IDs and unmapped string addresses
remain stable for its lifetime. New mappings use a non-waiting atomic
writer claim; unknown IDs, capacity exhaustion, oversized URIs and
concurrent new mappings may return the LV2 failure value. The host
performs no allocation or blocking wait in these callbacks; plugins
should still cache URIDs rather than repeatedly map in their audio
callback. This bounded implementation is not a real-time timing
guarantee. The host supplies typed instance options for min/max/nominal
block length and sample rate, not a dynamic options interface. It does
not advertise fixed or power-of-two blocks, atom/event support or
worker scheduling.

The same representative 14-bundle, 52-descriptor rescan now qualifies
13 effects instead of 10. Newly qualified: DISTRHO 3 Band EQ and Carla
Audio Gain (mono and stereo). The fixture requires the new features
and checks exact option types/values, a second sample rate, odd-sized
processing, stable map/unmap across processing, and hidden freewheel.
Unknown required option and fixed-block declarations are rejected.

## Scaled controls and enumerations

Continuous ports with the sampleRate property store the unscaled metadata
value in graph JSON, including macro endpoints. During preparation and
processing the host multiplies by the actual instance sample rate. The
Builder shows the corresponding scaled value at the current OBS sample
rate and converts edits back to the saved representation. For example,
a saved value of 0.125 becomes 6000 at 48 kHz or 5512.5 at 44.1 kHz.
Numeric port defaults and limits must be valid in the unscaled domain.
Out-of-range metadata is not silently repaired.

Enumerated ports require finite, unique scale points with labels and a
default matching one of those points. The inspector uses named choices
with their numeric identities; negative and fractional choices are
supported. Arbitrary values and continuous macro bindings to enumerations
are rejected. Existing catalogs without the new metadata remain readable;
rescan to expose the new controls. The engine always revalidates metadata
at preparation. Sample-rate-scaled discrete controls remain excluded.

Rescanning the same 14 bundles (52 descriptors) now qualifies 15 effects,
including Glame Bandpass Analog Filter and Glame Bandpass Filter. Both
passed offline PCM qualification. The fixture verifies scaled values at
48 and 44.1 kHz, discrete choices, invalid values and independent voices.

## Extended port compatibility

CV inputs with valid numeric metadata use independent preallocated
float buffers, filled with the control value for each processing chunk.
They support the existing continuous macro bindings, not arbitrary
audio-rate patch cables. The Builder labels them as CV controls. CV
outputs receive their own scratch buffers and are discarded; they are
never routed to main audio channels. Optional sidechain ports and
unsupported explicitly connectionOptional ports receive a NULL connection
per the LV2 contract. Required sidechain ports are rejected rather than
being mistaken for ordinary audio inputs. The library reports disconnected
optional ports and unrouted CV output counts. Existing catalog records
remain readable; rescan to expose new capabilities.

The host now advertises inPlaceBroken because all native audio and CV
input/output buffers have distinct storage. isLive is still unsupported
because offline qualification and audition do not promise wall-clock
processing. Required atom/event ports, asymmetric main audio layouts,
and actual sample-aligned sidechain routing remain unsupported.

The same 14-bundle, 52-descriptor scan now qualifies 16 plugins. CS
Phaser 1 is newly qualified and its actual offline PCM changes with
out_mix=0.75 (input RMS 0.0698807858, output RMS 0.0631355229).
Some installed CV effects still have inconsistent scaled defaults;
these are deliberately rejected rather than guessing corrected metadata.

## Reported latency and compensation

Both modern latency designation and legacy reportsLatency metadata are
accepted on exactly one scalar output port. After applying graph values
and initial macros, an unpublished instance runs zero frames as specified
by LV2. Each voice must report the same finite integer delay of 0–16384
samples. Missing, invalid, excessive, fractional or inconsistent reports
reject preparation. The reported delay feeds the existing parallel-path
alignment, fixed output budget and audition alignment. Plugins without
a report retain the previous unknown-latency policy; no zero assumption.
Scan records describe only the default settings at 48 kHz; Apply obtains
a fresh report at the actual rate/settings.

A changed/invalid report during processing latches a fault and silences
the affected node until Apply; it does not silently resize compensation
on the audio callback. The accepted graph's latency metadata describes
the prepared plan, with failure indicated separately. LV2 rack bypass
remains excluded, and automatic dynamic latency reconfiguration is not
implemented. This is graph-local compensation, not OBS-wide sync.
Reported latency is a plugin contract, not independent proof of its
actual audio delay.

A separate scan of nine installed bundles (10 descriptors) qualified
AM Pitchshifter (256 samples), DJ EQ mono/stereo (3), Fast Lookahead
Limiter (240), and fixed Lookahead Limiter (8191). Other descriptors
failed metadata validation, bounded latency or native dependency loading.

## Bounded native state snapshots

After scanning, effects that advertise the LV2 state interface expose
**Capture LV2 snapshot** in the inspector. The worker opens a fresh
catalog-approved draft instance, applies the base port settings and
runs one silent frame before saving. It does not capture running audio,
live modulation, the running filter or native GUI edits. Capture saves
only the plugin's state-interface properties, not its control ports.
Numeric parameters and macros remain independently editable. Clear LV2
snapshot removes the native properties without clearing numeric settings.
Apply, graph presets, Preview and Audition restore the snapshot into
fresh instances before applying numeric controls and measuring latency.

The initial state contract is deliberately narrow: up to 256 unique URI
properties of portable POD Atom Float, Double, Int, Long or Bool type,
finite floats, canonical scalar bytes, and a 24 KiB per-node limit within
the existing 64 KiB graph document. The snapshot contains the plugin URI;
local catalog approval is still required for the exact bundle and URI.
Property keys/types are persisted as URI strings, not instance-specific
numeric URIDs. Independently replicated mono voices must save identical
state or capture is rejected. Restore status is checked; malformed or
incompatible snapshots cannot replace a working graph. The snapshot is
a HyperDSP graph field, not an LV2 Turtle preset import/export format.

Paths, files, arbitrary binary/compound Atom values, nonportable data,
and state requiring additional host features are unsupported. A metadata
state-interface declaration is not evidence that a plugin can save this
subset. In the installed-library sample, Stereo Phase Scope declared
state but its native save was rejected for unsupported properties. The
state round-trip is verified with the purpose-built fixture, not an
arbitrary third-party plugin. State callbacks operate off the audio
thread but still execute trusted plugin code in process.

Next: instruments, atom/event ports and actual sidechain routing. Native
plugin UI, file-backed state and other platforms remain separate.


## Live control interpolation

For an already processing LV2 engine, continuous scalar target edits use
10 ms interpolation with a persistent 16-sample control cadence; CV input
ports receive sample-by-sample ramps on one shared clock across instances.
Initial values and discrete controls (integer, toggle, enumeration and
declared trigger properties) remain immediate. All ports on plugins with
reported latency retain immediate updates, so the existing latency-change
fault policy is not deferred by a ramp. No extra audio buffering is used.
The engine still honors the admitted variable-block contract; plugins
requiring fixed/power-of-two blocks are not newly supported. A plugin may
interpret an apparently continuous control as a state-changing command;
host metadata cannot establish every third-party control's semantics.
