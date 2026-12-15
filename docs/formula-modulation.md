# Custom formula LFOs

In the standalone Filter (EQ), LADSPA, Color, Dynamics, Formant, Space, Spectral or Time, expand
**Modulation & sidechain routes**. Choose **LFO** as a route's
source, **Custom formula** as its waveform, and the desired
destination, amount and rate. Each of the four routes has an
independent repeating curve. Existing sine, triangle, square and
saw settings keep their persisted IDs and behavior.

The formula field and validation status are visible only for a
custom LFO. Use p for the normalized cycle phase (0 to 1), pi
and e for constants, and scalar arithmetic:

| Formula | Shape |
|---|---|
| sin(2*pi*p) | Sine |
| 1-4*abs(p-0.5) | Triangle |
| sin(2*pi*p)^3 | Narrower sine peaks |
| sin(2*pi*p)+0.25*sin(6*pi*p) | Harmonic curve |
| floor(4*p)/2-1 | Four stepped levels |
| 0.5 | Constant positive modulation |

Supported functions: sin, cos, abs, sqrt, floor, ceil, exp, ln,
log (TinyExpr's base-10 log), tan, atan, tanh. Operators: +, -, *,
/, %, ^, parentheses. The restricted ASCII expression grammar
has a 256-character limit; no arbitrary code, external data,
assignments, callbacks, combinatorics or comma sequences.

TinyExpr is used only on the settings/control path. It evaluates
256 evenly spaced phase samples and verifies the right endpoint;
any non-finite sampled result or parse error disables that route,
rather than falling back to sine. Finite values clamp to [-1,1].
The audio engine receives a fixed-size value table, with no parser,
expression tree, heap ownership, evaluation callbacks, locks or
allocations added to per-sample processing. It linearly interpolates
and wraps at the cycle seam. This is an approximation, not exact
per-sample expression evaluation: sharp discontinuities are smoothed
between samples; narrow features can be missed. It does not prove
that the continuous mathematical function is finite between samples.

Rate is 0.05–20 Hz. Destination bounds and existing signed amount
ramping remain in force. Valid formula edits retain phase; entering
or leaving custom waveform mode resets its phase; waveform changes
are not crossfaded. Invalid formulas remove the route contribution
immediately in standalone filters. Effect Builder and saved graph routes
support waveform ID 4 (see below). Invalid active graph formulas
reject the draft rather than silently disable a route in an accepted rack.
The legacy LADSPA LFO remains sine-only for saved-scene compatibility.

TinyExpr provenance and license are in third_party/tinyexpr; both
are required, byte-verified files in the package. Upstream source remains unmodified.

## Historical verification

The new formula unit test checks a full 48k-sample sine cycle, bounded
results, invalid inputs and disabled-route behavior. Actual libobs
Color output verified a constant formula with 0.5 output amplitude
amount: baseline RMS 0.282843, custom 0.353553 (1.25x), invalid formula
0.282843. Property presence, visibility and tooltip passed. The new
test failed against the previous binary. Twelve focused CTests
passed, including actual Color/Dynamics/Formant/Space/Spectral/Time
filter regressions. Full module compiled.

Five alternating before/after pairs of the same Release nanobench
workloads (during compilation elsewhere on the machine) observed
ordinary-route median changes of +0.5% to +4.6%, absolute additional
cost 0.018–0.308 microseconds per 480-frame block. These small costs
are reported, not hidden as a performance improvement. The per-sample
custom branch and larger fixed settings record are design tradeoffs.
No physical listening, full per-filter formula verification, or
cross-platform run yet. Receipts: local Windows-mounted
meristem-cache/tinyexpr-pilot.ERQhKj.

Final configured Linux Release build completed, and full CTest
passed 120/120 (184.51 seconds, two test workers). No installation
or push. See full-build.log and full-ctest.log in the receipt folder.


## Standalone EQ and LADSPA extension

The four existing standalone EQ routes retain their historical setting
keys: wave_shape/mod_formula for route 1, mod2_shape/mod2_formula
through mod4_shape/mod4_formula for the others. LADSPA retains
react_shape/react_formula and react2_shape/react2_formula through
react4_shape/react4_formula. Only waveform ID 4 uses these formulas.
All route types reuse the same control-path compiler, fixed curve and
shared UI helpers, including the invalid-formula status and tooltip.
LADSPA invalid formulas also clear their effective route source before
audio publication so a disabled parameter route does not trigger extra
sub-block processing. Existing waveform IDs and legacy LFO settings
remain unchanged.

Actual libobs tests failed against the prior binary and passed after
the extension: standalone EQ sums two constant formula routes
(+0.25 and -0.125) for 1.125x output RMS; two invalid formulas restore
the baseline. LADSPA produces 1.25x output RMS with a constant formula
and restores baseline when invalid. Both tests check the real formula
property and waveform choice. Full plugin build and seven focused
CTest checks passed (35.42 s); full 120-test matrix was not repeated
for this extension (passed at cd9cc3f). Receipts: Windows-mounted
meristem-cache/formula-routes.vqnlmI. No installation or push.


## Effect Builder and saved racks

Select an exposed control, add an LFO modulation route and choose
Custom formula. The new editable Formula field and Cycle preview
appear for that waveform only. The preview draws the exact baked
256-point periodic table, including the seam and zero axis, with
the host palette. Invalid text displays Invalid formula. Switching
away hides the controls without discarding the expression. Switching
back restores it; a newly selected custom waveform starts with
sin(2*pi*p). Editing is draft-only until Apply.

Schema 1 accepts the optional string field formula on route objects;
waveform ID 4 with source 1 requires a valid bounded formula.
Existing graph files and shape IDs 0–3 are unchanged. An older
HyperDSP build does not understand newly saved custom formulas.
A dormant formula on a non-LFO route does not affect processing.
Parsing validates and bakes the curve before preparation; audio
processing never calls TinyExpr. Invalid, missing or oversized active
formulas reject graph preparation through the existing validation
path, preserving the accepted graph. Applying a changed route uses
normal graph replacement, not a phase-preserving parameter patch.

Actual graph test failed on the old parser and passed with shape 4
and constant 0.5, expected gain of -3 dB at the selected control
mapping; missing, invalid, non-finite and oversized formulas rejected.
Qt/libobs Builder test verified formula selection, visible preview,
valid/invalid state, saved settings equality and draft reload.
Full module and affected test executables built. Nine focused CTests
passed (15.09 seconds), including graph modulation, recovery, Builder,
storage, presets, preview, audition and catalog fixtures. The full
120-test suite was not rerun; not a visual desktop or listening test.
No installation or push. Local receipts:
Windows meristem-cache/formula-builder.Evd2mK.

### Combined final qualification

Full configured Linux Release build and CTest passed 120/120
(189.86 seconds) at eab20a3, including EQ, LADSPA, graph, Builder,
CLAP/LV2 and existing audio regressions. An additional real Qt
Builder test was compiled separately with the configured compiler
and linker flags to avoid replacing the executable during CTest.
It passed both theme-palette paint checks (730x66 pixels, 498 exact
accent pixels in each, including both positive and negative peaks),
and verified that applying an invalid formula leaves accepted OBS
graph settings unchanged. Captured actual widget and Builder images
in visual.formula-{light,dark}.png[.builder.png] and inspected them.
The simulated dark palette does not reproduce the full host theme;
some unrelated native controls remain light. No live desktop or
physical listening qualification. No installed module changes or push.
Receipts in Windows meristem-cache/formula-builder.Evd2mK.
