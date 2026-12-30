# Confidence-weighted external modulation — isolated qualification

**Status:** numerical candidate qualified, not production integration. This
directory is deliberately absent from the OBS module's build and installed
DSP path. The baseline is HyperDSP commit `6615216` (GapBridge prototype).
Run on Linux/glibc with a C++20 compiler:

```sh
experiments/confidence-authority/run.sh
SANITIZE=1 experiments/confidence-authority/run.sh
```

The runner builds the existing modulation matrix test, the candidate harness
and the existing scoped allocation-audit shim only in disposable tmpfs.
No model, OBS profile, audio device or external producer is needed.

## Narrow contract

Continuous Sound/Sight source IDs **6–10** only: preserve the current
500 ms freshness window and 10 ms fresh-value response. A packed observation
is `(producer_stamp_ms << 16) | value_q16`; its age must be evaluated in
the corresponding producer clock on the callback boundary, not by comparing
raw timestamps from different clocks. The experiment receives that time
from a synthetic clock; it performs no host calls. A genuine zero is a
fresh observation, not a missing producer. Future/stale/replayed packets
cannot grant new authority; older or duplicate frames do not restart
the freshness clock. A clock regression or unavailable binding starts retreat.
A new source binding calls reset.

The proposal intentionally avoids predicting missing hand position or class
confidence. A last-value hold weighted by bounded, decaying authority makes
the loss deterministic. At loss during an in-flight ramp, freeze the current
weighted estimate; do not simultaneously drive value to zero and multiply
by decaying confidence (double-decay). On valid reacquisition, interpolate
the weighted contribution itself to the new observation while restoring
authority, so reacquiring an actual zero cannot amplify a stale high value.
The fresh linear ramp and signed route amount remain distinct.

The 120 ms exponential time constant uses a small constant terminal drain to
reach exact zero, rather than a hard threshold snap. It is an experimental
default, not a frozen product setting. No positive/negative contribution
crosses the manual base on loss. User-visible trade-off: approximately 99%
attenuation after 550 ms **following expiry**, versus the old 10 ms route
ramp; latency/response preferences need perceptual qualification.

## Results on the actual local checkout

Existing modulation matrix test passed, including GapBridge standalone
semantics. Fresh time-varying candidate values matched the real existing
matrix exactly (maximum error 0). Tested 20 dropout cases: source 6 at
8/44.1/48/96/192 kHz, both amount signs; all 6–10 at 48 kHz with varying
128/512/240/997/64-frame callback sizes, both signs. The harness compares
the real baseline ModulationMatrix and the candidate, averaging their
contributions over persistent 64-sample control quanta as PreparedGraph does.
It does not claim that the candidate ran through PreparedGraph itself.

| 48 kHz, amount +0.5 | Current route | Candidate | Reduction |
| --- | ---: | ---: | ---: |
| Maximum dropout sample step | 0.000833703438 | 0.0000694394112 | 12.01× |
| Maximum 64-sample average step | 0.0533332899 | 0.00436985493 | 12.20× |

Minimum improvement across all cases: 11.99× sample step, 10.96× quantum
step. All cases reached exact zero and retained the correct sign.
Fresh zero, 400 ms non-expired stall, 501 ms expiry, duplicate/out-of-order
frames, clock regression, future stamp, binding loss, reset, and reacquisition
during an unfinished ramp passed. Scoped allocation audit on a four-route
loop of 4,800,000 route-sample advances found zero malloc-family allocations
and frees; candidate state is 80 bytes per route on this build. Both normal
and UBSan runs passed; silence/PCM listening, native graph integration,
worker concurrency, whole-callback timing, cross-platform execution and
real producer fixtures remain unqualified.

## Next boundary

If moving forward, add an explicit metadata snapshot (value, producer
stamp, validity/age in its own clock) to ExternalInputs, preserve the old
scalar API until downstream callers are migrated intentionally, and pass
the bounded observations into the existing ModulationMatrix/PreparedGraph
path for 6–10. Validate an actual filter's effective control and output
with fresh, zero, loss, out-of-order and reacquired producer fixtures;
re-run native graph, snapshot and allocation suites before enabling behavior.
Do not change source 11 sidechain, 12 audience, 13–20 musical cues, control
quantum, crossfade policy, or persisted route schema as part of this slice.
