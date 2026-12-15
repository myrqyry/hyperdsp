# Reusable instrument controls

The optional native Qt frontend exposes **Play / edit instrument** in the
instrument Performance section. It opens one modeless dialog per
instrument source, with two octaves, velocity, start octave, and MIDI
channel. It sends actual note-on/off to the existing
hyperdsp_instrument_midi_v1 procedure, so the selected SoundFont, Chip Lab
or Bass Finger engine produces the sound in OBS. The source must be
active, enabled and ready. The default audition channel is 16; choose a
channel not used by an external keyboard to avoid shared-note collisions.
Opening the dialog does not send notes or change source settings.
Changing octave/channel, hiding, losing window activation, or closing
releases only the notes accepted from this keyboard; it does not panic
the entire instrument. Settings replacement and source deactivation
retain their existing worker panic semantics.

src/ui/controls/piano_keys.hpp is a self-contained Qt Widgets component.
Momentary mode supplies press/release events and releases outstanding
accepted notes on hide/disable. Toggle mode provides checkable notes.
The caller supplies a boolean admission callback; the control knows
nothing about OBS, plugin registries, MIDI or storage. Owners must
release notes and disconnect the callback before destruction. Native
buttons inherit the active OBS theme, preserve keyboard focus and
accessibility, and do not require a shared runtime library.
The vocoder's existing scale selector is the second real consumer,
using toggle mode with its existing object names and status readbacks.

For other plugins, prefer source-level reusable controls with a pinned
revision over an additional mandatory UI module. Timeline Macro Strip
already owns relative dials, XY and action grids; don't duplicate them.
An eventual reusable envelope/curve control should accept a caller-owned
curve model, and Timeline should keep its existing rampValue easing
semantics, target validation and automation recorder. A momentary
Macro Strip note/action pad needs explicit press/release target semantics;
the existing one-shot source-action contract is not sufficient for
arbitrary MIDI notes. No Timeline changes are made by this checkpoint.

Verification: native Qt tests cover press/release, hide, toggle and
duplicate dialog opening; actual YM2612 output on held notes, octave
change and close release, and existing vocoder scale selector tests.
Full local Linux suite passed 92/92. Physical playing and hosted
cross-platform GUI testing are still open.

## Visual sound editing

**Play / edit instrument** opens a keyboard dialog with a Sound design
panel for SID, editable two/four-operator FM engines and supported
wavetable chips. Other engines expose the keyboard.
FM algorithm diagrams follow ymfm's signal topology in logical
operator order, not hardware register slot order; feedback is not
drawn. SID supports named waveform and pulse-width overrides, plus
drag handles for the amplitude envelope. These curves are schematic
register-space shapes, not measured timing or captured waveforms.
Single triangle, saw and pulse previews are idealized; noise and
combined hardware waveforms intentionally have no synthesized trace.

Native spin boxes preserve exact integer register values and
Preset (-1) inheritance. Dragging edits a local draft only; Apply
writes changed fields in one source update. It releases held notes
under the existing worker replacement policy. If the relevant
source engine, program or displayed register fields changed since
the draft began, Apply refuses until Reload. Other source properties
are not overwritten. These edit the source's selected patch, not
a live channel's independently selected MIDI program.

CurveCanvas (src/ui/controls/curve_canvas.hpp) is a Qt-only normalized
polyline viewer/editor with optional caller-selected draggable handles.
The callback owns constraints, quantization and persistence. SignalDiagram
(src/ui/controls/signal_diagram.hpp) is a Qt-only directed graph viewer.
Both use QPalette, with no audio/render-thread work or mandatory
plugin runtime. The curve canvas is also used as a read-only easing
preview in Timeline's ramp editor, using Timeline's existing rampValue
implementation. It is shared by source-level, byte-identical copies;
no cross-plugin binary dependency.

Linux verification: full suite 92/92; after formatting the shared
header, focused native keyboard/editor fixture passed on both rebuilt
and installed module. It checks actual source settings, draft-only
dragging, conflict refusal/reload, FM routing, waveform selection,
pulse width and keyboard playback/release. Actual isolated OBS
frontend probe passed 5/5, with FM and SID screenshots inspected
under the current copied Colorway theme
(/tmp/hyperdsp-visual-ui.OLJUiE). Theme untouched. Installed with
rollback and existing speech assets preserved. No physical listening
or hosted cross-platform qualification. At that checkpoint FM per-operator envelope
editing and arbitrary waveform editing were still future work.

## FM operator editing

The routing diagram selects individual logical operators, with
a native dropdown as a keyboard-accessible alternative. Two-operator
OPL and four-operator Yamaha families expose the supported multiplier,
attenuation, attack/decay/sustain/release register values and feedback.
Logical operators 2 and 3 map to the existing reversed hardware
register slots on OPN/OPM/OPZ; no DSP or preset keys changed.
The schematic envelope uses higher rate = faster and higher
attenuation = quieter, not SID's time-register direction. It does
not model exact hardware envelope timing, key scaling, or feedback.
Each operator's draft remains separate until Apply; native edits
to the captured register fields or engine/preset prevent stale
commits. SignalDiagram has optional caller-supplied node selection
and hit testing with palette-based selection highlighting. It can
be reused without any synth-specific dependencies.

Linux: the full suite passed 92/92 before final layout spacing;
focused keyboard/editor fixture passed after final spacing and on
the installed binary. Tests cover logical-to-register selection,
two-operator bounds, independent operator edits, draft drag,
conflict rejection and actual YM2612 carrier attenuation/restoration.
Isolated OBS frontend FM/SID probe passed 5/5 after layout polish;
inspected the final screenshot with no node/control text overlap.
Installed with rollback. No theme changes, new modulation routing,
arbitrary waveform editing, physical listening or cross-platform
qualification. Timeline and Macro Strip unchanged in this pass.

## Draw custom wave memory

Game Boy, PC Engine, Konami SCC/SCC+, and Namco 163 expose the
32-sample memory editor in **Play / edit instrument**. Draw directly
on the sample bars or use the exact sample-index/value spin boxes.
Fast pointer movement interpolates skipped sample cells. Sine and
Flat create drafts; Use preset returns to the current factory
waveform (including its existing wave-shape override). Apply commits
the draft, releases held notes, and prepares the existing chip core
with the new memory. The keyboard is the actual source, not a preview
oscillator. No settings or audio updates while drawing.

Per-source, per-chip settings (`chip_custom_gb`, `chip_custom_hes`,
`chip_custom_scc`, `chip_custom_sccplus`, `chip_custom_n163`) use
64 hexadecimal characters encoding
32 bounded unsigned samples. Empty means preset; invalid length,
hex digits or out-of-range values fall back to the preset. Game Boy
and Namco use 0–15, PC Engine 0–31, SCC/SCC+ 0–255 (offset by 128
when written to signed 8-bit RAM). This is a single custom wave per
engine, not a bank of editable per-MIDI-program waves. Program
changes retain the custom override. Game Boy mono selects its dedicated wave channel for custom wave
settings or named wave programs; named wavetable patches use that
channel in poly mode as well. Standard SCC A–C use custom wave; D/E
retain the existing fixed shared waveform. SCC+ and PC Engine
write their per-voice wave memory. Namco uses RAM bank zero for
all pitched voices without overwriting the channel-register region.
No arbitrary wave editor for fixed-wave or FM chips.

SampleCanvas (src/ui/controls/sample_canvas.hpp) is Qt-only and
palette-aware, with a bounded quantized sample model and a caller
owned edit callback. It is suitable for other discrete tables or
modulation lanes, but no other plugin is changed in this pass.

Verification: all five chip paths pass square/constant-wave audio,
exact 1/317-frame partition equality and panic/replay; malformed
encoding rejected. Native editor test checks draft isolation,
16-sample interpolated drag, actual Game Boy mono source audio,
conflict refusal and return to preset. Flat waves can produce a
short onset DC transient; measured after settling, flat RMS
3.8e-9 versus drawn RMS 0.0476. Isolated OBS frontend probe passed
6/6; Game Boy screenshot inspected with the existing Colorway
theme. No physical listening, other-platform qualification or
new modulation engine.

Full local Linux CTest 92/92; installed native editor/audio fixture
passed. Rollback retained; existing speech assets preserved.

## Keyboard editing (2026-12-10)

Tab moves focus normally. In editable curve canvases, comma/period selects a handle and arrow keys move it by 1/16 of the normalized range. In wave memory, Left/Right selects a sample and Up/Down changes its value. FM diagrams use arrows to cycle operators. Sampler trim uses comma/period to select the start or end marker, Left/Right for 0.1% increments and Shift+Left/Right for 1%. Focus indicators identify the selected control. Exact adjacent numeric fields and draft Apply/Save boundaries remain available.


## Scene keyboard and imported patches

The native **HyperDSP MIDI Keyboard** video source is distinct from
this Qt audition dialog: it is composited in the scene, configurable
in ordinary OBS source properties, and playable with OBS Interact.
It links by UUID to an existing MIDI Instrument / Chip Lab and uses
the same MIDI admission procedure without duplicating synthesis.
See [scene keyboard](midi-instrument.md#midi-keyboard-video-source).

The Sound design panel loads local OPM, TFI, VGI and supported
VGM/VGZ logs, filters extracted patches, and stages their register
overrides. The Patch library window imports folders, searches bank,
game and category tags, deduplicates exact supported register recipes,
retains provenance and persists favorites. Only Apply changes the
audio source; unsupported original fields are flagged partial.
The additional FM detune, rate scaling, secondary decay and chip-specific
DT2/SSG-EG controls are editable in native properties; importing a patch
stages these values alongside the basic FM controls. See
[Chip Lab](chip-lab.md#local-fm-patch-banks).
