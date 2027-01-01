# Effect graph runtime (schema 1)

The headless PreparedGraph in src/framework/dsp/effect_graph.hpp compiles a single-input, single-output directed acyclic graph of existing deterministic DSP engines. GraphRuntime is a single-threaded owner for offline tests/consumers; the OBS adapter prepares a candidate on its control path and publishes it through a bounded ownership handoff. Control-side updates are serialized; audio adopts the latest prepared graph at the packet boundary without taking that mutex. Invalid candidates retain the accepted graph for the current format. Retired engines are reclaimed off the callback.

## Property refresh lifecycle

Graph structural/status changes, Builder Apply and structural preset
recall enqueue property refresh requests after releasing the control
mutex. Convolution, Faust and Csound use the same notification worker
(`src/framework/obs/deferred_properties.cpp`). The queue holds at most
256 pending weak source references and coalesces duplicate pending
requests. The worker checks that sources still exist and are not removed
before calling OBS property notification. A full queue or unavailable
worker can drop a request. The worker starts and stops with the module;
notifications do not run on the audio callback or synchronously rebuild
properties inside a source update. Neural Audio uses frontend-owned
modified callbacks instead; see [Neural Audio](neural-audio.md).

## Contract

The JSON root has schema (integer 1), nodes (array), optional controls and routes (arrays) and output (integer node index, or -1 for an empty pass-through graph). Each node has effect (ID), inputs (array of edge objects), and optional params (object of numeric key/value pairs). Faust and Csound nodes require an explicit boolean `trusted: true` field; it defaults to false, and setting it to true on other node types is rejected. Trusted scripts must be absolute `.dsp` or `.csd` paths to regular files no larger than 256 KiB. Untrusted nodes, invalid paths, non-regular files, and oversized files are rejected before compilation. CLAP nodes may instead carry a lowercase hex-encoded clap_state string (at most 24 KiB decoded per node, still subject to the 64 KiB total graph JSON limit). Native state and nonempty params are mutually exclusive. Each input has source (index, -1 for original audio) and weight (finite [-4,4], signed, not normalized). The input array represents a weighted sum. Nodes may be in any order; the compiler topologically sorts reachable nodes. All nodes must contribute to output. Cycles, unsupported IDs, unknown/out-of-range parameters, duplicate JSON keys, wrong field types and unknown structural fields are rejected. Limits: 64 KiB JSON, 16 nodes, 32 total edges, 8 inputs and 24 parameter keys per native node (259 for external LADSPA/CLAP nodes, with at most 256 writable CLAP parameters), 8 channels, 8–192 kHz. Empty graph is unprocessed audio.

Supported effect IDs: gain (gain_db in [-24,24], default 0), and all non-bypass native IDs in the [effect registry](effect-library.md). The fourteen families are Microphone, Filter, Dynamics, Dynamic EQ, Transient, Stereo, Multiband, Color, Time, Space, Spectral, Formant, Pedals and Amplifier. Numeric mode values are unchanged from existing OBS filters. Native base parameters share parameter_schema.hpp with OBS property/settings adapters and hyperdsp-effects JSON export. Values must lie in declared ranges; steps are advisory UI increments. Discrete choices (oversampling, filter alignment and stages, phaser stages, vowels) are validated exactly. Moving delay modes use mode-specific center ranges/defaults (chorus 15 ms, flanger 2 ms, vibrato 8 ms). Mode-irrelevant parameters are accepted but do not affect that mode. Graph-level macro modulation supports [cross-source peak control](sidechain.md), not a sample-aligned sidechain audio input on a node. No inference or arbitrary feedback. Existing separate filters retain their modulation controls.

LADSPA nodes use the exact local catalog ID (ladspa:<absolute path><tab><descriptor label>). The OBS adapter passes the scanned catalog identities to preparation; headless callers must explicitly supply the allowed IDs. An absent ID, missing library, incompatible layout, or invalid live parameter rejects the candidate without replacing the current graph. Ports use numeric port_N keys (0 or 1 for toggles, integral values for integer hints), and mix/input_db/output_db use the shared mixer. Default controls are resolved from live descriptor hints at the actual rate. Scanning is explicit and the catalog is not a security boundary: selected native libraries execute inside OBS. No automatic download or installation. Catalog identities are local, not portable.

On Linux, CLAP graph nodes use `clap:<absolute library path><tab><descriptor ID>`. The separate scanned CLAP catalog controls admission. Each node requires one matching input/output bus with the exact OBS channel count (1–8), accepts plain `param_N` values for live writable parameter IDs, and exposes continuous automatable parameters to graph macros. Reported latency is bounded to 16,384 samples per node and used for branch alignment. Initial values and macro changes arrive as block-boundary events; direct base edits rebuild the graph via Apply. The shared lifecycle worker owns initialization, activation, callbacks and retirement; native plugin processing runs on the audio owner with preallocated buffers. Restart or processing failure silences that node and appears in graph status; explicit Apply can reinitialize it. Draft Preview and A/B Audition support these effects with a fresh catalog-approved instance, independent of the live graph. Native state restores before activation, followed by layout/latency checks. A state change requires graph preparation; invalid replacement keeps the accepted graph. Exposed macro bindings remain available and override the captured base value during processing. Older builds reject the optional clap_state field. No GUI, MIDI, dynamic ports or crash sandbox yet. See [CLAP qualification](clap-qualification.md).

### Musical delay nodes

Echo (native:hyperdsp_time_filter:1) and Ping-pong (native:hyperdsp_time_filter:2)
accept an optional discrete numeric parameter tempo_division: 0 manual
(default), 1 quarter, 2 eighth, 3 sixteenth, 4 dotted eighth, 5 quarter
triplet, 6 half. The Effect Builder shows named options under Delay timing.
Fractional, out-of-range and mode-incompatible values reject the entire
candidate. Choice values cannot be macro targets. delay_ms remains the
fallback (including any macro mapped to that parameter). Stale or absent
Timeline BPM, or a calculated duration exceeding the two-second capacity,
uses that fallback. Other node types remain unchanged.

Prepared graphs retain a bounded list of synchronized engines. The OBS
adapter holds a control-side lease on the existing shared Timeline polling
worker for each opted-in graph state, including a previous graph during
structural crossfade. The audio path reads one cached BPM per host block
and sends the same value to both crossfading graphs; tempo changes retarget
existing 10 ms dual-head crossfades by default without reallocating or rebuilding nodes.
Graph-state leases are reclaimed off the callback, including the bounded
retired handoff packet. No extra worker per node. Creative echo duration
is not fixed algorithmic latency and does not change branch alignment.
Isolated Preview and Audition intentionally use manual fallback, labeled
in the UI. No hardware phase-lock guarantee. Echo/Ping-pong also accept discrete retime_mode (0 automatic, 1 tape-style glide, 2 crossfade taps). See [delay changes](time-effects.md#delay-changes-glide-or-crossfade) for artifacts and transition semantics.

## Exposed controls

The optional controls array adds up to eight normalized author-defined macros with at most 32 bindings total (16 per control). Each object has id (1–32 ASCII letters, digits or underscores, unique), name (1–80 bytes), default (finite number in [0,1]), and bindings (nonempty array). Each binding has node (node index), parameter (exact parameter key), low and high (finite endpoints; either direction). Every target is unique across the entire graph. Endpoints must both validate against the actual node parameter schema at preparation time; choice parameters such as oversampling, filter alignment/stages and vowel selections are excluded. LADSPA integer/toggle ports are excluded, and continuous port bounds are checked against the live descriptor at the actual sample rate. Some native numeric controls, e.g. bit depth and freeze hold, are interpreted discretely by their engines. A mapping overrides its target's base value with lerp(low, high, macro value). Hidden or mode-irrelevant parameters may not change audio.

PreparedGraph resolves initial defaults and optional overrides before engine reset, then stores bounded mappings to the existing prepared engines. set_controls validates every incoming value before applying any; unknown IDs, non-finite or out-of-range values reject the update. It accepts partial updates. The OBS adapter uses graph_control_<id> settings with defaults from the graph, and regenerates native properties after a valid graph replacement. With unchanged graph JSON and audio format it publishes a validated fixed-size control snapshot; audio adopts it at the next block boundary, optionally transitioning as described below, preserving DSP state and delay buffers without locking or recreating engines. Native continuous settings use existing smoothing, gain ramps 10 ms, microphone parameter updates use their existing behavior, and live continuous LADSPA input ports ramp over 10 ms at a fixed 16-sample control cadence; not a glitch-free real-time guarantee. Graph routes use a fixed 64-sample control quantum, not per-sample parameter writes. OBS control changes while the draft JSON is invalid may be rejected; last accepted graph remains active and is recoverable after an OBS source save. Stable control IDs preserve OBS values across graph replacement, including if a previously removed ID is reused; authors should not reuse an ID for unrelated semantics. Fresh graph definitions use their own defaults when no user value exists.

### Live A/B control transitions

In HyperDSP Graph's native filter properties, set **Control transition
(ms)** to 0–10000 (default 0). Changes to the exposed macro targets on the
same accepted graph interpolate together over that many processed audio
milliseconds. The prepared graph updates its normalized base vector on a
bounded 64-sample control quantum (or the exact final sample boundary).
Reactive offsets are added and clamped independently using the existing
modulation quantum. Existing per-engine smoothing still applies, so
audible settling may take longer than the macro duration. Repeated
identical snapshots do not restart the transition; a different target
retargets from the last applied vector. The latest-wins handoff and
audio-owned engine/history remain intact. No new audio buffers or graph
preparation are required in the callback.

**Capture A/B** stores the accepted graph JSON and complete target vector
with the individual OBS filter. **Recall A/B** validates the stored
definition and values before publishing anything; same-graph recall
uses the control transition, structural recall uses graph crossfade.
Slots persist through OBS source save/recreation and graph replacement.
**Clear A/B** removes the corresponding saved slot. Slots are separate
from the Builder's portable graph presets and cannot bypass the local
external plugin admission rules. They store neither in-flight transition progress
nor audio history. Capture records accepted targets, not partially
ramped values; invalid drafts cannot be captured.

### Native action integration

The Graph filter advertises stable `recall_a` and `recall_b` actions via
`mqr_source_actions_v1` / `mqr_source_action_v1` (the same local OBS
procedure contract used by Retro Speech). Capture and Clear remain
explicit property buttons. Recall uses the same validated transaction
and transition settings as the buttons; a missing/corrupt slot,
disabled/removed filter, incompatible latency or busy structural fade
rejects the request. The procedure is for control/UI threads, never
the audio callback. Acceptance means the target was accepted for
processing, not that the fade has completed.

With compatible Timeline and Aftermarket builds, attached filters are
discovered through their public parent source. Timeline Native Source
Action cues and Macro Strip bindings persist parent UUID + filter UUID
and current action identity; Aftermarket Command Center uses a transient
parent/filter reference. Both reject detached or moved filters. In
Command Center, search for the parent/filter path and Recall preset A
or Recall preset B. In Timeline, choose the corresponding Native
Source Action. No plugin dependency is required to use the native
HyperDSP buttons independently.

The optional Linux `tests/verify-source-action-interop.sh MODULE DATA`
compiles the actual sibling Timeline and Aftermarket action consumers
against libobs and Qt, loads the specified HyperDSP module, and checks
real captured audio, source rename, detachment, and serialized source
recreation. Ordinary HyperDSP builds do not require those repositories.

### State-preserving parameter patches

A compatible base-parameter change no longer creates a fresh graph instance.
The control owner parses both accepted and proposed schema-1 graphs and checks
the same output, node count/order/effect IDs, ordered weighted inputs, complete
control definitions/bindings, and modulation routes. Audio rate, channels and
fixed output budget must match. Changes to shared native numeric schemas
(or Gain dB), LADSPA continuous input-control ports, and LADSPA wet/dry and
input/output gain are eligible. LADSPA ranges come from the immutable port
metadata of the accepted instance, not from the catalog or a new instance.
Removed explicit values restore the relevant native/port default; numeric
ranges, key counts and short-delay center bounds are validated. Structural
choices (oversampling, stages, alignment, crossovers, tempo division, retime
mode and vowel choices), routing, LADSPA integer/toggle ports and LV2/CLAP
parameter edits still require the prepared replacement path. Existing state
snapshots and effect identity must be unchanged. A bound parameter's macro
mapping continues to override its base setting.

The control side copies a fixed-size typed parameter target containing all
16 possible nodes and per-node revisions; a single graph revision scopes it
to the accepted instance. The latest complete target travels in the existing
RealtimeHandoff packet alongside manual macro values. Superseded packets
cannot lose a change to another node or be overwritten by a macro update.
Audio applies only changed node settings through the existing set methods,
with the running effective macro values; future control quanta use the
updated base settings. No callback JSON parsing, allocation, engine
instantiation, locks or producer re-subscription. Existing ramps, graph
modulation phase, delay lines, filters, reverb and spectral history are not
reinitialized by an admitted patch. Individual DSP parameters retain their
normal semantics (e.g. freeze hold or delay retiming); no universal
click-free guarantee. Accepted metadata/recovery and monitor freshness are
updated independently from audio adoption.

Native graph JSON settings updates and the existing
`hyperdsp_graph_apply_v1` transaction prefer this path for compatible edits.
Validate-only never publishes. Incompatible explicit edits follow normal
graph preparation and crossfade admission. Patches during a pending
structural fade are rejected; macro-only updates retain their existing
semantics. Preset recall with a different graph definition continues to
use the existing replacement/crossfade path.

`hyperdsp_graph_patch_v1(in string expected_graph, in string graph, out bool ok,
out string status)` is a stricter in-process procedure for opt-in live editing.
It rejects missing/disabled/removed targets, rejected native property drafts,
stale expected accepted JSON, incompatible or invalid edits, or format/budget
changes; it never falls back to graph replacement. Identical expected/proposed
text checks readiness without publishing. Success means accepted for a future
callback, not proof of audible completion. The new definition is written to
the ordinary OBS graph settings, so subsequent source saves and recovery
retain it. No graph schema change.

Core regression preserves an impulse and its second echo across coalesced
patches, compares reverb and spectral history with uninterrupted twins,
and checks mapped filter output against an uninterrupted LFO reference.
Actual libobs regression uses the production patch procedure between
packets and rejects stale/topology-changing requests. See
[parameter-patch stress profiling](realtime-profiling.md#state-preserving-parameter-patches-2026-12-01)
and [Effect Builder](effect-builder.md#live-parameters).

### Structural graph crossfade and fixed output latency

Set **Graph crossfade (ms)** to 0–10000 (default 0) to overlap a prepared
replacement graph and the previous active graph. Both process the same
input; a bounded preallocated scratch buffer holds the previous output.
A linear amplitude crossfade preserves unity for identical aligned
outputs. The previous graph remains audible while the new graph fills
its known output latency, then the fade advances on the sample clock.
When complete, old graph processing stops and the existing non-audio
polling worker reclaims its leased engine state. Native controls may
still change on the new graph during a fade. A second structural fade
while one is pending is rejected, not silently truncated; wait for it
to finish or explicitly set crossfade to zero for immediate replacement.
A source that has not processed audio yet adopts its first graph directly.

By default the two paths must have equal **known** output latency. To transition
between graphs with different known native latencies, set **Fixed output
latency (samples, 0 = native)** before performing (0–16384). Every
admitted graph receives output padding so its declared fixed sample
delay equals this budget, including an empty graph. E.g. 1024 samples
at 48 kHz is about 21.3 ms; zero-latency gain and 1024-sample Spectral
can transition without inserting or removing delay during the fade.
A graph exceeding the budget, or containing unknown-latency LADSPA,
is rejected. Without a budget, unequal known latencies require the explicit elastic option below; unknown latencies are always rejected. Changes to the configured budget or audio
format explicitly reset the graph and change its delay, without
crossfade. No OBS-wide timestamp compensation, creative delay or
frequency-dependent phase compensation is implied.

Crossfade can temporarily cost up to the processing of both admitted
graphs. Known latency warmup is not complete reverb, dynamics or
spectral history warmup. No hard CPU/deadline guarantee, arbitrary
third-party latency inference, or click-free guarantee for all content.
The default zero durations and zero budget preserve existing behavior.

#### Experimental native-latency transitions

In Graph Properties → **Advanced · Graph JSON & transitions**, enable
**Elastic native-latency transitions (experimental)** with a nonzero
**Graph crossfade (ms)** and **Fixed output latency** set to zero.
Both native output latencies must be known and no greater than 16384
samples. Equal-latency transitions and the fixed-budget mode still use
the existing path; the new option defaults off.

The transition warms both paths while playing the old graph, including
history for the largest needed delay. For an increase, it adjusts the
old path to the new latency, then crossfades aligned paths; for a decrease,
it crossfades with the new path temporarily padded, stops processing the
old graph, then drains the extra delay. Histories use preallocated integer
taps and one channel-linked splice decision; quiet-to-quiet or
slope/phase-compatible taps can move by a large step. A short remainder
may use a fractional slew capped at 0.002 samples/sample (~3.5 cents).
If no safe match is available, a bounded final splice completes the
adjustment within one second of audio samples. Warmup and the configured
crossfade are additional; for paused sources progress resumes with audio.
The deadline splice is reported in Graph status and can be perceptible.

This is a latency **alignment** mechanism, not a promise of perfect phase
for different effects, arbitrary noise, or polyphonic content. In
particular, changing latency necessarily repeats or skips some source
history; crossfade cannot guarantee invisible timing changes for every
signal. It does not change OBS timestamps or compensate video/other
sources. For critical A/V sync or sustained material where any timing
artifact is unacceptable, use the existing fixed budget.

No extra delay remains at steady state, and the transition processor
stops running. Memory is prepared off the audio callback; the existing
handoff and deferred graph release retain previous graph ownership until
safe reclamation. A pending second structural recall or parameter patch
is rejected as before; explicit crossfade zero remains the immediate
replacement escape hatch. Monitor capture is suppressed during elastic
handoff because the target graph's individual readings do not yet
describe the audible mixed output. Graph status continues to report the
accepted target latency, with `crossfade_pending` indicating that the
audio may still be at an intermediate delay.

The existing `graph-core` and `graph-obs` tests exercise this path, including
sample-exact alignment, phase-compatible sustained tones, antiphase channels,
deadline reporting and native OBS admission. On Linux, the standalone
allocation/free probe (not linked into OBS) is reproducible with:

```sh
c++ -std=c++20 -O2 -I src tests/verify-elastic-realtime.cpp -o /tmp/verify-elastic-realtime
/tmp/verify-elastic-realtime
```

For an optional local speech fixture, use a short 48 kHz mono float32
PCM file (4.2–30 seconds). This example synthesizes original test text:

```sh
espeak-ng -s 145 -w /tmp/elastic-speech.wav "The graph is ready. We can switch between the two audio paths, then return to normal latency. The microphone stays active during the transition."
ffmpeg -hide_banner -loglevel error -y -i /tmp/elastic-speech.wav -ar 48000 -ac 1 -f f32le /tmp/elastic-speech.f32
c++ -std=c++20 -O2 -I src tests/verify-elastic-speech.cpp -o /tmp/verify-elastic-speech
/tmp/verify-elastic-speech /tmp/elastic-speech.f32
```



The [bundled presets](presets.md), including Parallel Color and Vowel Space, are installed under `data/graphs/`. Load them in the Effect Builder's Presets tab or use their plain graph JSON directly. They do not resolve portable external-package identities.

## Reactive graph routes

Optional top-level routes array (at most four): each object requires control (an exposed control ID), source (integer 1–11), and amount (finite [-1,1]). Optional shape (0 sine,1 triangle,2 square,3 saw,4 custom formula), formula (string up to 256 bytes; required and valid for an active custom LFO), rate (.05–20 Hz), attack (1–200 ms), release (10–2000 ms), sensitivity (-24 to +24 dB), channel and category. Defaults are shape 0, rate 1, attack 10, release 100, sensitivity 0. Source IDs: 1 LFO, 2 input envelope, 3 bass, 4 mid, 5 treble, 6 Sound category confidence, 7 Sight motion, 8 hand X, 9 hand Y, 10 pinch closeness, 11 sidechain audio peak. External routes require a channel ID; Sound also requires an exact category label. Sidechain channel IDs are OBS source UUIDs. See [sidechain guide](sidechain.md) and [custom formula LFOs](formula-modulation.md). Existing schema-1 files remain supported; older builds reject graphs using the new formula field. Example:

```json
"routes": [{"control":"color","source":1,"amount":0.25,"rate":0.5}]
```

The graph reads the original unprocessed input for linked audio detectors and advances the shared modulation matrix once per sample. It averages each destination's summed contribution over a persistent 64-sample quantum, adds it to the manual base value and clamps to [0,1]. Mapped parameters then update in place using their engines' existing smoothing. This has control-rate (not audio-rate) precision, introduces one quantum of control response delay, and may increase CPU usage. A fixed quantum is independent of input block boundaries for deterministic native engines. External plugins can still have block-sensitive behavior. Sight/Sound snapshots are obtained from the existing worker subscriptions, never by invoking producer procedures in the callback; unavailable/stale values fall back toward the manual base. External snapshots enter at host callback boundaries. Source 11 consumes a directly published linked peak from another audio input, not PCM or sample-aligned sidechain audio; the stale window is 150 ms. Its attack/release fields select linear peak-ramp durations, while Sound/Sight retain their fixed 10 ms ramps. Valid graph replacement swaps the associated subscriptions; failed preparation retains previous subscriptions and graph. Author routes in JSON or in the [Effect Builder Modulation tab](effect-builder.md#modulation-tab). No feedback or node-output detector routing.

Core regression verifies a 2 Hz LFO across two gain stages, zero partition error between 777-sample blocks and single samples, input envelope, external snapshots, and rejection of invalid route definitions. Actual libobs contract-fixture tests give Sound confidence .5 RMS .0710484 and Sight hand X .75 RMS .141756, both falling back to .0178462 on unavailable signals. This is real OBS procedure and audio integration, not a live inference or CPU qualification.

## Accepted graph status

The additive control-path procedure `hyperdsp_graph_status_v1` returns
available, has_graph, saved_differs, enabled, format_matches, audio_adopted,
crossfade_pending, latency_known, sample_rate, latency_samples,
accepted_graph and last_error. A failed try-lock returns available=false.
Saved divergence compares the stored graph text and latency budget against
the accepted state, not macro overrides. Structural adoption uses the
existing audio revision; this is not a fresh signal or parameter-completion
test. The native filter Properties description retains accepted latency
in samples and milliseconds even when a filter error is present.
No audio callback changes or global synchronization adjustments.

## Persistent recovery

The OBS source save callback writes a per-filter graph_last_good object with schema 1, the accepted graph JSON, and all accepted manual macro values. A separate graph_last_good_latency_samples setting records the accepted fixed output budget without changing the backward-compatible record schema. The editable graph_json and draft settings are not overwritten by this save. On a fresh filter creation, HyperDSP first attempts the draft and only then attempts the recovery record if the draft fails. The backup is validated through the same graph compiler, local LADSPA catalog admission and control validation, and has no authority to bypass those checks. Malformed/missing records or missing external dependencies can prevent recovery; in that case the filter remains dry and the record is retained. Successful empty graphs intentionally replace the recovery record on the next save. Old scenes without a recovery record continue to work if their draft is valid.

The Restore working graph button explicitly replaces the draft, latency budget and corresponding macro settings with the current accepted graph and base values. This discards the rejected draft only on user action and ordinarily does not recreate the running graph. No global recovery file, hidden cross-filter sharing, forced autosave, or persistence of DSP history. Recovery reflects the last OBS source save, not unsaved edits at the moment of a crash. Graph recreation resets DSP state; no crossfade. The restored graph may be active while draft controls still display rejected values until the user restores or corrects the draft.

Verified using actual obs_save_source, JSON serialization/deserialization, destruction and recreation of the filter and real captured audio. A bad draft restored the previous RMS 0.141757 rather than dry 0.282843, an invalid macro restored its accepted value, valid edits superseded the backup, an intentional empty graph recovered as bypass, and a malformed recovery record remained unavailable and preserved. Actual OBS property button callback restored accepted JSON and macro values with unchanged audio. Full desktop scene-file restart and rendered UI interaction are not yet qualified.

## Latency and lifetime

A node's input latency is the maximum cumulative fixed processing latency of its predecessors. Each faster input edge receives a prepared exact integer-sample ring, with zero-initialized history per channel. No fractional interpolation is performed on fixed branch latency. The separately configured fixed output padding still uses the shared fractional-delay primitive. The node then adds its own declared algorithmic latency: Color 0 or 24 samples depending on mode/oversampling, Spectral 1024 samples, gain 0. This aligns known fixed native latency, not creative delay, filter phase/group delay or OBS-wide timestamps. LADSPA has no universal latency reporting contract; any graph containing LADSPA reports additional latency as unknown and does not compensate it. Graph processing does not guarantee block partition invariance for arbitrary external plugins. Buffers are prepared once; scratch chunk size is 256. Mixing is channel-major over the active span, with a direct sanitized copy for a single unity-weight undelayed input. Processing handles arbitrary host block size by chunking; no allocation or host calls in the core processing loop. The OBS wrapper publishes validated graphs, fixed-size native parameter targets and macro snapshots through the bounded real-time handoff. Audio owns mutable graph state, adopts pending changes at packet boundaries, and does not take a processing mutex; same-graph macro edits preserve node and delay history. Properties, recovery saves and builder transactions use accepted control-side metadata without locking audio. Valid structural replacement starts new state; the optional latency-aligned crossfade described above retains the previous path until completion. There is no CPU-budget or glitch-free guarantee. No global delay reporting or compensation. Invalid edits preserve the last accepted graph in memory and OBS source saves persist an independent versioned recovery record (including accepted changes pending the next audio block). If the draft fails to prepare on creation, the record is revalidated and restored when possible; otherwise audio bypasses. A mismatched audio format bypasses until reconfigured. Native OBS properties expose a JSON editor and status. The optional [Effect Builder dock](effect-builder.md) provides visual draft editing and isolated preview.

## Verification

The checks below cover graph processing and the libobs adapter. For frontend, draft preview and audition tests, see the [Effect Builder guide](effect-builder.md).

Core test measures two serial processors and parallel cancellation (max error 8.9407e-8); non-topologically ordered Color (24 samples) + Spectral (1024) branch is aligned with direct input at sample 1048. Also covers rejection of invalid topology, weights, unsupported effect IDs, unknown/NaN parameters, invalid oversampling and oversized graphs; verifies partition invariance for 777-sample blocks vs per-sample processing, stereo preservation and rollback. Exact branch-alignment tests use variable blocks, mono/stereo/7.1, NaN/infinity sanitization and adjacent opposite full-range finite samples (the previous fractional interpolation overflowed even with a zero fractional part). Actual libobs test loads production HyperDSP Graph: two -6 dB gain nodes yield RMS 0.0710469 from 0.282843 dry; parallel direct-minus-transparent spectral yields RMS about 2.9e-8; invalid cycle and parameter edits retain the cancellation, as do malformed node and duplicate JSON keys; empty graph restores dry. Shared library test compares actual registered OBS float property bounds, steps, defaults and labels to the schema; CLI test checks supported flags and metadata. These checks do not cover installed OBS GUI behavior, actual user scenes or physical listening. Separate [callback and mixer benchmarks](realtime-profiling.md) cover selected graphs and concurrent settings changes.

Historical verification of the expansion from 10 to 38 native modes: all 28 additional modes processed finite nonzero audio with exact partition agreement in the test (777-sample blocks versus individual samples). Neutral EQ defaults are identity; ping-pong and reverb intentionally produce cross-channel energy. Other modes preserve a silent channel. The actual OBS mixed chain (Butterworth low-pass, linked limiter, echo) yielded RMS approximately 0.0707104 / 0.0282842 for stereo input amplitude 0.4 / 0.16, consistent with the linked -20 dB sample-peak ceiling. Float parameter parity was verified across the eight families at that milestone. See the [effect library contract](effect-library.md) for the current inventory and parity tests. Graph resource usage is bounded by node count and per-engine storage. Selected graph workloads have been [CPU-profiled](realtime-profiling.md), but maximum graph memory and end-to-end deadlines are not qualified; a maximum-length delay graph at high sample rate/channel count can be memory-intensive.

LADSPA verification: real SDK amp.so mono/stereo descriptors, combined native gain and spectral branches, cancellation max error 1.19209e-7, unknown/unscanned ID, invalid port/value and incompatible layout rejection. Actual libobs graph capture of amplifier at 0.5 followed by -6 dB gain yields stereo RMS 0.0708786 / 0.0283514; unscanned ID and invalid port edits retain 0.0708786 RMS. Standalone LADSPA and graph share LadspaEngine; external signal subscription stays in standalone OBS adapter. Graph modulation is supported via exposed controls.

Exposed-control verification: gain + hard clip macro produces sample 0.796214 at full intensity from 0.2 input; changing a delay graph output-gain macro after an impulse enters preserves that impulse at sample 4800 with amplitude 0.501187. Invalid ranges, IDs, duplicate targets, choices, out-of-range values and wrong node indices are rejected. Real SDK LADSPA port + native gain macro reaches unity and rejects a negative port endpoint. Actual OBS two-gain slider produces RMS 0.0710469 at default, 0.282843 at maximum, 0.0178462 at minimum and retains the minimum for invalid value 2. Both example definitions are loaded through real OBS and expose controls/process finite audio. Later Qt tests exercise rendered macro editing and Apply; [callback benchmarks](realtime-profiling.md) cover concurrent edits. Audio-rate automation and physical-device glitch qualification remain outstanding.

Multiband node native:hyperdsp_multiband_filter:1 uses phase-matched three-band compression. Crossover parameters low_hz and high_hz are base-only, not macro targets; dynamics and mix/trim parameters can be mapped. The reported fixed latency is zero, not zero phase: an external parallel dry branch is not phase-matched by the graph latency aligner. Use the node’s internal wet/dry for parallel compression.

Stereo node native:hyperdsp_stereo_filter:1 requires a two-channel graph. Width, mid/side gains, balance and mix/trim are continuous macro targets. No fixed latency. The standalone filter provides a separate output diagnostic procedure; graph Monitor now has paired stereo vectorscope and short-window stereo diagnostics; waveform/spectrum remain channel 1.

Transient node native:hyperdsp_transient_filter:1 uses linked-channel envelope contrast and supports attack_db, sustain_db, attack_ms, sustain_ms, input_db, mix and output_db as macro targets. Zero fixed sample-buffer latency; nonlinear/time-varying preview uses the test tone rather than a transfer curve.

Three-band transient node native:hyperdsp_transient_filter:2 uses the shared phase-matched three-band bank with independent low/mid/high attack and sustain gains. The 11 continuous contour and mix/trim controls are macro targets; low_hz and high_hz are base-only. Fixed latency is zero but frequency-dependent crossover phase remains, even at wet=0. Use internal wet/dry rather than a separate unaligned dry branch.

Dynamic EQ node native:hyperdsp_dynamic_eq_filter:1 provides frequency-selective linked peak dynamics. All eleven numeric parameters can be bound to macros. This is time-varying processing; Preview uses test-tone analysis instead of a static impulse response. No fixed sample-buffer latency.

### Authored music intent modulation

Eight additional route sources (13–20, preserving existing IDs) expose
Timeline's Synapse music-intent observation: beat, accent, vocal phrase,
lyric emphasis, chorus, breakdown, transition fill and silence tension.
They require no channel selection. Use an exposed graph macro as the
destination and set a signed amount plus attack/release. Native filter
routes and Effect Builder expose the same sources. The shared control
worker reads a single producer frame per musical polling interval (20 ms
nominal); other providers keep their 100 ms cadence. The callback reads
packed atomic levels with the original producer timestamp, rejecting
snapshots aged 100 ms or more (millisecond precision). Slow providers can
delay polling, so expiry falls back to zero rather than extending freshness.
Existing sample-rate ramps smooth transitions back to the saved base.
No model inference, provider calls, or new allocations in the audio path.
The route-source JSON integer bound is extended independently of node IDs.

Verification: real Timeline/HyperDSP isolated OBS probe 11/11 checks
(48 kHz synthetic tone through an actual gain graph, paused RMS .071047,
chorus .278420, breakdown .140667; stale/paused/cleared .071047, heartbeat
recovery .263907). The graph JSON and base remain unchanged by modulation.
Focused graph-modulation, modulation-matrix, external-sharing and
effect-builder CTests 4/4. Native property choices and builder source IDs
verified; no real song or physical latency qualification. No live install.

```sh
tests/verify-music-intent.sh /path/to/hyperdsp.so /path/to/timeline.so /path/to/timeline/data /path/to/hyperdsp/data
```

### Rack bypass

The optional root field `bypass_racks` is an array of sorted, nonempty
arrays of node indices (at most 31 groups). Member sets must be disjoint
or strictly nested; duplicates and partial overlaps are rejected. Each
rack must have one upstream signal and one outgoing node, and all its
members must feed that node. LADSPA inside a bypassed rack is rejected
because latency is unknown. Prepare the original graph to validate
effects and determine latency, then replace the outermost bypassed
rack's output with a preallocated dry delay of the original rack
latency. Skip all its internal processing. A single incoming cable
keeps its weight; multiple entries from the same source use unity dry.
Surrounding graph compensation remains unchanged. Child bypass choices
are retained when a parent is bypassed. This is a structural Apply,
not a scalar patch; original native state and settings are retained in
JSON, not necessarily the running plugin's DSP history. Old readers
reject the optional field. See the [Builder](effect-builder.md#rack-audio-bypass).

### Per-node soft bypass, live external patching, and profiling

- **Per-node soft bypass:** Nodes accept an optional boolean `"bypass"` field
  (default `false`, omitted when false). Toggling it dispatches through the
  lock-free `prepare_parameter_patch` path with a ~10 ms wet/dry crossfade
  preserving dry pass-through, without rebuilding the graph. Distinct from
  compile-time/structural `bypass_racks`. A settled soft-bypassed engine
  keeps processing muted, so delay/reverb tails decay and detectors track
  the live input instead of freezing and replaying stale state on
  unbypass; soft bypass therefore does not save that node's CPU (rack
  bypass remains the structural skip).
- **Live CLAP and LV2 parameter patching:** Continuous/numeric parameters on
  CLAP and LV2 graph nodes can now be patched in place via
  `prepare_parameter_patch` alongside LADSPA nodes, keeping running instances,
  state, and latency intact.
- **Native OBS hotkeys:** `HyperDSP Graph` registers three source hotkeys
  (`hyperdsp_graph_recall_a`, `hyperdsp_graph_recall_b`,
  `hyperdsp_graph_toggle_ab`) persisted in OBS `save`/`load` and unregistered
  on `destroy`.
- **Per-node CPU profiling:** Demand-driven per-node `µs` timing is published
  via node telemetry and displayed for all non-bypassed nodes in the Effect
  Builder Monitor panel.

### Extended node support (`PreparedGraph`)

`PreparedGraph` now supports five additional engines in both `hyperdsp` and
`verify-graph`:

- **Vocoder** (`native:hyperdsp_vocoder_filter:1`): header-only, discrete
  `bands`/`carrier`/`pitch_mode` plus continuous `vocoder_parameters`, bound
  directly to `Vocoder::apply(VocoderConfig::prepare(...))`.
- **Retro Space** (`native:hyperdsp_retro_space_filter:1`): mono/stereo only,
  all 12 integer controls plus continuous sends/mix/trims, reports exact engine
  latency.
- **Convolution** (`native:hyperdsp_convolution_filter:1`): prepares a
  deterministic synthetic room IR from `decay_ms`, `predelay_ms`, and `damping`,
  with live-patched `mix`/`gain`.
- **Faust** (`faust:<path>`) and **Csound** (`csound:<path>`): read bounded
  `.dsp`/`.csd` files (≤ 256 KiB), bind controls for live parameter patching,
  and report Csound engine latency. Compiled in behind
  `HYPERDSP_FAUST_GRAPH`/`HYPERDSP_CSOUND_GRAPH`; actual execution loads
  `libfaust.so.2` and `libcsound64.so` dynamically at runtime via `dlopen`.

Control-rate coefficient decimation (16-sample quantum matching
`port_control_quantum = 16`) is active in `NativeFilter` and `Formant` during
ramps/modulation while preserving immediate discrete/rate updates. Per-callback
`obs_get_audio_info()` lookups have been removed in favor of cached packet
rate/channels across the standalone filters.
