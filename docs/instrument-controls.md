# Reusable instrument controls

The optional native Qt frontend exposes **Play keyboard** in the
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
