#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace hyperdsp {

// Clean-room SC-01-style analog formant synthesizer native sample rate.
constexpr unsigned sc01_rate = 10000;
constexpr unsigned sc01_max_tokens = 128;
constexpr unsigned sc01_max_ms = 9000;
constexpr size_t sc01_max_script_bytes = 8192;

// One parsed phoneme cue for the clean-room SC-01-style synthesizer.
struct Sc01Cue {
    unsigned phoneme_index = 0;
    int inflection = 1;      // 2-bit-style pitch step: 0..3
    double dur_mult = 1.0;   // duration multiplier: 0.25..4.0
};

// Optional global controls matching SC-01-style clock/pitch tuning.
struct Sc01Options {
    double base_pitch_hz = 110.0;    // Base F0 for inflection step 1 (50..320 Hz)
    double rate = 1.0;               // Clock/rate scale (0.5..2.0; >1 faster & slightly higher formants)
    int default_inflection = 1;      // Default 2-bit inflection step (0..3) when omitted on a token
    double formant_shift = 1.0;      // Extra formant frequency multiplier (0.75..1.35, clamped below Nyquist)
    double smooth = 1.0;             // RC transition smoothing time-constant scale (0.25..2.5)
    double inflection_depth = 1.0;   // Pitch inflection step spread scale around 1.0 (0.0..2.0)
};

// Short original default phoneme script ("HELLO ROBOT" with stepped inflection).
std::string_view sc01_default_script();

// Parse a readable phoneme script into validated cues.
// Token syntax: TOKEN, TOKEN:inflection(0-3), or TOKEN:inflection(0-3):dur_mult(0.25-4.0).
// Optional key=value tokens: pitch=<50..320>, rate=<0.5..2.0>, clock=<0.5..2.0>, infl=<0..3>.
// Comments begin with '#'. Returns false and leaves out unchanged on error.
bool parse_sc01_script(std::string_view script,
                       std::vector<Sc01Cue>& out,
                       Sc01Options& options_io,
                       std::string* error = nullptr);

// Render validated cues to mono PCM16 at sc01_rate (10 kHz).
// Supports cooperative cancellation via keep_going(); leaves out unchanged on failure.
bool render_sc01_cues(const std::vector<Sc01Cue>& cues,
                      const Sc01Options& options,
                      std::vector<int16_t>& out,
                      const std::function<bool()>& keep_going = {},
                      std::string* error = nullptr);

// Parse and render an SC-01-style phoneme script in one call.
bool render_sc01(std::string_view script,
                 const Sc01Options& options,
                 std::vector<int16_t>& out,
                 const std::function<bool()>& keep_going = {},
                 std::string* error = nullptr);

} // namespace hyperdsp
