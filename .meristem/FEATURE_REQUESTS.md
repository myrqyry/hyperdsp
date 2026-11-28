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
