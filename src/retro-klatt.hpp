#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace hyperdsp {

// Classic Klatt (1980) JASA cascade/parallel formant synthesizer rate.
constexpr unsigned klatt_rate = 10000;
constexpr unsigned klatt_max_frames = 256;
constexpr unsigned klatt_max_ms = 9000;
constexpr size_t klatt_max_script_bytes = 32768;

// One control frame for the clean-room Klatt-80 cascade/parallel model.
// Frequencies are in Hz, bandwidths in Hz, and source/branch amplitudes in dB.
struct KlattFrame {
    double duration_ms = 50.0;
    double f0 = 0.0;
    double av = 0.0;
    double avs = 0.0;
    double ah = 0.0;
    double af = 0.0;
    double ab = 0.0;
    double f1 = 500.0;
    double f2 = 1500.0;
    double f3 = 2500.0;
    double f4 = 3300.0;
    double f5 = 3750.0;
    double f6 = 4900.0;
    double b1 = 60.0;
    double b2 = 90.0;
    double b3 = 150.0;
    double b4 = 200.0;
    double b5 = 200.0;
    double b6 = 450.0;
    double a1 = 0.0;
    double a2 = 0.0;
    double a3 = 0.0;
    double a4 = 0.0;
    double a5 = 0.0;
    double a6 = 0.0;
    double fnz = 250.0;
    double bnz = 100.0;
    double fnp = 250.0;
    double bnp = 100.0;
    int sw = 0; // 0 = cascade vocal tract, 1 = parallel vocal tract
};

// Optional global user-tweakable overrides for the clean-room Klatt-80 engine.
// Neutral defaults are a strict no-op relative to the raw frame script.
struct KlattOptions {
    int mode = -1;               // -1 = follow script sw, 0 = force cascade, 1 = force all-parallel
    double pitch_scale = 1.0;    // Multiplier for non-zero f0 (0.5..2.0, clamped to 40..500 Hz)
    double rate = 1.0;           // Playback/frame rate scale (0.5..2.0; >1 faster)
    double breathiness_db = 0.0; // Aspiration (ah) dB offset (-20..+20, clamped to 0..80 dB)
};

// Short original default frame sequence (fricative + vowel glide + nasal).
std::string_view klatt_default_script();

// Built-in example presets for quick experimentation (count >= 1).
constexpr size_t klatt_preset_count = 3;
const char* klatt_preset_label(size_t index);
std::string_view klatt_preset_script(size_t index);

// Parse a line-oriented key=value frame script into validated frames.
bool parse_klatt80_script(std::string_view script,
                          std::vector<KlattFrame>& out,
                          std::string* error = nullptr);

// Render validated frames to mono PCM16 at klatt_rate (10 kHz).
// Supports cooperative cancellation via keep_going(); leaves out unchanged on failure.
bool render_klatt80_frames(const std::vector<KlattFrame>& frames,
                           std::vector<int16_t>& out,
                           const std::function<bool()>& keep_going = {},
                           std::string* error = nullptr);

bool render_klatt80_frames(const std::vector<KlattFrame>& frames,
                           const KlattOptions& options,
                           std::vector<int16_t>& out,
                           const std::function<bool()>& keep_going = {},
                           std::string* error = nullptr);

// Parse and render a Klatt-80 frame script in one call.
bool render_klatt80(std::string_view script,
                    std::vector<int16_t>& out,
                    const std::function<bool()>& keep_going = {},
                    std::string* error = nullptr);

bool render_klatt80(std::string_view script,
                    const KlattOptions& options,
                    std::vector<int16_t>& out,
                    const std::function<bool()>& keep_going = {},
                    std::string* error = nullptr);

} // namespace hyperdsp
