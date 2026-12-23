#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace hyperdsp {

// Clean-room SP0256-style 12-pole (6-stage cascaded 2nd-order) LPC allophone synthesizer.
constexpr unsigned sp0256_rate = 10000;
constexpr unsigned sp0256_max_tokens = 128;
constexpr unsigned sp0256_max_ms = 9000;
constexpr size_t sp0256_max_script_bytes = 8192;

// One parsed allophone cue for the clean-room SP0256-style synthesizer.
struct Sp0256Cue {
    unsigned allophone_index = 0;
    double pitch_mult = 1.0; // Pitch multiplier: 0.5..2.0
    double dur_mult = 1.0;   // Duration multiplier: 0.25..4.0
};

// Global tuning controls for the clean-room SP0256-style synthesizer.
struct Sp0256Options {
    double base_pitch_hz = 115.0;  // Base F0 (50..320 Hz)
    double rate = 1.0;             // Clock/rate scale (0.5..2.0; >1 faster)
    double formant_shift = 1.0;    // Formant frequency multiplier before pole conversion (0.75..1.35)
    double bandwidth_scale = 1.0;  // Pole bandwidth scale (0.5..2.0; <1 sharper, >1 softer, r <= 0.990)
    double noise_level = 1.0;      // LFSR frication/aspiration excitation scale (0.25..2.0)
};

// Short original default allophone script ("READY PLAY").
std::string_view sp0256_default_script();

// Parse a readable allophone script into validated cues.
// Token syntax: TOKEN, TOKEN:pitch_mult(0.5-2.0), or TOKEN:pitch_mult(0.5-2.0):dur_mult(0.25-4.0).
// Optional key=value directives: pitch=<50..320>, rate=<0.5..2.0>, clock=<0.5..2.0>.
// Comments begin with '#'. Returns false and leaves out unchanged on error.
bool parse_sp0256_script(std::string_view script,
                         std::vector<Sp0256Cue>& out,
                         Sp0256Options& options_io,
                         std::string* error = nullptr);

// Render validated cues to mono PCM16 at sp0256_rate (10 kHz).
// Supports cooperative cancellation via keep_going(); leaves out unchanged on failure.
bool render_sp0256_cues(const std::vector<Sp0256Cue>& cues,
                        const Sp0256Options& options,
                        std::vector<int16_t>& out,
                        const std::function<bool()>& keep_going = {},
                        std::string* error = nullptr);

// Parse and render an SP0256-style allophone script in one call.
bool render_sp0256(std::string_view script,
                   const Sp0256Options& options,
                   std::vector<int16_t>& out,
                   const std::function<bool()>& keep_going = {},
                   std::string* error = nullptr);

} // namespace hyperdsp
