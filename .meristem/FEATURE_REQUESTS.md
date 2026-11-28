<!-- meristem-template:v1 -->
# Feature Requests

Requested capabilities that are not currently implemented.

This is not a backlog priority order. Keep requests here when remembering the capability prevents repeated rediscovery.

Use entries like:

## Request

- **Capability:**
- **Why it matters:**
- **Current gap:**
- **Constraints:**
**Related project state / references:**

## Retro Speech

- **Capability:** Native OBS audio source for offline historical computer speech with full editable synthesis parameters.
- **Why it matters:** Creative retro announcements, character voices, musical speech and integration with existing HyperDSP effects and modulation.
- **Current gap:** Voice Synth Lab already has a working historical SAM reference and local experimental native bridge; first HyperDSP source implemented and verified with actual libobs capture; full parser safety and deployment qualification remain. Klatt/VOSIM references do not yet provide arbitrary text input. IBM 704/Dandy fidelity remains research.
- **Constraints:** Authentic mechanisms, explicit provenance and separate optional assets, no fake historical voice or silent substitution, no Python/service requirement, bounded synthesis on a worker, native theme-aware properties, full parameter access.
- **Related:** [Retro Speech design](../docs/retro-speech.md), [roadmap](../docs/roadmap.md). Existing local project: Voice Synth Lab.

## Vocoder

User clarified they want **both** Retro Speech and a true live channel vocoder, not one replacing the other. First native vocoder uses 4–32 banks and internal carrier; optional SAM input remains separate. External PCM carrier and per-band controls/monitoring remain follow-ups. See [Vocoder](../docs/vocoder.md).

User wants Auto-Tune-like closest-note selection for the vocoder carrier, with natural pitch following and editable musical constraints. Implemented three pitch modes, root/scale/reference/strength/glide; separate original-vocal correction is not part of this slice. Preserve both Retro Speech and Vocoder.
