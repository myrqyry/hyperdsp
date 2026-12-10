# CLAP discovery and isolated audio qualification

The isolated native CLAP qualification tools are independent of libobs. The initial Linux live graph backend uses the same pinned SDK. It uses unmodified upstream MIT-licensed CLAP 1.2.7 headers (see the vendored provenance). No plugin binaries are bundled.

## Tools

- `hyperdsp-clap-probe list FILE`: enumerate native CLAP factory descriptors, returning IDs, names and vendors.
- `hyperdsp-clap-probe inspect FILE ID`: instantiate a selected descriptor, read input/output bus channel counts and parameter IDs, flags, names, module paths and plain-value bounds/defaults.
- `hyperdsp-clap-probe check FILE ID [PARAM_ID VALUE]`: activate at 48 kHz for blocks of 256 frames and process 16,384 frames of deterministic multi-channel sine input through a single matching 1–8 channel input/output bus. An optional writable parameter value is delivered as a core CLAP event. Reports measured input/output/difference RMS and reported latency. Rejects invalid parameters, processing errors, non-finite or unwritten output and restart requests. This is an offline test, not a listening or real-time performance guarantee.

The qualification process uses its OS main thread for CLAP init, activation and callbacks, and designates that same thread as the symbolic audio thread only during start/process/stop. Main-thread callback requests are serviced between calls, with a bounded loop. The process continuously supplies varying audio; it does not implement GUI, MIDI or transport, state streams, dynamic ports, automatic restart or other optional host extensions. An individual plugin may need unsupported extensions.

`scan-clap.py` recursively scans flat .clap files (including nested Linux directories) under explicit paths or the standard OS roots plus CLAP_PATH, deduplicates canonical paths, and invokes list in a separate process per library with a five-second timeout. macOS bundles are explicitly reported as unsupported rather than treated as flat files. The schema-1 catalog has plugins (path, id, name, vendor) and failed (path, reason). Path plus ID identifies the installed descriptor; duplicate IDs in different libraries are not silently merged. With --inspect, each descriptor is instantiated in its own subprocess to identify matching effect layouts and mono/stereo instrument layouts with a supported note input, plus writable effect and instrument parameters. Ineligible descriptors retain an inspection error and are not exposed in the Effect Builder. Default output is plugin_config/hyperdsp/clap-catalog.json in the OBS config directory. Mixed scans publish successful descriptors, while infrastructure failures and all-failed scans preserve the last usable catalog. This is process isolation, not a security sandbox. Only scan trusted installed plugins. No auto-download, install, or activation in OBS.

## Verification and remaining boundary

The CMake tests `clap-probe` and `clap-discovery` compile a genuine CLAP test module, verify ABI lifecycle including host thread-check and main-thread callback, numerical stereo gain changes, invalid inputs, duplicate-path discovery, failure preservation and legitimate empty scans. The package inventory and extracted-tool checks include the probe, scanner and SDK license.

Local Mint verification discovered 212 descriptors across 37 libraries, with no list failures. The installed DISTRHO 3 Band EQ processed real PCM; a −6 dB master event approximately halved RMS. This is one qualified effect, not all 212 descriptors. Windows and macOS runtime verification are still pending.

## Linux live graph backend

Use Effect Builder → Effects → Scan CLAP. The catalog refreshes automatically on completion; Reload remains available. The scan runs off the UI thread. Inspected matching effects appear in the existing graph library, with exact channel compatibility and generated parameter controls. Direct edits require Apply; continuous automatable parameters can be bound to existing graph macros. The graph accepts only scanned local identities and rechecks the actual plugin descriptor, port layout and plain parameter bounds.

A single shared lifecycle service owns Linux symbolic main-thread calls, callback servicing and DSO init/deinit with canonical file identity deduplication. It sleeps when there are no active callbacks to service. The graph audio owner performs serialized start/process/stop semantics using preallocated output buffers and a bounded parameter event array. Start and stop may run on the lifecycle thread with the symbolic audio designation when processing is not concurrent. No host allocation, queue wait or mutex is introduced into the audio callback. Reported CLAP latency is included in graph alignment, bounded to 16,384 samples per node; no latency extension means zero reported samples. Unsupported restart or processing error atomically latches a silent node and reports the fault to graph status. Explicit Apply can reinitialize. This is not protection from an in-process plugin crash or hang.

The Linux CMake tests exercise real graph audio, shared library instances, macro events, invalid graph rejection, OBS filter capture and failure reporting/recovery. Effect Builder widget tests cover catalog selection, generated parameters and actual Apply. The installed DISTRHO 3 Band EQ also passed a real libobs test at −6 dB, left RMS 0.141421 and right 0.0565685. Local scan inspected 59 stereo and 43 mono descriptors out of 212; the remainder did not meet the current inspection/layout/parameter bounds or failed inspection. This is not a guarantee that all inspected effects will activate or meet real-time deadlines.

Preview and A/B Audition now use fresh instances of the same Linux CLAP backend, admitted through the same local catalog as the live graph. The tone preview reports measured RMS/peak, not an assumed linear frequency response. Audition renders the selected signal or PCM16 WAV, compensates reported graph latency and retains the shared digital safety ceiling. Failed processing or restart requests reject the render. The live graph and its macro state remain untouched. These are separate instances inside OBS, not a crash sandbox. The CMake CLAP graph fixture checks numerical gain parity, admission, fault rejection and instance independence; the actual Effect Builder widget fixture also renders CLAP before applying the draft.

## Sequenced instruments

The same Linux lifecycle service hosts fresh synth instances for the
sequencer and Song Composer. The inspected catalog marks instruments
separately from effects. The instrument adapter delivers bounded,
ordered CLAP-native or MIDI note events at the existing SongPlayer
sample boundaries and renders blocks up to 256 frames. It requires
zero reported latency, no audio inputs, a single mono/stereo output
bus and one compatible note input. Mono is duplicated before mixing.
Transport reset uses CLAP reset, clearing queued notes and held voices.
Playback failures stop the song; offline WAV export fails instead of
silently exporting a faulty render. Selection is persisted by path and
descriptor ID in schema 8, schema 9 for plain parameter overrides, or schema 10 for native instrument snapshots. See [song editor](song-composer.md#clap-instruments-linux).

The native stereo and mono MIDI fixture descriptors verify admission,
note-on/off, chords, reset, block partition invariance, serialization,
and MIDI/WAV rendering. Installed Nekobi and Kars also produced
nonzero PCM through the song engine. The shape-obs fixture also selected
and saved the installed Nekobi synth in the actual Qt editor, reloaded
it, played a generated shape pattern and captured 40,800 libobs audio
frames with nonzero energy. All 13 focused CLAP, composition, Builder,
Preview and Audition tests passed on Linux.

Remaining: Windows and macOS live lifecycle dispatch, macOS bundles,
live-instance GUI state capture and embedding, live-source patch editing, nonzero-latency synths, dynamic
ports/restart, per-plugin real-time qualification and graceful crash
isolation. The unified CLI still reports native/LADSPA effects; the CLAP catalog is available via the separate tools and in Effect Builder. No production module was installed by this qualification.

Instrument patch qualification: the stereo CLAP and mono MIDI fixtures verify a saved gain override at 25% amplitude, exact persistence and transport restart, rejection of unknown/out-of-range/stepped-invalid values. The Qt shape-obs fixture tests editing, draft Apply, Save, Reload and Cancel after reset; the installed Nekobi synth also passed with Volume set to 50 and 40,800 captured OBS audio frames. Eleven focused CLAP/Builder/composition tests passed; cross-platform and full-suite requalification remain pending.

Reusable named instrument presets are atomically saved as local UUID JSON files. They are scoped to the exact plugin identity, contain sparse numeric parameter overrides or bounded native state, and are copied into the dialog draft on load. Native-state capture uses a separate draft instance and CLAP state streams, not native factory preset discovery or a snapshot of the running song. The Qt shape-obs fixture verifies save, load, reopen and subsequent OBS playback.

Native instrument state: save and load use bounded streams on the lifecycle owner, with load before activation and save only on a separate, exclusively owned draft instance. State is hex encoded, at most 64 KiB per instrument; the song JSON reader is capped at 1 MiB. A native snapshot replaces numeric overrides, with schema 10 and preset schema 2 only when needed. Invalid state prevents preparation rather than silently falling back. The fixture checks state restoration audio equivalence, bad-state rejection and size limits. Native effect graph draft state is implemented; live native GUI capture remains future work.

Native-state verification on Linux: all eleven focused tests passed; the installed Nekobi synth also passed capture, named native preset save/load, song save/reload and playback of a shape-generated pattern, with 40,800 captured OBS audio frames. This is not a cross-platform or full-suite qualification.

External MIDI integration: the existing MIDI Instrument / Chip Lab source
now admits cataloged CLAP synths and reuses its worker, ALSA endpoint,
keyboard, source procedure and panic/audition actions. Raw MIDI-capable
plugins receive channel-voice events; native-note-only instruments accept
notes. The real ALSA fixture verified controller-driven gain, MIDI audio,
endpoint preservation during gain edits and missing-plugin recovery.
Installed Nekobi initially failed reset/panic silence; explicit held-note
releases and channel panic messages corrected it. The mono fixture
deliberately leaves notes held during reset to preserve that regression.
See [MIDI Instrument](midi-instrument.md#clap-synthesizers-linux).

Linux qualification: all 17 focused tests passed, including both live MIDI dialects, existing Chip Lab and keyboard, composition and effect graph paths. Installed Nekobi passed the ALSA/OBS test with note RMS 0.0745671, panic RMS 0, recovered RMS 0.0372835 and retained endpoint across gain change. Synthetic ALSA sender only; physical controller, full suite and other platforms remain unqualified.

Native effect-state snapshots reuse the instrument state streams in the
existing graph compiler and Effect Builder. State restores before
activation; changing only state requires a new prepared graph. Snapshot
and nonempty base parameter overrides are mutually exclusive. Macros
still override restored base values. Capture uses a separate draft
instance, not the running graph, and a 24 KiB decoded per-node limit
within the existing 64 KiB graph JSON limit. Preview, Audition, presets,
recovery and export use the same graph representation. Invalid state
fails closed and preserves the accepted graph. This snapshot operation alone does not imply GUI capture or factory preset discovery.

Effect-state qualification: all ten focused CLAP/Builder/native/LADSPA graph tests passed. The real OBS fixture verified quarter-gain restoration, a state-only replacement, and corrupt-state rejection without changing accepted audio. Installed DISTRHO 3 Band EQ (Master -6 dB) round-tripped 123 state bytes; 16,384 rendered frames had relative RMS difference 6.51e-8 versus numeric preparation. Native snapshots are not a live GUI-state capture or a full cross-platform qualification.

### Isolated native draft editor (Linux/X11)

The Qt frontend launches the packaged hyperdsp-clap-editor executable only
for an identity admitted by the local CLAP catalog. The helper has its own
QApplication main thread for library/instance lifetime, GUI creation,
parenting, visibility, callbacks, timers, POSIX descriptor polling and state
streams. It prefers X11 embedding in its own dialog and supports plugin
floating X11 windows. The host services parameter changes using a silent
worker with bounded buffers (48 kHz, up to 256 frames, zero/one input bus,
one output bus, up to eight channels). There is no audio device or live
OBS source connected. The worker stops and joins before state serialization
on the main thread; dynamic restart requests or processing failure block
capture rather than risking an inconsistent result.

The helper receives a private request with numeric parameters or a native
snapshot. Explicit Capture to draft returns a bounded lowercase hex state
file; Discard, failed/crashed process, missing or malformed result, stale
draft/selection or graph-size overflow leave the draft intact. Initial
state is restored before activation. The effect inspector limit is 24 KiB
per node / 64 KiB total graph, and the song patch limit is 64 KiB per track.
The existing Apply / Save / Play transaction is the only path into live DSP.
The helper is a process boundary, not an OS security sandbox: trust the
installed plugin. Qt/X11 is required (XWayland may work but is unqualified).
Not all CLAP GUIs, state formats or dynamic extensions are supported; host
resize drag, audible audition, automation gesture recording, factory preset
discovery, live-instance editing and other operating systems remain pending.

Native draft editor verification: 15 focused regressions passed after adding the silent processing worker. The opt-in Xvfb integration run passed all four cases (catalog, native editor, Builder and shape/song editor), with the actual helper capture returning fixture gain 0.75 and live settings unchanged until Apply/Save; Builder discard preserved the draft. Installed Nekobi and DISTRHO 3 Band EQ opened and round-tripped 133/122 state bytes respectively. Actual X11 mouse wheel interaction changed Nekobi volume 75 to 100 and captured the changed native state. Staged installation included the executable and resolved Qt dependencies. Full-suite, physical desktop and cross-platform qualification remain pending.

### Portable main-thread ownership checkpoint

The shared headless CLAP engine also supports an explicit main-owner mode
for standalone embedding and qualification. Bind it once on the program
main thread before preparing any plugin; lifecycle jobs from other threads
are queued and the owner services them through pump(). Calls by the owner
execute directly, and re-binding/pumping from another thread is refused.
On macOS the binding additionally checks pthread_main_np(). On Windows the
embedding caller is responsible for binding on its application main thread.
Audio-thread identity uses a lock-free atomic native thread identifier
(GetCurrentThreadId on Windows, pthread_self on POSIX); the process path
never waits on the lifecycle queue. The Linux OBS module retains its
existing dedicated service worker.

Standalone graph and song qualification targets now compile the main-owner
mode on Windows/macOS. The cross-platform test inventory requires the
main-owner lifecycle test, graph state and preview/audition, and mono/stereo
instrument composition tests. The new test uses the actual dynamically
loaded fixture's independent lifecycle-thread record and callback/deinit
counters; it queues preparation, snapshot and destruction from workers and
verifies the main thread services them. The same owner mode was compiled
and exercised locally on Linux with the complete graph and song fixtures
and installed DISTRHO 3 Band EQ (native-state relative PCM error 6.51e-8)
and Nekobi (rendered RMS 0.0164532). This does not prove native Windows or
macOS compilation or playback.

**Production gating:** non-Linux OBS hosting is not enabled by this change.
The CLAP thread-check contract explicitly requires the actual program main
thread on Windows/macOS. The standalone pump contract requires the owner
not to block while a worker awaits a lifecycle job. OBS source teardown,
preview/export future destruction, graph control locks and plugin retirement
must be integrated with cancellation-safe dispatch and lifetime ownership
before enabling this mode in the module. Do not simply remove Linux guards
or use a blocking UI-thread invocation behind existing worker joins.
Flat-file qualification does not imply macOS bundle support, and no new
native GUI or dynamic port support is claimed.

Portable lifecycle verification: 17 focused regressions passed against the rebuilt Linux module and core tests. The final inventory check found two pre-existing Opus OBS tests missing from the exact-name CI list; both are now included, and all 109 configured test names match the required inventory. Full-suite and native Windows/macOS qualification remain outstanding.
