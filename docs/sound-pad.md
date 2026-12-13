# Sound Pad

Add **HyperDSP Sound Pad** to an OBS scene. The source has four banks of sixteen one-shot WAV slots (64 total); assign files in Properties or right-click a pad in its native panel. Open the panel from Properties or through Aftermarket's Sources toolbar Dock action or Unscene's Open control dock shortcut. A panel belongs to the source UUID and reopening focuses the existing panel. Play pads while the source is active; Stop all clears playback.

The optional Qt Network Soundcn browser loads a pinned upstream catalog on explicit request. Select an asset to download, decode locally with FFmpeg on PATH, and assign the resulting WAV. Only Kenney CC0 entries are admitted; no samples are bundled and no catalog fetch is automatic. Cached WAV and provenance JSON are stored in the module configuration directory under samples/soundcn. The sampler limits decoded samples to ten seconds each and 64 MiB total across all banks. A bank change never reloads samples; changing sample file assignments does rebuild the loaded set and stops playing voices. Slots exceeding the shared budget are unavailable. Local playback works without network access.

## Banks and pad settings

Choose Bank A–D at the top of the control dock. Each bank has separate sample files, MIDI note/channel mappings, and playback settings; existing sixteen-pad sources remain Bank A without migration. The active bank is saved in the OBS source. Incoming MIDI and mouse triggers address the current bank; already-triggered one-shots continue until their end or a choke/panic. Changing banks cancels pending MIDI learn. Soundcn downloads and local file assignments target the original absolute slot even if the selected bank changes while their dialogs are open.

Right-click a pad → **Pad settings…** for gain (0–200%), trim start/end (0.1% increments), and choke group (Off or 1–16). Trim is nondestructive and requires a nonempty interval. Changes apply on the next hit. Choke groups are shared across banks: a new hit stops the previous voice(s) in the same group, including voices in a different bank. The newest hit wins if multiple pads in one group fire within a render block. The original WAV file is never modified.

Pad settings also offers a custom color (hex entry or color picker, Reset for theme default) and a choice of eleven built-in vector icons or None. Appearance is stored per absolute slot in the OBS source settings, independent of audio and MIDI. Text uses contrasting black or white on custom backgrounds; untouched pads retain the native theme. Source Properties exposes these same settings for the selected bank.

## MIDI performance

On Linux, open Aftermarket's **Tools → MIDI Control…**, select the desired controller port, choose your Sound Pad in **Unmapped MIDI → instrument / pad**, then enable the controller. Only messages not consumed by an existing Aftermarket mapping reach the pad. Keep the Sound Pad source active. No second controller subscription is opened by HyperDSP.

By default each bank responds to MIDI notes 36–51 on any channel. Right-click a pad → **Learn MIDI note…**, then play a note within 15 seconds. The learning note is consumed; the exact note and channel are saved with the source. The dock displays the mapping, and hiding the dock or selecting Cancel MIDI learn cancels learning. Source Properties → MIDI mapping allows manual editing (note -1 disables MIDI for that pad; channel 0 means any). More than one pad may share a note/channel and play together. Velocity scales linear amplitude, note-off and zero-velocity note-on do not interrupt a one-shot, and all-sounds-off/notes-off CC or Aftermarket route panic stops playback. Mouse triggering remains full velocity. Within a 10 ms render block repeated hits on the same pad coalesce; this is not yet a sample-accurate polyphonic drum engine.

This is a first soundboard/performance source, not yet a full MPC sequencer: automatic multi-pad chopping, gate/toggle/loop modes, note repeat, quantization, recording and follow-selection are not implemented. Linux verification: sound-pad-obs and soundcn-assets pass; isolated Aftermarket/OBS live probe verifies toolbar docking, focus reuse, actual local and downloaded sample audio, catalog search, assignment preservation and provenance. The Linux virtual ALSA MIDI probe exercises the actual Aftermarket route, dock menu, learned note/channel, velocity, cancellation on hide and disable. Physical controller input and cross-platform qualification remain open.

### Custom image icons

In Pad settings, choose **Import…** next to Icon to import a local PNG, JPEG, WebP, BMP or GIF (first frame). The image is proportionally resized to fit 64 × 64 pixels and stored as PNG data in the source settings. The original file is not needed after import. Imports are limited to 8 MiB, 4096 pixels per side and 8 megapixels; unsupported or oversized images are rejected. Choose **Remove image** to clear the stored image, or select a built-in icon. Cancel leaves the previous settings intact.

### SVG icons (preferred)

Import a static self-contained SVG via **Pad settings → Icon → Import…**. The original SVG bytes are stored in the source, not flattened to a bitmap. **Use pad text color** renders the artwork as a monochrome silhouette matching the pad foreground; leave it off to preserve original fills and strokes. The renderer supports basic shapes, paths, transforms, and local gradients. Files are limited to 64 KiB; external assets, embedded images, stylesheets, scripts, animation, and reference expansion are not supported. Existing raster icons remain compatible. Native full builds require Qt SVG; optional builder-only local builds without it retain raster support.
