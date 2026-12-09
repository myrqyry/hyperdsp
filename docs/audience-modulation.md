# Audience participation (Synapse)

Audience participation is source ID 12, appended to the shared native
modulation route and graph schemas. Existing saved sources 0–11 are
unchanged. Select **Audience participation (Synapse)** in a compatible
filter's Route → Source list, or in Effect Builder's Driven by selector.
Choose the destination, a signed amount and attack/release times. No
audio source, classifier, or channel selector is necessary. For graphs,
the route drives an exposed control; Apply remains explicit.

For example, on HyperDSP Space select Phaser, set a moderate base Wet / dry
value, then route audience participation to Wet / dry with a positive
amount. Other destinations retain their own existing bounds. A negative
amount lowers the parameter or normalized graph control as participation
rises. An unavailable audience contributes zero, preserving the manual
base and other routes (not necessarily bypassing the entire effect).

Arm Timeline Crowd Conductor in the chosen shared Chatterino room.
This is the same smoothed 0–1 observation used by HyperShader. One
deduplicated subscription across all HyperDSP audience routes reads the
canonical Synapse contract from the existing external-input worker.
The worker publishes a packed lock-free scalar with the original producer
timestamp. Audio callbacks use the cached value and existing per-sample
attack/release ramp, not OBS module lookup or calls into Timeline. Expiry
uses the original monotonic timestamp (conservatively rounded to
milliseconds, at most 750 ms); failed reads contribute zero. No new
worker, mandatory dependency, chat credentials or audio transport.

Legacy Native Filter and LADSPA route selectors retain their saved setting keys and now also expose sources 11–20, with attack/release and sidechain source/flow controls. The shared native route controls and graph Builder are supported. Standalone Native DSP source IDs 11–20 and actual Native/LADSPA sidechain audio and expiry were verified; live audience/music provider qualification on these two standalone adapters remains outstanding.

## Verification

The focused matrix, graph and external-subscription tests cover signed
amounts, recovery timing, channel-less graph routes and sharing. The
native OBS fixture loads real Timeline and HyperDSP, arms the normal
Crowd Conductor dialog, feeds synthetic live bridge events and captures
actual filtered PCM. A 1 kHz tone with a crowd-driven 50% two-stage phaser
notch is near zero at full response; stale/disarmed returns to the manual
dry base after the release ramp. This is a diagnostic fixture, not a
recommended live audio preset.

```sh
tests/verify-audience.sh /path/to/hyperdsp.so /path/to/timeline.so /path/to/timeline/data /path/to/hyperdsp/data
```

Installed OBS32 qualification: 9/9 native checks on staged and installed
module. Installed capture RMS idle 0.282843, single viewer 0.282843,
active 0.003252, stale 0.282843, recovered 0.000000, disarmed 0.282843.
Eight targeted CTest cases passed (external-sharing, effect-builder,
graph-modulation, graph-obs, space-obs, dynamics-obs, modulation-matrix,
native-obs). Full configured 94-case suite was not rerun. Initial expiry
capture overlapped the release ramp; final fixture measures after
settling. The installed binary was built before concurrent Song Composer
edits and does not qualify those changes. Existing runtime assets and
normal profile unchanged. Installed SHA-256
be98efbb9690936f814a6d99bba0cd6a4fcfbecf8bad598acdb15a9c80c5ee16.
Rollback: /tmp/hdsp-audience-backup.iViM09/previous-hyperdsp.so.
