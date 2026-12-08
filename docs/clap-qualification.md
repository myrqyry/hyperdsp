# CLAP discovery and isolated audio qualification

This is the first native CLAP host qualification slice, independent of libobs and the live graph. It uses unmodified upstream MIT-licensed CLAP 1.2.7 headers (see the vendored provenance). No plugin binaries are bundled.

## Tools

- `hyperdsp-clap-probe list FILE`: enumerate native CLAP factory descriptors, returning IDs, names and vendors.
- `hyperdsp-clap-probe inspect FILE ID`: instantiate a selected descriptor, read input/output bus channel counts and parameter IDs, flags, names, module paths and plain-value bounds/defaults.
- `hyperdsp-clap-probe check FILE ID [PARAM_ID VALUE]`: activate at 48 kHz for blocks of 256 frames and process 16,384 frames of deterministic multi-channel sine input through a single matching 1–8 channel input/output bus. An optional writable parameter value is delivered as a core CLAP event. Reports measured input/output/difference RMS and reported latency. Rejects invalid parameters, processing errors, non-finite or unwritten output and restart requests. This is an offline test, not a listening or real-time performance guarantee.

The qualification process uses its OS main thread for CLAP init, activation and callbacks, and designates that same thread as the symbolic audio thread only during start/process/stop. Main-thread callback requests are serviced between calls, with a bounded loop. The process continuously supplies varying audio; it does not implement GUI, MIDI or transport, state streams, dynamic ports, automatic restart or other optional host extensions. An individual plugin may need unsupported extensions.

`scan-clap.py` recursively scans flat .clap files (including nested Linux directories) under explicit paths or the standard OS roots plus CLAP_PATH, deduplicates canonical paths, and invokes list in a separate process per library with a five-second timeout. macOS bundles are explicitly reported as unsupported rather than treated as flat files. The schema-1 catalog has plugins (path, id, name, vendor) and failed (path, reason). Path plus ID identifies the installed descriptor; duplicate IDs in different libraries are not silently merged. Default output is plugin_config/hyperdsp/clap-catalog.json in the OBS config directory. Mixed scans publish successful descriptors, while infrastructure failures and all-failed scans preserve the last usable catalog. This is process isolation, not a security sandbox. Only scan trusted installed plugins. No auto-download, install, or activation in OBS.

## Verification and remaining boundary

The CMake tests `clap-probe` and `clap-discovery` compile a genuine CLAP test module, verify ABI lifecycle including host thread-check and main-thread callback, numerical stereo gain changes, invalid inputs, duplicate-path discovery, failure preservation and legitimate empty scans. The package inventory and extracted-tool checks include the probe, scanner and SDK license.

Local Mint verification discovered 212 descriptors across 37 libraries, with no list failures. The installed DISTRHO 3 Band EQ processed real PCM; a −6 dB master event approximately halved RMS. This is one qualified effect, not all 212 descriptors. Windows and macOS runtime verification are still pending.

Live OBS integration requires stable main-thread lifecycle ownership, a DSO lifetime registry, nonblocking audio processing, parameter and state contracts, restart/callback servicing, latency compensation, missing-plugin recovery and UI integration. CLAP catalog entries are not admitted to the LADSPA graph or counted as supported live effects. Native GUI embedding and instrument/MIDI support are separate milestones.
