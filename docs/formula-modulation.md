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
immediately. The graph JSON schema and Effect Builder retain the original four
waveforms; the standalone EQ and LADSPA now support custom formulas
on each of their four modern routes. The legacy LADSPA LFO remains
sine-only for saved-scene compatibility.

TinyExpr provenance and license are in third_party/tinyexpr; license
is installed with the package. Upstream source remains unmodified.

## Verification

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
