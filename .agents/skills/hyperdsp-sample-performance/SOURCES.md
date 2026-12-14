# Sources and provenance

## Existing project authorities

- [Sound Pad](../../../docs/sound-pad.md)
- [DSPark integration](../../../docs/dspark-integration.md)
- [Composer](../../../docs/song-composer.md)
- [YAWN roadmap](../../../docs/yawn-integration.md)
- [Pinned dependency provenance](../../../third_party/dspark/PROVENANCE.md)

DSPark upstream: https://github.com/CristianMoresi/DSPark

Pinned release: v1.9.0
Commit: 14a44cff6f58904ab3ad5967ea471c73f590bb3a
License: MIT

YAWN is an architectural reference: https://github.com/tkleisas/yawn

Its core license does not establish redistribution rights for every
dependency, asset, firmware image or model.

## Verified implementation checkpoints

| Commit | Mechanism |
|---|---|
| 8458cfa | Shared Timeline quantized pad launch |
| 39cb9ef | Offline pitch-preserving duration |
| 5e665ce | Spectral transient slicing |
| 6b7b188 | Source BPM analysis and matching |
| 4d19c10 | Prepared crossfade loops |
| 68e8351 | Selected and stretched loop regions |
| 027a3f6 | Exact beat-period loops |
| 6bc64b8 | Shared Composer/Sequencer duration preparation |

At 027a3f6, the configured Linux regression passed 133/133.
At 6bc64b8, the focused Composer/Sound Pad matrix passed 12/12.

These receipts establish exercised implementation behavior, not
general musical quality, worst-case performance, or all-platform
compatibility.

Status: project-local candidate. Discovery and structural validation
are distinct from behavioral skill activation and implementation
evaluations.
