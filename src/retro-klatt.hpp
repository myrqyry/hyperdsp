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

// Short original default frame sequence (fricative + vowel glide + nasal).
std::string_view klatt_default_script();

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

// Parse and render a Klatt-80 frame script in one call.
bool render_klatt80(std::string_view script,
                    std::vector<int16_t>& out,
                    const std::function<bool()>& keep_going = {},
                    std::string* error = nullptr);

} // namespace hyperdsp
