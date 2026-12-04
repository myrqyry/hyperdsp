# Offline Universal numerical reference

Research-only probe. No production dependency or callback changes.
MIT upstream stillwater-sc/universal pinned at
13abf5dc41c6e5bed23204d2c048be83e5bfb28f. Use a separately obtained checkout
at that revision. From HyperDSP's repository root:

```sh
UPSTREAM=/absolute/path/to/universal
BIN=$(mktemp)
g++ -std=c++20 -O2 -ffp-contract=off -I"$UPSTREAM/include/sw" -Isrc \
  experiments/universal-reference/dsp-reference.cpp -o "$BIN"
"$BIN"
```

## Qualification, 2026-12-03

Ryzen 7 7700, Linux x86_64, GCC 13.3.0. PASS=1.
The real Color::process bitcrusher (unity gain, no hold beyond one
sample) was exercised at 2..16 bits: representable levels, each internal
midpoint and the neighboring float on each side, full-scale and out-of-range
inputs. 524287 cases, zero discrepancies against the independent
signed saturating nearest-away-from-zero reference, zero non-tie
differences against Universal saturating fixed point. At 16 bits,
32768 midpoint values differ from Universal's nearest-even policy.
The bitcrusher's signed range and tie behavior are intentional; do not
replace them with a nearest-even conversion implicitly.

Universal native float quire recovered 1 from [1e20f,1,-1e20f] exactly.
For a 97-tap Blackman-windowed sinc matching Color's 4x decimation
coefficient design, 2048 seeded synthetic bounded vectors gave:

| Method | Float output differences vs quire | Max absolute error | Single run ms |
|---|---:|---:|---:|
| Float products, double sum (current arithmetic) | 844 | 5.96046e-8 | 0.092127 |
| Double products, double sum | 0 | 0 | 0.101445 |
| Universal float quire | 0 | 0 | 64.0854 |

The quire agreed with a long-double dot product rounded to float for
all vectors. Long double is an additional cross-check here, not a
general exact oracle. Timings are isolated one-shot dot-product loops
with FP contraction disabled, not full filter throughput, audio callback
latency or audibility measurements. The coefficients are reconstructed
from the design formula; the actual FIR state machine is not exercised
by that benchmark. The actual bitcrusher is exercised above. No
claim about arbitrary inputs, all hardware or exact full-filter output.

## Decision

Use the reference offline to qualify future arithmetic changes. Retain
the existing production rounding policy and native FIR arithmetic:
the observed absolute error is tiny, no audible defect was identified,
and the quire is hundreds of times slower on this fixture. Double
products are a candidate for precision-sensitive offline processing,
not an automatic real-time change. Keep the existing OBS tests for
full-path and latency validation.
