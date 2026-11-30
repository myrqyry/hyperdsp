---
name: hyperdsp-graph-automation
description: Use for HyperDSP graph preset recall, clickless parameter automation, transition/crossfade, modulation and optional native actions. Not for visual shader code, neural audio inference or new Timeline schedulers.
---

# HyperDSP graph automation

1. Read docs/effect-graph.md, docs/presets.md, docs/realtime-profiling.md and src/graph-filter.cpp. Reuse the current graph apply, monitor and preset systems; inspect src/framework/dsp/modulation.hpp and modulation_matrix.hpp. Determine whether the change is a graph replacement, scalar ramp or external signal, with units and timing explicit.
2. Keep real-time callback bounded: no UI, blocking locks, allocation-heavy graph parsing, filesystem/network work or arbitrary proc dispatch in the audio callback. Prepare and validate candidate graph off the audio path; preserve previous active graph on failure. Respect existing sample-rate conversion, transition and crossfade ownership.
3. For native actions, use existing graph filter mqr_source_actions_v1 / mqr_source_action_v1 provider and persistent preset identity. Recheck capability and validation, report acceptance separately from audible transition completion. Do not depend on Timeline or Aftermarket at runtime. Keep local DSP distinct from LLL Sound neural effects.
4. Verify ramps in sample/dB/amplitude units as applicable, boundary values, graph replacement recovery, channel/sample-rate continuity and bounded real-time work. Extend tests/verify-graph-modulation.cpp, tests/verify-graph-obs.cpp and tests/verify-presets.cpp. Run actual native producer/consumer qualification via tests/verify-source-action-interop.sh MODULE DATA per docs/effect-graph.md. A compiled preset or accepted action is not evidence of clickless output.
5. Measure audio output across transition and actual OBS filter invocation, including missing/disabled provider, stale action and recovery. For multi-axis snapshot morphs, explicitly define parameter interpolation and discrete/topology transitions rather than silently treating every property as continuous.

Done: validated graph/preset changes reach the real audio path without unsafe real-time work, with transition behavior and failure recovery measured.

For provenance and designed behavioral cases see SOURCES.md and EVALS.md.
