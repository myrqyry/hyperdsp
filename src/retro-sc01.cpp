#include "retro-sc01.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <numbers>
#include <string>

namespace hyperdsp {
namespace {

constexpr double sample_period = 1.0 / double(sc01_rate);
constexpr double nyquist_hz = double(sc01_rate) * 0.5;
constexpr double min_pitch_hz = 50.0;
constexpr double max_pitch_hz = 320.0;
constexpr double min_rate = 0.5;
constexpr double max_rate = 2.0;
constexpr double min_dur_mult = 0.25;
constexpr double max_dur_mult = 4.0;

// Clean-room phoneme target table (original numeric parameters; not from any ROM dump).
struct PhonemeDef {
    const char* name;
    double dur_ms;
    double f1, b1;
    double f2, b2;
    double f3, b3;
    double f4, b4;
    double voice_amp;   // 0..1 glottal sawtooth excitation
    double noise_amp;   // 0..1 clocked frication noise
    double asp_amp;     // 0..1 aspiration noise through formant bank
    double nasal_amp;   // 0..1 nasal pole/zero branch blend
    double closure;     // 0..1 initial stop closure fraction (for plosives)
    bool is_pause;
};

// Original acoustic approximations of English phoneme classes for an analog
// 4-formant SC-01-style vocal tract model.
constexpr std::array<PhonemeDef, 43> kPhonemes = {{
    // Vowels
    {"AA", 120.0,  710.0,  75.0, 1140.0,  95.0, 2480.0, 140.0, 3400.0, 210.0, 1.00, 0.00, 0.03, 0.00, 0.00, false},
    {"AE", 115.0,  660.0,  75.0, 1720.0, 100.0, 2450.0, 140.0, 3400.0, 210.0, 1.00, 0.00, 0.03, 0.00, 0.00, false},
    {"AH",  95.0,  620.0,  75.0, 1220.0,  95.0, 2420.0, 140.0, 3380.0, 210.0, 0.95, 0.00, 0.03, 0.00, 0.00, false},
    {"AO", 120.0,  560.0,  75.0,  880.0,  90.0, 2420.0, 140.0, 3350.0, 210.0, 1.00, 0.00, 0.03, 0.00, 0.00, false},
    {"AW", 145.0,  670.0,  80.0, 1040.0,  95.0, 2440.0, 140.0, 3350.0, 210.0, 0.98, 0.00, 0.03, 0.00, 0.00, false},
    {"AY", 145.0,  690.0,  80.0, 1520.0, 105.0, 2560.0, 150.0, 3420.0, 210.0, 0.98, 0.00, 0.03, 0.00, 0.00, false},
    {"EH", 100.0,  530.0,  70.0, 1840.0, 100.0, 2480.0, 145.0, 3420.0, 210.0, 0.98, 0.00, 0.03, 0.00, 0.00, false},
    {"ER", 115.0,  490.0,  75.0, 1360.0,  95.0, 1710.0, 120.0, 3300.0, 200.0, 0.95, 0.00, 0.03, 0.00, 0.00, false},
    {"EY", 130.0,  440.0,  68.0, 2020.0, 105.0, 2650.0, 150.0, 3480.0, 220.0, 0.98, 0.00, 0.03, 0.00, 0.00, false},
    {"IH",  85.0,  400.0,  65.0, 1960.0, 100.0, 2560.0, 145.0, 3450.0, 215.0, 0.95, 0.00, 0.03, 0.00, 0.00, false},
    {"IY", 115.0,  295.0,  60.0, 2260.0, 105.0, 2980.0, 160.0, 3600.0, 225.0, 0.98, 0.00, 0.03, 0.00, 0.00, false},
    {"OW", 130.0,  460.0,  70.0,  910.0,  90.0, 2410.0, 140.0, 3350.0, 210.0, 0.98, 0.00, 0.03, 0.00, 0.00, false},
    {"OY", 145.0,  510.0,  75.0, 1380.0, 100.0, 2480.0, 145.0, 3400.0, 210.0, 0.98, 0.00, 0.03, 0.00, 0.00, false},
    {"UH",  85.0,  440.0,  70.0, 1050.0,  90.0, 2320.0, 135.0, 3340.0, 205.0, 0.94, 0.00, 0.03, 0.00, 0.00, false},
    {"UW", 120.0,  315.0,  62.0,  890.0,  88.0, 2280.0, 135.0, 3320.0, 205.0, 0.96, 0.00, 0.03, 0.00, 0.00, false},

    // Nasals
    {"M",   80.0,  280.0,  60.0, 1100.0, 120.0, 2250.0, 160.0, 3300.0, 220.0, 0.72, 0.00, 0.02, 0.85, 0.00, false},
    {"N",   75.0,  285.0,  60.0, 1520.0, 120.0, 2480.0, 160.0, 3350.0, 220.0, 0.72, 0.00, 0.02, 0.88, 0.00, false},
    {"NG",  85.0,  275.0,  62.0, 1820.0, 130.0, 2350.0, 160.0, 3300.0, 220.0, 0.70, 0.00, 0.02, 0.92, 0.00, false},

    // Fricatives
    {"F",   85.0,  420.0, 140.0, 1450.0, 200.0, 2600.0, 240.0, 3650.0, 300.0, 0.00, 0.62, 0.12, 0.00, 0.00, false},
    {"V",   75.0,  330.0, 110.0, 1350.0, 160.0, 2450.0, 200.0, 3450.0, 260.0, 0.58, 0.34, 0.06, 0.00, 0.00, false},
    {"TH",  85.0,  400.0, 130.0, 1650.0, 200.0, 2750.0, 250.0, 3700.0, 300.0, 0.00, 0.55, 0.10, 0.00, 0.00, false},
    {"DH",  70.0,  340.0, 110.0, 1560.0, 160.0, 2550.0, 200.0, 3500.0, 260.0, 0.60, 0.28, 0.05, 0.00, 0.00, false},
    {"S",  100.0,  390.0, 150.0, 1820.0, 210.0, 3150.0, 260.0, 4150.0, 310.0, 0.00, 0.92, 0.14, 0.00, 0.00, false},
    {"Z",   85.0,  330.0, 120.0, 1750.0, 170.0, 3020.0, 220.0, 4000.0, 280.0, 0.55, 0.55, 0.06, 0.00, 0.00, false},
    {"SH", 105.0,  380.0, 140.0, 1980.0, 190.0, 2680.0, 220.0, 3600.0, 280.0, 0.00, 0.88, 0.16, 0.00, 0.00, false},
    {"ZH",  85.0,  340.0, 120.0, 1900.0, 160.0, 2600.0, 200.0, 3500.0, 260.0, 0.56, 0.52, 0.08, 0.00, 0.00, false},
    {"HH",  65.0,  520.0, 130.0, 1500.0, 180.0, 2500.0, 220.0, 3450.0, 260.0, 0.00, 0.18, 0.68, 0.00, 0.00, false},

    // Plosives / stops
    {"P",   75.0,  350.0, 120.0, 1080.0, 160.0, 2280.0, 210.0, 3300.0, 260.0, 0.00, 0.72, 0.25, 0.00, 0.55, false},
    {"B",   70.0,  290.0,  90.0, 1060.0, 130.0, 2260.0, 180.0, 3300.0, 230.0, 0.58, 0.26, 0.06, 0.00, 0.45, false},
    {"T",   75.0,  380.0, 120.0, 1780.0, 170.0, 2760.0, 220.0, 3780.0, 280.0, 0.00, 0.80, 0.24, 0.00, 0.52, false},
    {"D",   70.0,  310.0,  95.0, 1720.0, 135.0, 2650.0, 185.0, 3600.0, 240.0, 0.60, 0.30, 0.06, 0.00, 0.42, false},
    {"K",   80.0,  360.0, 120.0, 1480.0, 170.0, 2380.0, 210.0, 3400.0, 260.0, 0.00, 0.74, 0.26, 0.00, 0.56, false},
    {"G",   72.0,  300.0,  95.0, 1520.0, 135.0, 2320.0, 185.0, 3350.0, 240.0, 0.58, 0.28, 0.06, 0.00, 0.45, false},

    // Affricates
    {"CH", 105.0,  370.0, 130.0, 1960.0, 180.0, 2720.0, 220.0, 3680.0, 280.0, 0.00, 0.88, 0.18, 0.00, 0.35, false},
    {"JH",  95.0,  330.0, 110.0, 1880.0, 155.0, 2620.0, 195.0, 3550.0, 250.0, 0.55, 0.56, 0.08, 0.00, 0.30, false},

    // Liquids and glides
    {"L",   75.0,  360.0,  70.0, 1120.0, 100.0, 2580.0, 155.0, 3420.0, 215.0, 0.88, 0.00, 0.02, 0.00, 0.00, false},
    {"R",   75.0,  420.0,  72.0, 1320.0,  95.0, 1680.0, 125.0, 3320.0, 210.0, 0.88, 0.00, 0.02, 0.00, 0.00, false},
    {"W",   75.0,  310.0,  65.0,  760.0,  85.0, 2260.0, 140.0, 3300.0, 210.0, 0.86, 0.00, 0.02, 0.00, 0.00, false},
    {"Y",   75.0,  290.0,  62.0, 2180.0, 105.0, 2880.0, 160.0, 3540.0, 220.0, 0.86, 0.00, 0.02, 0.00, 0.00, false},

    // Pauses / silence
    {"PA0", 40.0,  500.0, 100.0, 1500.0, 150.0, 2500.0, 200.0, 3400.0, 250.0, 0.00, 0.00, 0.00, 0.00, 0.00, true},
    {"PA1", 80.0,  500.0, 100.0, 1500.0, 150.0, 2500.0, 200.0, 3400.0, 250.0, 0.00, 0.00, 0.00, 0.00, 0.00, true},
    {"PA2",160.0,  500.0, 100.0, 1500.0, 150.0, 2500.0, 200.0, 3400.0, 250.0, 0.00, 0.00, 0.00, 0.00, 0.00, true},
    {"SIL", 80.0,  500.0, 100.0, 1500.0, 150.0, 2500.0, 200.0, 3400.0, 250.0, 0.00, 0.00, 0.00, 0.00, 0.00, true},
}};

// 2-bit-style stepped inflection ratios relative to base_pitch_hz (step 1 ~= 0.96..1.0).
constexpr std::array<double, 4> kInflectionRatio = {0.82, 0.98, 1.15, 1.34};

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

bool parse_int(std::string_view token, int& value) {
    if (token.empty()) return false;
    std::string copy(token);
    char* end = nullptr;
    const long v = std::strtol(copy.c_str(), &end, 10);
    if (end != copy.c_str() + copy.size()) return false;
    value = int(v);
    return true;
}

bool find_phoneme(std::string_view name, unsigned& index) {
    for (size_t i = 0; i < kPhonemes.size(); ++i) {
        if (name == kPhonemes[i].name) {
            index = unsigned(i);
            return true;
        }
    }
    return false;
}

class Resonator {
    double a_ = 1.0, b_ = 0.0, c_ = 0.0;
    double y1_ = 0.0, y2_ = 0.0;

public:
    void set(double freq_hz, double bw_hz) {
        const double f = std::clamp(freq_hz, 40.0, nyquist_hz - 50.0);
        const double bw = std::clamp(bw_hz, 15.0, nyquist_hz * 0.6);
        const double r = std::exp(-std::numbers::pi * bw * sample_period);
        c_ = -(r * r);
        b_ = 2.0 * r * std::cos(2.0 * std::numbers::pi * f * sample_period);
        a_ = 1.0 - b_ - c_;
    }

    double step(double x) {
        const double y = a_ * x + b_ * y1_ + c_ * y2_;
        y2_ = y1_;
        y1_ = y;
        return y;
    }
};

class AntiResonator {
    double a_ = 1.0, b_ = 0.0, c_ = 0.0;
    double x1_ = 0.0, x2_ = 0.0;

public:
    void set(double freq_hz, double bw_hz) {
        const double f = std::clamp(freq_hz, 40.0, nyquist_hz - 50.0);
        const double bw = std::clamp(bw_hz, 15.0, nyquist_hz * 0.6);
        const double r = std::exp(-std::numbers::pi * bw * sample_period);
        const double cr = -(r * r);
        const double br = 2.0 * r * std::cos(2.0 * std::numbers::pi * f * sample_period);
        const double ar = 1.0 - br - cr;
        if (std::abs(ar) < 1e-12) {
            a_ = 1.0; b_ = 0.0; c_ = 0.0;
            return;
        }
        a_ = 1.0 / ar;
        b_ = -br / ar;
        c_ = -cr / ar;
    }

    double step(double x) {
        const double y = a_ * x + b_ * x1_ + c_ * x2_;
        x2_ = x1_;
        x1_ = x;
        return y;
    }
};

bool validate_options(const Sc01Options& opts, std::string* error) {
    if (!std::isfinite(opts.base_pitch_hz) ||
        opts.base_pitch_hz < min_pitch_hz || opts.base_pitch_hz > max_pitch_hz) {
        set_error(error, "SC-01 base pitch out of range (50-320 Hz)");
        return false;
    }
    if (!std::isfinite(opts.rate) || opts.rate < min_rate || opts.rate > max_rate) {
        set_error(error, "SC-01 rate out of range (0.5-2.0)");
        return false;
    }
    if (opts.default_inflection < 0 || opts.default_inflection > 3) {
        set_error(error, "SC-01 default inflection must be 0-3");
        return false;
    }
    if (!std::isfinite(opts.formant_shift) || opts.formant_shift < 0.75 || opts.formant_shift > 1.35) {
        set_error(error, "SC-01 formant_shift out of range (0.75-1.35)");
        return false;
    }
    if (!std::isfinite(opts.smooth) || opts.smooth < 0.25 || opts.smooth > 2.5) {
        set_error(error, "SC-01 smooth out of range (0.25-2.5)");
        return false;
    }
    if (!std::isfinite(opts.inflection_depth) || opts.inflection_depth < 0.0 || opts.inflection_depth > 2.0) {
        set_error(error, "SC-01 inflection_depth out of range (0.0-2.0)");
        return false;
    }
    return true;
}

} // namespace

std::string_view sc01_default_script() {
    // Original short greeting with stepped 2-bit inflection contour ("HELLO ROBOT").
    return "HH:1 EH:2 L:1 OW:2 PA1 R:1 OW:2 B:1 AA:2 T:0";
}

bool parse_sc01_script(std::string_view script,
                       std::vector<Sc01Cue>& out,
                       Sc01Options& options_io,
                       std::string* error) {
    if (script.empty() || script.size() > sc01_max_script_bytes) {
        set_error(error, "SC-01 script must be 1-" + std::to_string(sc01_max_script_bytes) + " bytes");
        return false;
    }

    Sc01Options opts = options_io;
    if (!validate_options(opts, error)) return false;

    std::vector<Sc01Cue> parsed;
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
                        set_error(error, "SC-01 pitch must be 50-320 Hz");
                        return false;
                    }
                    opts.base_pitch_hz = val;
                } else if (key == "rate" || key == "clock") {
                    if (val < min_rate || val > max_rate) {
                        set_error(error, "SC-01 rate/clock must be 0.5-2.0");
                        return false;
                    }
                    opts.rate = val;
                } else if (key == "infl" || key == "inflection") {
                    if (val < 0.0 || val > 3.0 || std::floor(val) != val) {
                        set_error(error, "SC-01 inflection must be integer 0-3");
                        return false;
                    }
                    opts.default_inflection = int(val);
                } else {
                    set_error(error, "Line " + std::to_string(line_no) + ": unknown directive '" + key + "'");
                    return false;
                }
                continue;
            }

            if (parsed.size() >= sc01_max_tokens) {
                set_error(error, "SC-01 script exceeds maximum of " + std::to_string(sc01_max_tokens) + " tokens");
                return false;
            }

            // Split TOKEN[:inflection[:dur_mult]].
            std::string_view part_tok = raw_tok;
            std::string_view part_infl;
            std::string_view part_dur;
            const auto c1 = raw_tok.find(':');
            if (c1 != std::string_view::npos) {
                part_tok = raw_tok.substr(0, c1);
                const auto rest = raw_tok.substr(c1 + 1);
                const auto c2 = rest.find(':');
                if (c2 == std::string_view::npos) {
                    part_infl = rest;
                } else {
                    part_infl = rest.substr(0, c2);
                    part_dur = rest.substr(c2 + 1);
                    if (part_dur.find(':') != std::string_view::npos) {
                        set_error(error, "Line " + std::to_string(line_no) + ": too many fields in token");
                        return false;
                    }
                }
            }

            const std::string uname = uppercase(part_tok);
            unsigned p_idx = 0;
            if (!find_phoneme(uname, p_idx)) {
                set_error(error, "Line " + std::to_string(line_no) + ": unknown phoneme '" + uname + "' (try e.g. HH:1 EH:2 L:1 OW:2 PA1; vowels AA-UW, nasals M/N/NG, fricatives F-HH, stops P-G, CH/JH, L/R/W/Y, PA0-PA2/SIL)");
                return false;
            }

            Sc01Cue cue{};
            cue.phoneme_index = p_idx;
            cue.inflection = opts.default_inflection;
            cue.dur_mult = 1.0;

            if (!part_infl.empty()) {
                int infl = 0;
                if (!parse_int(part_infl, infl) || infl < 0 || infl > 3) {
                    set_error(error, "Line " + std::to_string(line_no) + ": inflection must be 0-3");
                    return false;
                }
                cue.inflection = infl;
            }
            if (!part_dur.empty()) {
                double dm = 1.0;
                if (!parse_double(part_dur, dm) || dm < min_dur_mult || dm > max_dur_mult) {
                    set_error(error, "Line " + std::to_string(line_no) + ": duration multiplier must be 0.25-4.0");
                    return false;
                }
                cue.dur_mult = dm;
            }

            total_ms += (kPhonemes[p_idx].dur_ms * cue.dur_mult) / opts.rate;
            if (total_ms > double(sc01_max_ms)) {
                set_error(error, "SC-01 script exceeds maximum duration of " + std::to_string(sc01_max_ms) + " ms");
                return false;
            }
            parsed.push_back(cue);
        }
    }

    if (parsed.empty()) {
        set_error(error, "SC-01 script contains no phonemes");
        return false;
    }

    options_io = opts;
    out = std::move(parsed);
    return true;
}

bool render_sc01_cues(const std::vector<Sc01Cue>& cues,
                      const Sc01Options& options,
                      std::vector<int16_t>& out,
                      const std::function<bool()>& keep_going,
                      std::string* error) {
    auto cancelled = [&] { return keep_going && !keep_going(); };
    if (cancelled()) {
        set_error(error, "Cancelled");
        return false;
    }
    if (!validate_options(options, error)) return false;
    if (cues.empty() || cues.size() > sc01_max_tokens) {
        set_error(error, "SC-01 cue count must be 1-" + std::to_string(sc01_max_tokens));
        return false;
    }

    double total_ms = 0.0;
    for (const Sc01Cue& cue : cues) {
        if (cue.phoneme_index >= kPhonemes.size() ||
            cue.inflection < 0 || cue.inflection > 3 ||
            !std::isfinite(cue.dur_mult) ||
            cue.dur_mult < min_dur_mult || cue.dur_mult > max_dur_mult) {
            set_error(error, "Invalid SC-01 cue parameter");
            return false;
        }
        total_ms += (kPhonemes[cue.phoneme_index].dur_ms * cue.dur_mult) / options.rate;
        if (total_ms > double(sc01_max_ms)) {
            set_error(error, "Total duration exceeds " + std::to_string(sc01_max_ms) + " ms");
            return false;
        }
    }

    // Gentle formant shift inspired by analog RC clock scaling, scaled by user formant_shift.
    const double base_shift = std::clamp(0.85 + 0.15 * options.rate, 0.85, 1.25);
    const double formant_shift = base_shift * options.formant_shift;

    // 4-formant analog-modeled cascade filter bank + nasal anti-res/pole shaping.
    Resonator f1, f2, f3, f4, rnp;
    AntiResonator rnz;
    rnz.set(std::min(270.0 * formant_shift, nyquist_hz - 200.0), 120.0);
    rnp.set(std::min(250.0 * formant_shift, nyquist_hz - 200.0), 85.0);

    auto inflection_ratio = [&](int infl) {
        if (options.inflection_depth == 1.0) return kInflectionRatio[infl];
        return std::max(0.5, 1.0 + (kInflectionRatio[infl] - 1.0) * options.inflection_depth);
    };

    // Analog RC transition smoothing state.
    const PhonemeDef& first = kPhonemes[cues.front().phoneme_index];
    double s_f1 = std::min(first.f1 * formant_shift, nyquist_hz - 200.0), s_b1 = first.b1;
    double s_f2 = std::min(first.f2 * formant_shift, nyquist_hz - 200.0), s_b2 = first.b2;
    double s_f3 = std::min(first.f3 * formant_shift, nyquist_hz - 200.0), s_b3 = first.b3;
    double s_f4 = std::min(first.f4 * formant_shift, nyquist_hz - 120.0), s_b4 = first.b4;
    double s_voice = first.is_pause ? 0.0 : first.voice_amp;
    double s_noise = first.is_pause ? 0.0 : first.noise_amp;
    double s_asp = first.is_pause ? 0.0 : first.asp_amp;
    double s_nasal = first.is_pause ? 0.0 : first.nasal_amp;
    double s_f0 = options.base_pitch_hz * inflection_ratio(cues.front().inflection);

    // RC smoothing coefficients per sample at 10 kHz.
    const double alpha_formant = 1.0 - std::exp(-sample_period / (0.018 * options.smooth)); // ~18 ms glide
    const double alpha_amp     = 1.0 - std::exp(-sample_period / (0.008 * options.smooth)); // ~8 ms envelope
    const double alpha_pitch   = 1.0 - std::exp(-sample_period / (0.022 * options.smooth)); // ~22 ms inflection step

    // Clocked pseudo-random noise LFSR (SC-01-inspired shift register feel).
    uint32_t lfsr = 0x5c01a37du;
    double held_noise = 0.0;
    double prev_noise = 0.0;
    unsigned noise_div = 0;

    // Glottal-closure sawtooth phase and radiation differentiator state.
    double phase = 0.0;
    double prev_out = 0.0;

    std::vector<double> samples;
    samples.reserve(size_t(total_ms * double(sc01_rate) / 1000.0) + 16);

    double elapsed_ms = 0.0;
    for (size_t idx = 0; idx < cues.size(); ++idx) {
        const Sc01Cue& cue = cues[idx];
        const PhonemeDef& ph = kPhonemes[cue.phoneme_index];
        const double cue_ms = (ph.dur_ms * cue.dur_mult) / options.rate;
        elapsed_ms += cue_ms;
        const size_t end_sample = size_t(std::llround(elapsed_ms * double(sc01_rate) / 1000.0));
        if (end_sample <= samples.size()) continue;

        const size_t count = end_sample - samples.size();
        const double target_f0 = options.base_pitch_hz * inflection_ratio(cue.inflection);
        const double tf1 = std::min(ph.f1 * formant_shift, nyquist_hz - 200.0);
        const double tf2 = std::min(ph.f2 * formant_shift, nyquist_hz - 200.0);
        const double tf3 = std::min(ph.f3 * formant_shift, nyquist_hz - 200.0);
        const double tf4 = std::min(ph.f4 * formant_shift, nyquist_hz - 120.0);
        const size_t closure_samples = size_t(double(count) * ph.closure);

        for (size_t i = 0; i < count; ++i) {
            if ((i & 255) == 0 && cancelled()) {
                set_error(error, "Cancelled");
                return false;
            }

            // Smooth RC-style transitions for formants, pitch inflection, and amplitudes.
            s_f1 += alpha_formant * (tf1 - s_f1);
            s_b1 += alpha_formant * (ph.b1 - s_b1);
            s_f2 += alpha_formant * (tf2 - s_f2);
            s_b2 += alpha_formant * (ph.b2 - s_b2);
            s_f3 += alpha_formant * (tf3 - s_f3);
            s_b3 += alpha_formant * (ph.b3 - s_b3);
            s_f4 += alpha_formant * (tf4 - s_f4);
            s_b4 += alpha_formant * (ph.b4 - s_b4);
            s_f0 += alpha_pitch * (target_f0 - s_f0);

            double t_voice = ph.voice_amp;
            double t_noise = ph.noise_amp;
            double t_asp = ph.asp_amp;
            double t_nasal = ph.nasal_amp;

            // Plosive stop closure followed by crisp release burst.
            if (ph.closure > 0.0) {
                if (i < closure_samples) {
                    t_voice *= 0.12;
                    t_noise = 0.0;
                    t_asp = 0.0;
                } else {
                    const double rel = double(i - closure_samples) / double(std::max<size_t>(1, count - closure_samples));
                    const double burst_env = std::exp(-rel * 4.0);
                    t_noise *= (0.35 + 1.15 * burst_env);
                    t_asp *= burst_env;
                }
            }

            s_voice += alpha_amp * (t_voice - s_voice);
            s_noise += alpha_amp * (t_noise - s_noise);
            s_asp += alpha_amp * (t_asp - s_asp);
            s_nasal += alpha_amp * (t_nasal - s_nasal);

            // Analog-style glottal-closure sawtooth source with soft rounding.
            phase += s_f0 * sample_period;
            if (phase >= 1.0) phase -= std::floor(phase);
            // Asymmetric ramp dropping sharply at glottal closure.
            const double raw_saw = 1.0 - 2.0 * phase;
            const double glottal = std::tanh(1.6 * raw_saw) * 0.72;

            // Clocked LFSR frication noise (updates every 2 samples for classic gritty texture).
            if ((noise_div & 1u) == 0u) {
                const uint32_t bit = ((lfsr >> 0) ^ (lfsr >> 2) ^ (lfsr >> 3) ^ (lfsr >> 5)) & 1u;
                lfsr = (lfsr >> 1) | (bit << 31);
                held_noise = (lfsr & 1u) ? 1.0 : -1.0;
            }
            ++noise_div;
            const double hp_noise = 0.55 * (held_noise - prev_noise);
            prev_noise = held_noise;

            const double voiced_exc = s_voice * glottal;
            const double asp_exc = s_asp * held_noise * 0.28;
            const double fric_exc = s_noise * hp_noise * 0.52;

            f1.set(s_f1, s_b1);
            f2.set(s_f2, s_b2);
            f3.set(s_f3, s_b3);
            f4.set(s_f4, s_b4);

            // 4-formant cascade vocal tract.
            double oral = f1.step(voiced_exc + asp_exc);
            oral = f2.step(oral);
            oral = f3.step(oral);
            oral = f4.step(oral);

            // Optional nasal cavity blend (anti-resonator + nasal pole).
            double tract = oral;
            if (s_nasal > 0.001) {
                const double nasal = rnp.step(rnz.step(voiced_exc)) * 1.4;
                tract = (1.0 - 0.55 * s_nasal) * oral + 0.55 * s_nasal * nasal;
            }

            // Add high-frequency frication bypass through upper formants for clarity.
            const double combined = tract + fric_exc * 0.35;

            // First-difference lip radiation (+6 dB/oct with mild analog roll-off).
            const double rad = combined - 0.85 * prev_out;
            prev_out = combined;
            samples.push_back(rad);
        }
    }

    if (samples.empty()) {
        set_error(error, "Empty output");
        return false;
    }

    // 5 ms fade envelope + finiteness check + peak normalization.
    double peak = 0.0;
    const size_t fade = std::min<size_t>(sc01_rate / 200, samples.size() / 2);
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

bool render_sc01(std::string_view script,
                 const Sc01Options& options,
                 std::vector<int16_t>& out,
                 const std::function<bool()>& keep_going,
                 std::string* error) {
    std::vector<Sc01Cue> cues;
    Sc01Options parsed_opts = options;
    if (!parse_sc01_script(script, cues, parsed_opts, error)) return false;
    return render_sc01_cues(cues, parsed_opts, out, keep_going, error);
}

} // namespace hyperdsp
