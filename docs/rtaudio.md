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
