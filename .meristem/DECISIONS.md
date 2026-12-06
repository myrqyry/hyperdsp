<!-- meristem-template:v1 -->
# Decisions

Record decisions only when the choice or its rationale is likely to matter later.

Use entries like:

## YYYY-MM-DD — Decision

- **Decision:**
- **Why:**
- **Alternatives considered:**
- **Constraints / consequences:**
- **Evidence / references:**
- **Supersedes:** none

## 2026-12-05 — Unified product / external runtime boundary

- **Decision:** Mat explicitly rejected per-feature opt-in builds. Build compatible DSP and all supported source IDs into the standard module. Externalize separately licensed executable runtimes and nonredistributable assets; provide official download and runtime-folder controls.
- **Why:** A missing dependency must be a recoverable user setup state, not a fragmented HyperDSP build or missing saved source.
- **Constraints:** No automatic download, arbitrary scene-controlled native library path, unlicensed ROM/asset bundling, or weakened trusted-script safeguards. Keep third-party notices and corresponding source.
- **Evidence:** docs/runtime-setup.md; native Retro Space; dynamic Faust/Csound/FluidSynth loader; missing-runtime and real-runtime tests.
- **Supersedes:** Earlier per-backend feature build gates for Retro Space, Faust, Csound and FluidSynth.
