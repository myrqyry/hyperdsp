# YAWN-inspired performance and production integration

Scope accepted by Mat: all useful mechanisms in the YAWN review across
HyperDSP, Timeline, HyperShader, APC Controller/Aftermarket and LLL.Sound,
not a standalone DAW fork. Preserve existing native OBS paths and explicit
local/offline behavior. Reference: https://github.com/tkleisas/yawn
(MIT core; individual dependencies and assets have separate licenses).
Do not copy bundled samples, models, controller firmware or dependencies
without independent provenance/license review. First implementation is
original; no upstream code or assets copied.

## Reconciliation and ordered work

| Capability | Current evidence | Next acceptance |
|---|---|---|
| Sound Pad sample chopping | Original envelope and optional spectral slicing; three spectral sensitivity presets and source-relative trims | Native spectral preview qualification, representative musical material and editable markers |
| Gate/toggle/loop | Native performance modes, prepared region crossfade loops and exact beat periods | Separate release fades, pitch control, note repeat, recording and stronger voice scheduling |
| Quantized pad/clip launching | Sound Pad supports Immediate, sixteenth, beat and bar on Timeline transport | Independent Composer clip scheduling and explicit transport revisions |
| Clip grid/follow actions | Existing patterns, arrangement and prepared sample instruments; no independent track clip grid | Bounded independent clips, scene launching, queue state, follow actions and compatible persistence; bounded dynamic tracks |
| Time stretching | Sound Pad duration, source BPM matching, prepared loop regions and shared Composer/Sequencer duration preparation | Native standalone tempo dialog qualification, independent clip warping and musical listening evaluation |
| Drum Rack/multisampling | Sound Pad 64 slots, Composer sampler and native synths | Instrument-owned key/velocity regions, layer/choke policy, drum rack and render-to-pad |
| Offline rendering | Existing Composer WAV/MIDI export | Render selected track/pattern/instrument to new sample, explicit assignment with no playback/setting changes |
| Instrument/effect racks | Existing CLAP instrument admission and serial/parallel DSP graph | Per-track instrument/device chain, macro mapping and state recall, latency-aware routing |
| Shared transport / Ableton Link | Timeline owns ABI v1; audio and visual consumers reuse it; native beat-loop BPM copy verified; APC has internal/MIDI 24 PPQN | Explicit seek revision, stronger phase synchronization and optional Link after license review; no silent clock substitution |
| Controller scripting | APC Python compositor owns LED output; Aftermarket has learned native MIDI routing. Optional read-only Sound Pad bank/note/color LED feedback implemented in APC commit 318445a and qualified in real isolated OBS | Declarative or sandboxed local scripts, per-port identity, safe hot reload, physical controller qualification and live voice feedback |
| Audio-to-MIDI | LLL.Sound standalone Basic Pitch ONNX utility exports MIDI; Composer MIDI import exists | Qualify actual local file-to-note-to-composer workflow, explicit preview/import and optional native UI, not duplicate inference |
| Stem separation | LLL.Sound Demucs and RoFormer paths, buffered source routing documented | Qualify existing paths and explicit export/import into clip grid; do not assume all models installed or all paths realtime |
| Live coding | Existing declarative graph and pattern models | Local bounded composition representation, diff-apply preview, undo and explicit start; sandbox script runtime only after reviewing dependencies |
| Visual/VJ clips | HyperShader effect graph and Timeline automation; Soma frame comparison | Musical clip scheduling with existing shader/source controls, frame boundary/beat phase tests, no separate compositor or render thread blocking |

## Verification and continuity

Keep each feature a coherent independently verified checkpoint, preserving
unrelated concurrent changes. Test real libobs PCM and native Qt/ALSA paths
when relevant, with pure arithmetic/format tests for deterministic cores.
Use Windows SSD for heavy build/evidence and keep local installations
reversible. No publication or physical controller changes implicit in this
roadmap. No promise of complete DAW parity or all features implemented.
