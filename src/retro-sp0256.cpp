#include "retro-sp0256.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <numbers>
#include <string>

namespace hyperdsp {
namespace {

constexpr double sample_period = 1.0 / double(sp0256_rate);
constexpr double nyquist_hz = double(sp0256_rate) * 0.5;
constexpr double min_pitch_hz = 50.0;
constexpr double max_pitch_hz = 320.0;
constexpr double min_rate = 0.5;
constexpr double max_rate = 2.0;
constexpr double min_pitch_mult = 0.5;
constexpr double max_pitch_mult = 2.0;
constexpr double min_dur_mult = 0.25;
constexpr double max_dur_mult = 4.0;
constexpr double max_pole_radius = 0.990; // Strictly < 1 for guaranteed stability
constexpr size_t kStages = 6;             // 6 cascaded 2nd-order sections = 12 poles

struct PolePair {
    double a1 = 0.0;
    double a2 = 0.0;
};

// Clean-room 2nd-order all-pole section coefficients derived from center frequency & bandwidth:
// H(z) = 1 / (1 + a1*z^-1 + a2*z^-2), where a1 = -2*r*cos(w), a2 = r^2.
constexpr PolePair make_pole_pair(double freq_hz, double bw_hz) {
    // Clamp safely inside (0, Nyquist) and ensure pole radius strictly < max_pole_radius.
    double f = freq_hz;
    if (f < 40.0) f = 40.0;
    if (f > nyquist_hz - 120.0) f = nyquist_hz - 120.0;
    double bw = bw_hz;
    if (bw < 35.0) bw = 35.0;
    if (bw > nyquist_hz * 0.5) bw = nyquist_hz * 0.5;
    double r = std::exp(-std::numbers::pi * bw * sample_period);
    if (r > max_pole_radius) r = max_pole_radius;
    const double w = 2.0 * std::numbers::pi * f * sample_period;
    return {-2.0 * r * std::cos(w), r * r};
}

// Runtime pole pair builder with std::clamp for safety.
PolePair pole_from_fb(double freq_hz, double bw_hz) {
    const double f = std::clamp(freq_hz, 40.0, nyquist_hz - 120.0);
    const double bw = std::clamp(bw_hz, 35.0, nyquist_hz * 0.5);
    const double r = std::min(max_pole_radius, std::exp(-std::numbers::pi * bw * sample_period));
    const double w = 2.0 * std::numbers::pi * f * sample_period;
    return {-2.0 * r * std::cos(w), r * r};
}

// Compute DC-normalized gain for one 2nd-order all-pole section (or bounded resonant gain).
double section_gain(const PolePair& p) {
    const double dc = 1.0 + p.a1 + p.a2;
    return std::clamp(std::abs(dc), 0.08, 2.0);
}

// Clean-room allophone table (original numeric definitions derived from published acoustic
// formant targets; zero ROM dumps or third-party coefficient tables).
struct AllophoneDef {
    const char* name;
    double dur_ms;
    std::array<double, kStages> freq; // 6 pole-pair center frequencies (Hz)
    std::array<double, kStages> bw;   // 6 pole-pair bandwidths (Hz)
    double amp;                       // 0..1 overall target gain
    double voice_mix;                 // 0..1 periodic glottal pulse fraction (remainder is LFSR noise)
    double closure;                   // 0..1 initial stop closure fraction for plosives/affricates
    bool is_pause;
};

constexpr std::array<AllophoneDef, 45> kAllophones = {{
    // Pauses / silence (PA1..PA5, SIL)
    {"PA1",  10.0, {500, 1500, 2500, 3300, 3900, 4400}, {180, 220, 260, 320, 380, 420}, 0.00, 0.00, 0.00, true},
    {"PA2",  30.0, {500, 1500, 2500, 3300, 3900, 4400}, {180, 220, 260, 320, 380, 420}, 0.00, 0.00, 0.00, true},
    {"PA3",  50.0, {500, 1500, 2500, 3300, 3900, 4400}, {180, 220, 260, 320, 380, 420}, 0.00, 0.00, 0.00, true},
    {"PA4", 100.0, {500, 1500, 2500, 3300, 3900, 4400}, {180, 220, 260, 320, 380, 420}, 0.00, 0.00, 0.00, true},
    {"PA5", 200.0, {500, 1500, 2500, 3300, 3900, 4400}, {180, 220, 260, 320, 380, 420}, 0.00, 0.00, 0.00, true},
    {"SIL",  80.0, {500, 1500, 2500, 3300, 3900, 4400}, {180, 220, 260, 320, 380, 420}, 0.00, 0.00, 0.00, true},

    // Vowels
    {"AA",  120.0, {720, 1130, 2490, 3380, 3980, 4520}, { 85, 110, 150, 220, 300, 360}, 0.95, 0.96, 0.00, false},
    {"AE",  115.0, {665, 1730, 2440, 3390, 4020, 4550}, { 85, 115, 155, 220, 300, 360}, 0.94, 0.96, 0.00, false},
    {"AH",   95.0, {610, 1210, 2410, 3360, 3950, 4500}, { 85, 110, 155, 220, 300, 360}, 0.90, 0.96, 0.00, false},
    {"AO",  120.0, {560,  870, 2400, 3320, 3920, 4480}, { 80, 105, 150, 220, 300, 360}, 0.95, 0.96, 0.00, false},
    {"AW",  140.0, {660, 1030, 2420, 3340, 3940, 4490}, { 85, 110, 155, 220, 300, 360}, 0.92, 0.96, 0.00, false},
    {"AY",  140.0, {680, 1510, 2550, 3420, 4040, 4560}, { 85, 115, 160, 225, 300, 360}, 0.92, 0.96, 0.00, false},
    {"EH",  100.0, {530, 1830, 2480, 3410, 4020, 4550}, { 80, 110, 155, 220, 300, 360}, 0.93, 0.96, 0.00, false},
    {"ER",  115.0, {485, 1350, 1700, 3290, 3920, 4480}, { 82, 110, 135, 220, 300, 360}, 0.90, 0.96, 0.00, false},
    {"EY",  125.0, {435, 2010, 2640, 3470, 4080, 4590}, { 78, 115, 160, 230, 310, 370}, 0.93, 0.96, 0.00, false},
    {"IH",   85.0, {400, 1950, 2550, 3440, 4050, 4560}, { 76, 110, 155, 225, 300, 360}, 0.89, 0.96, 0.00, false},
    {"IY",  115.0, {295, 2250, 2970, 3590, 4150, 4640}, { 72, 115, 170, 240, 320, 380}, 0.92, 0.96, 0.00, false},
    {"OW",  125.0, {455,  905, 2390, 3330, 3930, 4490}, { 80, 105, 150, 220, 300, 360}, 0.93, 0.96, 0.00, false},
    {"OY",  140.0, {505, 1370, 2470, 3380, 3990, 4530}, { 82, 110, 155, 220, 300, 360}, 0.92, 0.96, 0.00, false},
    {"UH",   85.0, {435, 1040, 2310, 3320, 3910, 4470}, { 80, 105, 150, 215, 295, 355}, 0.88, 0.96, 0.00, false},
    {"UW",  120.0, {315,  880, 2270, 3300, 3900, 4460}, { 74, 100, 145, 215, 295, 355}, 0.90, 0.96, 0.00, false},

    // Nasals
    {"MM",   80.0, {280, 1080, 2220, 3260, 3880, 4440}, { 75, 170, 220, 280, 340, 400}, 0.68, 0.97, 0.00, false},
    {"NN",   75.0, {285, 1510, 2450, 3320, 3920, 4480}, { 75, 175, 225, 280, 340, 400}, 0.68, 0.97, 0.00, false},
    {"NG",   85.0, {275, 1810, 2340, 3280, 3890, 4450}, { 78, 185, 230, 280, 340, 400}, 0.65, 0.97, 0.00, false},

    // Fricatives
    {"FF",   85.0, {440, 1480, 2650, 3620, 4180, 4660}, {180, 260, 300, 350, 390, 440}, 0.62, 0.00, 0.00, false},
    {"VV",   75.0, {330, 1360, 2460, 3440, 4040, 4560}, {130, 200, 240, 300, 360, 420}, 0.64, 0.62, 0.00, false},
    {"TH",   85.0, {420, 1660, 2760, 3680, 4220, 4680}, {175, 250, 300, 350, 390, 440}, 0.56, 0.00, 0.00, false},
    {"DH",   70.0, {340, 1550, 2540, 3480, 4060, 4580}, {130, 200, 240, 300, 360, 420}, 0.62, 0.66, 0.00, false},
    {"SS",  100.0, {420, 1860, 3220, 4050, 4420, 4760}, {210, 280, 320, 360, 400, 440}, 0.82, 0.00, 0.00, false},
    {"ZZ",   85.0, {340, 1760, 3080, 3940, 4340, 4720}, {140, 220, 260, 310, 360, 410}, 0.72, 0.54, 0.00, false},
    {"SH",  105.0, {390, 1980, 2720, 3560, 4140, 4640}, {190, 240, 280, 330, 380, 430}, 0.80, 0.00, 0.00, false},
    {"ZH",   85.0, {340, 1900, 2620, 3480, 4080, 4600}, {140, 200, 240, 290, 350, 410}, 0.70, 0.55, 0.00, false},
    {"HH",   65.0, {510, 1490, 2490, 3430, 4020, 4540}, {160, 220, 260, 310, 360, 420}, 0.55, 0.00, 0.00, false},

    // Plosives / stops
    {"PP",   75.0, {360, 1080, 2290, 3300, 3900, 4460}, {160, 220, 270, 330, 380, 430}, 0.72, 0.00, 0.55, false},
    {"BB",   70.0, {295, 1060, 2260, 3290, 3890, 4450}, {110, 170, 220, 280, 340, 400}, 0.70, 0.68, 0.45, false},
    {"TT",   75.0, {390, 1780, 2780, 3760, 4260, 4700}, {160, 220, 280, 340, 390, 440}, 0.78, 0.00, 0.52, false},
    {"DD",   70.0, {310, 1720, 2650, 3590, 4140, 4640}, {115, 175, 225, 285, 345, 405}, 0.72, 0.68, 0.42, false},
    {"KK",   80.0, {365, 1480, 2390, 3390, 3980, 4520}, {160, 220, 270, 330, 380, 430}, 0.75, 0.00, 0.56, false},
    {"GG",   72.0, {305, 1510, 2320, 3340, 3940, 4490}, {115, 175, 225, 285, 345, 405}, 0.70, 0.66, 0.45, false},

    // Affricates
    {"CH",  105.0, {380, 1960, 2740, 3660, 4200, 4680}, {175, 230, 280, 340, 390, 440}, 0.80, 0.00, 0.35, false},
    {"JH",   95.0, {335, 1880, 2620, 3540, 4110, 4620}, {135, 195, 240, 295, 355, 415}, 0.74, 0.54, 0.30, false},

    // Liquids and glides
    {"LL",   75.0, {360, 1120, 2570, 3410, 4010, 4540}, { 80, 120, 170, 230, 300, 360}, 0.84, 0.96, 0.00, false},
    {"RR",   75.0, {420, 1320, 1680, 3310, 3930, 4490}, { 82, 115, 145, 220, 300, 360}, 0.84, 0.96, 0.00, false},
    {"WW",   75.0, {310,  760, 2260, 3290, 3890, 4450}, { 78, 105, 155, 220, 295, 355}, 0.82, 0.96, 0.00, false},
    {"YY",   75.0, {290, 2170, 2870, 3530, 4110, 4610}, { 76, 115, 165, 235, 310, 370}, 0.82, 0.96, 0.00, false},
}};

// Compile-time check that every pole pair in our static table stays well inside the unit circle.
constexpr bool verify_table_stability() {
    for (const auto& ph : kAllophones) {
        for (size_t s = 0; s < kStages; ++s) {
            const PolePair p = make_pole_pair(ph.freq[s], ph.bw[s]);
            if (p.a2 >= max_pole_radius * max_pole_radius + 1e-12) return false;
            if (1.0 + p.a1 + p.a2 <= 0.0) return false;
            if (1.0 - p.a1 + p.a2 <= 0.0) return false;
        }
    }
    return true;
}
static_assert(verify_table_stability(), "SP0256-style LPC poles must stay strictly inside unit circle");

void set_error(std::string* error, std::string message) {
    if (error) *error = std::move(message);
}

std::string_view trim(std::string_view s) {
    const auto first = s.find_first_not_of(" \t\r\n");
    if (first == std::string_view::npos) return {};
    const auto last = s.find_last_not_of(" \t\r\n");
    return s.substr(first, last - first + 1);
}

std::string uppercase(std::string_view s) {
    std::string out(s);
    for (char& ch : out) ch = char(std::toupper(static_cast<unsigned char>(ch)));
    return out;
}

std::string lowercase(std::string_view s) {
    std::string out(s);
    for (char& ch : out) ch = char(std::tolower(static_cast<unsigned char>(ch)));
    return out;
}

bool parse_double(std::string_view token, double& value) {
    if (token.empty()) return false;
    std::string copy(token);
    char* end = nullptr;
    value = std::strtod(copy.c_str(), &end);
    return end == copy.c_str() + copy.size() && std::isfinite(value);
}

bool find_allophone(std::string_view name, unsigned& index) {
    for (size_t i = 0; i < kAllophones.size(); ++i) {
        if (name == kAllophones[i].name) {
            index = unsigned(i);
            return true;
        }
    }
    return false;
}

bool validate_options(const Sp0256Options& opts, std::string* error) {
    if (!std::isfinite(opts.base_pitch_hz) ||
        opts.base_pitch_hz < min_pitch_hz || opts.base_pitch_hz > max_pitch_hz) {
        set_error(error, "SP0256 base pitch out of range (50-320 Hz)");
        return false;
    }
    if (!std::isfinite(opts.rate) || opts.rate < min_rate || opts.rate > max_rate) {
        set_error(error, "SP0256 rate out of range (0.5-2.0)");
        return false;
    }
    if (!std::isfinite(opts.formant_shift) || opts.formant_shift < 0.75 || opts.formant_shift > 1.35) {
        set_error(error, "SP0256 formant_shift out of range (0.75-1.35)");
        return false;
    }
    if (!std::isfinite(opts.bandwidth_scale) || opts.bandwidth_scale < 0.5 || opts.bandwidth_scale > 2.0) {
        set_error(error, "SP0256 bandwidth_scale out of range (0.5-2.0)");
        return false;
    }
    if (!std::isfinite(opts.noise_level) || opts.noise_level < 0.25 || opts.noise_level > 2.0) {
        set_error(error, "SP0256 noise_level out of range (0.25-2.0)");
        return false;
    }
    return true;
}

struct AllPoleStage {
    double y1 = 0.0;
    double y2 = 0.0;

    double step(double x, double a1, double a2) {
        const double y = x - a1 * y1 - a2 * y2;
        y2 = y1;
        y1 = y;
        return y;
    }
};

} // namespace

std::string_view sp0256_default_script() {
    // Short original retro arcade phrase ("READY PLAY").
    return "RR EH DD YY PA3 PP LL EY PA2";
}

bool parse_sp0256_script(std::string_view script,
                         std::vector<Sp0256Cue>& out,
                         Sp0256Options& options_io,
                         std::string* error) {
    if (script.empty() || script.size() > sp0256_max_script_bytes) {
        set_error(error, "SP0256 script must be 1-" + std::to_string(sp0256_max_script_bytes) + " bytes");
        return false;
    }

    Sp0256Options opts = options_io;
    if (!validate_options(opts, error)) return false;

    std::vector<Sp0256Cue> parsed;
    double total_ms = 0.0;
    size_t line_no = 0;

    while (!script.empty()) {
        ++line_no;
        const auto nl = script.find('\n');
        auto line = script.substr(0, nl);
        script = (nl == std::string_view::npos) ? std::string_view{} : script.substr(nl + 1);

        const auto hash = line.find('#');
        if (hash != std::string_view::npos) line = line.substr(0, hash);
        line = trim(line);
        if (line.empty()) continue;

        while (!line.empty()) {
            const auto ws = line.find_first_of(" \t\r,;");
            const auto raw_tok = line.substr(0, ws);
            line = (ws == std::string_view::npos) ? std::string_view{} : trim(line.substr(ws + 1));
            if (raw_tok.empty()) continue;

            // Optional inline key=value tuning directives.
            const auto eq = raw_tok.find('=');
            if (eq != std::string_view::npos) {
                if (eq == 0 || eq + 1 >= raw_tok.size()) {
                    set_error(error, "Line " + std::to_string(line_no) + ": malformed directive");
                    return false;
                }
                const std::string key = lowercase(raw_tok.substr(0, eq));
                double val = 0.0;
                if (!parse_double(raw_tok.substr(eq + 1), val)) {
                    set_error(error, "Line " + std::to_string(line_no) + ": invalid numeric value for '" + key + "'");
                    return false;
                }
                if (key == "pitch") {
                    if (val < min_pitch_hz || val > max_pitch_hz) {
                        set_error(error, "SP0256 pitch must be 50-320 Hz");
                        return false;
                    }
                    opts.base_pitch_hz = val;
                } else if (key == "rate" || key == "clock") {
                    if (val < min_rate || val > max_rate) {
                        set_error(error, "SP0256 rate/clock must be 0.5-2.0");
                        return false;
                    }
                    opts.rate = val;
                } else {
                    set_error(error, "Line " + std::to_string(line_no) + ": unknown directive '" + key + "'");
                    return false;
                }
                continue;
            }

            if (parsed.size() >= sp0256_max_tokens) {
                set_error(error, "SP0256 script exceeds maximum of " + std::to_string(sp0256_max_tokens) + " tokens");
                return false;
            }

            // Split TOKEN[:pitch_mult[:dur_mult]].
            std::string_view part_tok = raw_tok;
            std::string_view part_pitch;
            std::string_view part_dur;
            const auto c1 = raw_tok.find(':');
            if (c1 != std::string_view::npos) {
                part_tok = raw_tok.substr(0, c1);
                const auto rest = raw_tok.substr(c1 + 1);
                const auto c2 = rest.find(':');
                if (c2 == std::string_view::npos) {
                    part_pitch = rest;
                } else {
                    part_pitch = rest.substr(0, c2);
                    part_dur = rest.substr(c2 + 1);
                    if (part_dur.find(':') != std::string_view::npos) {
                        set_error(error, "Line " + std::to_string(line_no) + ": too many fields in token");
                        return false;
                    }
                }
            }

            const std::string uname = uppercase(part_tok);
            unsigned a_idx = 0;
            if (!find_allophone(uname, a_idx)) {
                set_error(error, "Line " + std::to_string(line_no) + ": unknown allophone '" + uname + "' (try e.g. RR EH DD YY PA3 PP LL EY; PA1-PA5/SIL, vowels AA-UW, MM/NN/NG, fricatives FF-HH, stops PP-GG, CH/JH, LL/RR/WW/YY)");
                return false;
            }

            Sp0256Cue cue{};
            cue.allophone_index = a_idx;
            cue.pitch_mult = 1.0;
            cue.dur_mult = 1.0;

            if (!part_pitch.empty()) {
                double pm = 1.0;
                if (!parse_double(part_pitch, pm) || pm < min_pitch_mult || pm > max_pitch_mult) {
                    set_error(error, "Line " + std::to_string(line_no) + ": pitch multiplier must be 0.5-2.0");
                    return false;
                }
                cue.pitch_mult = pm;
            }
            if (!part_dur.empty()) {
                double dm = 1.0;
                if (!parse_double(part_dur, dm) || dm < min_dur_mult || dm > max_dur_mult) {
                    set_error(error, "Line " + std::to_string(line_no) + ": duration multiplier must be 0.25-4.0");
                    return false;
                }
                cue.dur_mult = dm;
            }

            total_ms += (kAllophones[a_idx].dur_ms * cue.dur_mult) / opts.rate;
            if (total_ms > double(sp0256_max_ms)) {
                set_error(error, "SP0256 script exceeds maximum duration of " + std::to_string(sp0256_max_ms) + " ms");
                return false;
            }
            parsed.push_back(cue);
        }
    }

    if (parsed.empty()) {
        set_error(error, "SP0256 script contains no allophones");
        return false;
    }

    options_io = opts;
    out = std::move(parsed);
    return true;
}

bool render_sp0256_cues(const std::vector<Sp0256Cue>& cues,
                        const Sp0256Options& options,
                        std::vector<int16_t>& out,
                        const std::function<bool()>& keep_going,
                        std::string* error) {
    auto cancelled = [&] { return keep_going && !keep_going(); };
    if (cancelled()) {
        set_error(error, "Cancelled");
        return false;
    }
    if (!validate_options(options, error)) return false;
    if (cues.empty() || cues.size() > sp0256_max_tokens) {
        set_error(error, "SP0256 cue count must be 1-" + std::to_string(sp0256_max_tokens));
        return false;
    }

    double total_ms = 0.0;
    for (const Sp0256Cue& cue : cues) {
        if (cue.allophone_index >= kAllophones.size() ||
            !std::isfinite(cue.pitch_mult) ||
            cue.pitch_mult < min_pitch_mult || cue.pitch_mult > max_pitch_mult ||
            !std::isfinite(cue.dur_mult) ||
            cue.dur_mult < min_dur_mult || cue.dur_mult > max_dur_mult) {
            set_error(error, "Invalid SP0256 cue parameter");
            return false;
        }
        total_ms += (kAllophones[cue.allophone_index].dur_ms * cue.dur_mult) / options.rate;
        if (total_ms > double(sp0256_max_ms)) {
            set_error(error, "Total duration exceeds " + std::to_string(sp0256_max_ms) + " ms");
            return false;
        }
    }

    // Build initial 12-pole LPC cascade state from the first allophone.
    std::array<AllPoleStage, kStages> stages{};
    std::array<PolePair, kStages> cur_poles{};
    const AllophoneDef& first = kAllophones[cues.front().allophone_index];
    for (size_t s = 0; s < kStages; ++s) {
        cur_poles[s] = pole_from_fb(first.freq[s] * options.formant_shift,
                                    first.bw[s] * options.bandwidth_scale);
    }

    double cur_amp = first.is_pause ? 0.0 : first.amp;
    double cur_voice_mix = first.is_pause ? 0.0 : first.voice_mix;
    double cur_period = double(sp0256_rate) / std::clamp(options.base_pitch_hz * cues.front().pitch_mult, min_pitch_hz, max_pitch_hz);

    // Smooth per-sample coefficient interpolation rates at 10 kHz.
    const double alpha_coeff = 1.0 - std::exp(-sample_period / 0.012); // ~12 ms LPC frame blend
    const double alpha_amp   = 1.0 - std::exp(-sample_period / 0.007); // ~7 ms amplitude glide
    const double alpha_pitch = 1.0 - std::exp(-sample_period / 0.016); // ~16 ms pitch glide

    // Deterministic 16-bit LFSR noise source for unvoiced excitation.
    uint32_t lfsr = 0x0256a12du;
    double pitch_phase = 0.0;
    double prev_out = 0.0;

    std::vector<double> samples;
    samples.reserve(size_t(total_ms * double(sp0256_rate) / 1000.0) + 16);

    double elapsed_ms = 0.0;
    for (size_t idx = 0; idx < cues.size(); ++idx) {
        const Sp0256Cue& cue = cues[idx];
        const AllophoneDef& ph = kAllophones[cue.allophone_index];
        const double cue_ms = (ph.dur_ms * cue.dur_mult) / options.rate;
        elapsed_ms += cue_ms;
        const size_t end_sample = size_t(std::llround(elapsed_ms * double(sp0256_rate) / 1000.0));
        if (end_sample <= samples.size()) continue;

        const size_t count = end_sample - samples.size();
        const double target_hz = std::clamp(options.base_pitch_hz * cue.pitch_mult, min_pitch_hz, max_pitch_hz);
        const double target_period = double(sp0256_rate) / target_hz;
        std::array<PolePair, kStages> target_poles{};
        for (size_t s = 0; s < kStages; ++s) {
            target_poles[s] = pole_from_fb(ph.freq[s] * options.formant_shift,
                                           ph.bw[s] * options.bandwidth_scale);
        }
        const size_t closure_samples = size_t(double(count) * ph.closure);

        for (size_t i = 0; i < count; ++i) {
            if ((i & 255) == 0 && cancelled()) {
                set_error(error, "Cancelled");
                return false;
            }

            // Smoothly interpolate LPC all-pole coefficients and pitch period per sample.
            for (size_t s = 0; s < kStages; ++s) {
                cur_poles[s].a1 += alpha_coeff * (target_poles[s].a1 - cur_poles[s].a1);
                cur_poles[s].a2 += alpha_coeff * (target_poles[s].a2 - cur_poles[s].a2);
                // Enforce Schur stability triangle strictly after interpolation.
                const double a2_clamped = std::clamp(cur_poles[s].a2, 0.0, max_pole_radius * max_pole_radius);
                const double max_a1 = (1.0 + a2_clamped) * 0.998;
                cur_poles[s].a2 = a2_clamped;
                cur_poles[s].a1 = std::clamp(cur_poles[s].a1, -max_a1, max_a1);
            }
            cur_period += alpha_pitch * (target_period - cur_period);

            double t_amp = ph.is_pause ? 0.0 : ph.amp;
            double t_vmix = ph.is_pause ? 0.0 : ph.voice_mix;

            // Plosive stop closure followed by crisp release burst.
            if (ph.closure > 0.0) {
                if (i < closure_samples) {
                    t_amp *= 0.08;
                } else {
                    const double rel = double(i - closure_samples) / double(std::max<size_t>(1, count - closure_samples));
                    const double burst = std::exp(-rel * 4.5);
                    t_amp *= (0.45 + 0.95 * burst);
                    if (rel < 0.25) t_vmix *= 0.2;
                }
            }

            cur_amp += alpha_amp * (t_amp - cur_amp);
            cur_voice_mix += alpha_amp * (t_vmix - cur_voice_mix);

            // Periodic glottal impulse/pulse excitation (pitch period in samples).
            double voiced = 0.0;
            pitch_phase += 1.0;
            if (pitch_phase >= cur_period) {
                pitch_phase -= cur_period;
                voiced = 1.0;
            } else if (pitch_phase < 1.5) {
                // Soft secondary pulse tail for fuller classic chip glottal spectrum.
                voiced = -0.35;
            }

            // Pseudo-random LFSR noise excitation.
            const uint32_t bit = ((lfsr >> 0) ^ (lfsr >> 2) ^ (lfsr >> 3) ^ (lfsr >> 5)) & 1u;
            lfsr = (lfsr >> 1) | (bit << 15);
            const double noise = ((lfsr & 1u) ? 1.0 : -1.0) * 0.28 * options.noise_level;

            double sig = cur_amp * (cur_voice_mix * voiced + (1.0 - cur_voice_mix) * noise);

            // 6-stage cascaded 2nd-order all-pole LPC filter (12 poles total).
            for (size_t s = 0; s < kStages; ++s) {
                sig *= section_gain(cur_poles[s]);
                sig = stages[s].step(sig, cur_poles[s].a1, cur_poles[s].a2);
            }

            // Mild first-difference pre-emphasis/lip radiation at output.
            const double out_s = sig - 0.80 * prev_out;
            prev_out = sig;
            if (!std::isfinite(out_s)) {
                set_error(error, "Non-finite sample generated");
                return false;
            }
            samples.push_back(out_s);
        }
    }

    if (samples.empty()) {
        set_error(error, "Empty output");
        return false;
    }

    // 5 ms fade envelope + peak normalization.
    double peak = 0.0;
    const size_t fade = std::min<size_t>(sp0256_rate / 200, samples.size() / 2);
    for (size_t i = 0; i < samples.size(); ++i) {
        if ((i & 255) == 0 && cancelled()) {
            set_error(error, "Cancelled");
            return false;
        }
        double env = 1.0;
        if (fade > 0) {
            env = std::min({1.0, double(i) / double(fade), double(samples.size() - 1 - i) / double(fade)});
        }
        samples[i] *= env;
        if (!std::isfinite(samples[i])) {
            set_error(error, "Non-finite sample generated");
            return false;
        }
        peak = std::max(peak, std::abs(samples[i]));
    }

    std::vector<int16_t> candidate(samples.size(), 0);
    if (peak > 1e-8) {
        const double gain = 0.8 / peak;
        for (size_t i = 0; i < samples.size(); ++i) {
            if ((i & 255) == 0 && cancelled()) {
                set_error(error, "Cancelled");
                return false;
            }
            const double scaled = std::clamp(samples[i] * gain * 32767.0, -32767.0, 32767.0);
            candidate[i] = int16_t(std::lround(scaled));
        }
    }

    if (cancelled()) {
        set_error(error, "Cancelled");
        return false;
    }
    out = std::move(candidate);
    return true;
}

bool render_sp0256(std::string_view script,
                   const Sp0256Options& options,
                   std::vector<int16_t>& out,
                   const std::function<bool()>& keep_going,
                   std::string* error) {
    std::vector<Sp0256Cue> cues;
    Sp0256Options parsed_opts = options;
    if (!parse_sp0256_script(script, cues, parsed_opts, error)) return false;
    return render_sp0256_cues(cues, parsed_opts, out, keep_going, error);
}

} // namespace hyperdsp
