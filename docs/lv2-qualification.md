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
- No required extensions. Reject sample-rate-scaled or enumerated
  controls, non-audio/control ports and latency-reporting plugins.
- Unknown latency (do not use a zero delay assumption for compensation).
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
support, URID mapping, latency reporting and other operating systems are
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

Use **Effects → Scan LV2**, then **Reload** when scanning finishes. The
library only exposes entries with a valid qualification record, and marks
incompatible channel layouts or missing bundles unavailable. Search by
name or LV2, add a node, and edit controls using the generated inspector.
The graph saves the exact bundle and plugin URI (lv2: followed by the
absolute bundle path, TAB, and URI). Graph preparation revalidates the
layout, controls, and identity against the locally qualified catalog;
an imported graph cannot authorize an arbitrary plugin. Direct parameter
edits remain draft-only until Apply. Continuous input controls are
bindable to macros; discrete controls are not. Existing graph/preset
storage persists the numerical settings, not native LV2 state.

Preview and Audition prepare independent approved instances. These are
tone/PCM comparisons, not a claim of linear response. Unknown external
latency is indicated in the results, and the fixed-latency budget and
latency-aligned rack bypass reject graphs/racks containing LV2 nodes.
A nonfinite plugin output latches a fault; the affected node becomes
silent and status identifies the LV2 failure. Apply replaces the failed
instance. Invalid candidate graphs retain the last accepted graph.
The live plugin is trusted native code in the OBS process, not a
crash-sandboxed plugin. Qualification does not prove real-time safety.

The scanner's current probe inherits its scanner process group, so
OBS shutdown can stop both. A per-probe deadline kills the direct
helper. This is process ownership, not containment of arbitrary code.

Next: extend the required-feature/port contract, including bounded block
size, options and URID mapping, then latency reporting, state and
instruments. Native plugin UI and other platforms remain separate.
