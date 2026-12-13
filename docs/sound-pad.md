# Sound Pad

Add **HyperDSP Sound Pad** to an OBS scene. The source has sixteen one-shot WAV slots; assign files in Properties or right-click a pad in its native panel. Open the panel from Properties or through Aftermarket's Sources toolbar Dock action. A panel belongs to the source UUID and reopening focuses the existing panel. Play pads while the source is active; Stop all clears playback.

The optional Qt Network Soundcn browser loads a pinned upstream catalog on explicit request. Select an asset to download, decode locally with FFmpeg on PATH, and assign the resulting WAV. Only Kenney CC0 entries are admitted; no samples are bundled and no catalog fetch is automatic. Cached WAV and provenance JSON are stored in the module configuration directory under samples/soundcn. The sampler limits decoded samples to ten seconds each and 64 MiB total. Local playback works without network access.

This is a first soundboard/performance source, not yet a full MPC sequencer: MIDI learn, banks, slicing, quantization, recording and follow-selection are not implemented. Linux verification: sound-pad-obs and soundcn-assets pass; isolated Aftermarket/OBS live probe verifies toolbar docking, focus reuse, actual local and downloaded sample audio, catalog search, assignment preservation and provenance. Cross-platform and installed-host qualification remain open.
