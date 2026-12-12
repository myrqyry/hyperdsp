# Custom formula LFOs

In Color, Dynamics, Formant, Space, Spectral or Time, expand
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
immediately. No changes to the existing graph JSON schema, native
standalone EQ, LADSPA or Effect Builder formula controls in this
first integration. Those still offer the original four waveforms.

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
