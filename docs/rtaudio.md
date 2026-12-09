# Standalone convolution audition

Optional RtAudio 5.2 SDK/runtime integration; independent of OBS audio capture.
Build with `HYPERDSP_BUILD_RTAUDIO_TOOL=ON`, specifying
`RTAUDIO_INCLUDE_DIR` and `RTAUDIO_LIBRARY` when necessary.
Uses the same convolution engine and WAV decoder as the OBS filter.
RtAudio is permissively licensed; no RtAudio source is bundled.

    hyperdsp-audition --apis
    hyperdsp-audition --api pulse --list
    hyperdsp-audition --api pulse --play INPUT_ID OUTPUT_ID IR.wav 48000 2 10
    hyperdsp-audition --self-test

Use an API listed by the local build. Select explicit input/output IDs from
that API's device list. Use headphones, start with low hardware volume and
avoid microphone-to-speaker feedback. Playback lasts 1–300 seconds, mono or
stereo, with fixed 25% wet, 0.25 linear output gain and output clamp.
The callback counts xrun notifications; no file IO or preparation happens
inside it. No device opens unless --play is requested. No recording or
system audio configuration changes. Device enumeration and offline stereo
callback self-test passed; real hardware duplex playback is not qualified.

## Shared native PCM transport

The packaged miniaudio helper now uses 0.11.26 (see its pinned
provenance). Existing audition playback arguments are unchanged.
Optional clients can use `--list-inputs` to enumerate explicit
input identities and `--capture DEVICE` to receive mono 16 kHz
PCM16LE. Capture starts only with an explicitly selected device.
The stdout protocol begins with eight bytes `MQRPCM1\n`, followed by
records containing little-endian uint32 byte length, uint32 gap flag
(0 or 1), and 2–3200 bytes of complete PCM samples. The callback copies
into a bounded 31-record SPSC queue; overflow marks the next accepted
record as discontinuous. Pipe writes occur outside the callback.
The caller owns the child process and stops it by terminating/reaping
it. Device errors or reroutes fail rather than intentionally opening
another input. No recording file, default device, or network service.

Linux qualification used a disposable PipeWire/PulseAudio null sink
and its monitor, not a physical microphone. Explicit capture and
stereo playback both passed on the final CMake-built helper. The
earlier 0.11.26 upgrade passed all 118 configured HyperDSP tests;
the final two focused playback/capture CTest cases passed. Windows
and macOS capture still require actual device qualification.
