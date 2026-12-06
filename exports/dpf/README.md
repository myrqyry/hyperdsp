# HyperDSP Time — DPF export

Build independently of OBS using a local recursive DISTRHO/DPF checkout.
Tested DPF revision: `4238e1c7f0351bbe488d79f0899c540543ac7583`.
DPF is ISC-licensed; preserve its license and attribution with distributed builds.
No DPF source is vendored or downloaded by CMake.

    cmake -S exports/dpf -B build-dpf -DDPF_SOURCE_DIR=/absolute/path/to/DPF -DCMAKE_BUILD_TYPE=Release
    cmake --build build-dpf -j
    ctest --test-dir build-dpf --output-on-failure

Output in build-dpf/bin: LADSPA, LV2, CLAP and VST3 variants of HyperDSP Time.
Stereo only. Uses the same native TimeEffect implementation and parameter schema as
OBS (echo, ping-pong, chorus, flanger, vibrato, pitch and beat repeat).
Use the host's generic parameter interface. Tempo division follows valid host
BBT data where available, otherwise manual milliseconds; LADSPA has no host tempo.
No custom editor, modulation graph, plugin hosting or external OBS signal routes.
Only the LADSPA binary has been exercised by a host-side processing fixture;
other formats are build-qualified, not DAW-qualified. No binaries installed.
