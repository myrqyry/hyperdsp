#include "retro-klatt.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <numbers>
#include <string>

namespace hyperdsp {
namespace {

constexpr double sample_period = 1.0 / double(klatt_rate);
constexpr double nyquist_hz = double(klatt_rate) * 0.5;
constexpr double min_frame_ms = 5.0;
constexpr double max_frame_ms = 2000.0;
constexpr double max_db = 80.0;
constexpr double min_formant_hz = 50.0;
constexpr double max_formant_hz = 4950.0;
constexpr double min_bandwidth_hz = 10.0;
constexpr double max_bandwidth_hz = 2000.0;

void set_error(std::string* error, std::string message) {
    if (error) *error = std::move(message);
}

// Convert Klatt dB parameter (0..80) to linear amplitude (0 -> silence).
double db_to_linear(double db) {
    if (!std::isfinite(db) || db <= 0.0) return 0.0;
    return std::pow(10.0, (std::min(db, max_db) - 60.0) / 20.0);
}

// Classic Klatt (1980) JASA second-order digital resonator:
//   C = -exp(-2 * pi * BW * T)
//   B =  2 * exp(-pi * BW * T) * cos(2 * pi * F * T)
//   A =  1 - B - C
//   y[n] = A * x[n] + B * y[n-1] + C * y[n-2]
class Resonator {
    double a_ = 1.0, b_ = 0.0, c_ = 0.0;
    double y1_ = 0.0, y2_ = 0.0;

public:
    void set(double freq_hz, double bw_hz) {
        const double f = std::clamp(freq_hz, 0.0, nyquist_hz - 1.0);
        const double bw = std::clamp(bw_hz, 1.0, nyquist_hz);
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

    void reset() { y1_ = 0.0; y2_ = 0.0; }
};

// Classic Klatt (1980) JASA second-order digital anti-resonator (FIR zero):
//   Compute resonator (Ar, Br, Cr), then A' = 1/Ar, B' = -Br/Ar, C' = -Cr/Ar
//   y[n] = A' * x[n] + B' * x[n-1] + C' * x[n-2]
class AntiResonator {
    double a_ = 1.0, b_ = 0.0, c_ = 0.0;
    double x1_ = 0.0, x2_ = 0.0;

public:
    void set(double freq_hz, double bw_hz) {
        const double f = std::clamp(freq_hz, 0.0, nyquist_hz - 1.0);
        const double bw = std::clamp(bw_hz, 1.0, nyquist_hz);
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

    void reset() { x1_ = 0.0; x2_ = 0.0; }
};

std::string_view trim(std::string_view s) {
    const auto first = s.find_first_not_of(" \t\r\n");
    if (first == std::string_view::npos) return {};
    const auto last = s.find_last_not_of(" \t\r\n");
    return s.substr(first, last - first + 1);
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

bool check_range(double value, double lo, double hi) {
    return std::isfinite(value) && value >= lo && value <= hi;
}

bool validate_frame(const KlattFrame& f, std::string* error, size_t index) {
    auto fail = [&](const char* msg) {
        set_error(error, "Frame " + std::to_string(index + 1) + ": " + msg);
        return false;
    };
    if (!check_range(f.duration_ms, min_frame_ms, max_frame_ms))
        return fail("duration_ms out of range (5-2000)");
    if (!(f.f0 == 0.0 || check_range(f.f0, 40.0, 500.0)))
        return fail("f0 must be 0 or 40-500 Hz");
    for (double db : {f.av, f.avs, f.ah, f.af, f.ab, f.a1, f.a2, f.a3, f.a4, f.a5, f.a6}) {
        if (!check_range(db, 0.0, max_db))
            return fail("amplitude out of range (0-80 dB)");
    }
    for (double hz : {f.f1, f.f2, f.f3, f.f4, f.f5, f.f6, f.fnz, f.fnp}) {
        if (!check_range(hz, min_formant_hz, max_formant_hz))
            return fail("frequency out of range (50-4950 Hz)");
    }
    for (double bw : {f.b1, f.b2, f.b3, f.b4, f.b5, f.b6, f.bnz, f.bnp}) {
        if (!check_range(bw, min_bandwidth_hz, max_bandwidth_hz))
            return fail("bandwidth out of range (10-2000 Hz)");
    }
    if (f.sw != 0 && f.sw != 1)
        return fail("sw must be 0 (cascade) or 1 (parallel)");
    return true;
}

KlattFrame lerp_frame(const KlattFrame& a, const KlattFrame& b, double t) {
    KlattFrame r;
    r.duration_ms = b.duration_ms;
    r.f0 = std::lerp(a.f0, b.f0, t);
    r.av = std::lerp(a.av, b.av, t);
    r.avs = std::lerp(a.avs, b.avs, t);
    r.ah = std::lerp(a.ah, b.ah, t);
    r.af = std::lerp(a.af, b.af, t);
    r.ab = std::lerp(a.ab, b.ab, t);
    r.f1 = std::lerp(a.f1, b.f1, t);
    r.f2 = std::lerp(a.f2, b.f2, t);
    r.f3 = std::lerp(a.f3, b.f3, t);
    r.f4 = std::lerp(a.f4, b.f4, t);
    r.f5 = std::lerp(a.f5, b.f5, t);
    r.f6 = std::lerp(a.f6, b.f6, t);
    r.b1 = std::lerp(a.b1, b.b1, t);
    r.b2 = std::lerp(a.b2, b.b2, t);
    r.b3 = std::lerp(a.b3, b.b3, t);
    r.b4 = std::lerp(a.b4, b.b4, t);
    r.b5 = std::lerp(a.b5, b.b5, t);
    r.b6 = std::lerp(a.b6, b.b6, t);
    r.a1 = std::lerp(a.a1, b.a1, t);
    r.a2 = std::lerp(a.a2, b.a2, t);
    r.a3 = std::lerp(a.a3, b.a3, t);
    r.a4 = std::lerp(a.a4, b.a4, t);
    r.a5 = std::lerp(a.a5, b.a5, t);
    r.a6 = std::lerp(a.a6, b.a6, t);
    r.fnz = std::lerp(a.fnz, b.fnz, t);
    r.bnz = std::lerp(a.bnz, b.bnz, t);
    r.fnp = std::lerp(a.fnp, b.fnp, t);
    r.bnp = std::lerp(a.bnp, b.bnp, t);
    r.sw = b.sw;
    return r;
}

bool apply_param(KlattFrame& f, const std::string& key, double val, std::string* error, size_t line_no) {
    if (key == "dur" || key == "ms") f.duration_ms = val;
    else if (key == "f0") f.f0 = val;
    else if (key == "av") f.av = val;
    else if (key == "avs") f.avs = val;
    else if (key == "ah") f.ah = val;
    else if (key == "af") f.af = val;
    else if (key == "ab") f.ab = val;
    else if (key == "f1") f.f1 = val;
    else if (key == "f2") f.f2 = val;
    else if (key == "f3") f.f3 = val;
    else if (key == "f4") f.f4 = val;
    else if (key == "f5") f.f5 = val;
    else if (key == "f6") f.f6 = val;
    else if (key == "b1") f.b1 = val;
    else if (key == "b2") f.b2 = val;
    else if (key == "b3") f.b3 = val;
    else if (key == "b4") f.b4 = val;
    else if (key == "b5") f.b5 = val;
    else if (key == "b6") f.b6 = val;
    else if (key == "a1") f.a1 = val;
    else if (key == "a2") f.a2 = val;
    else if (key == "a3") f.a3 = val;
    else if (key == "a4") f.a4 = val;
    else if (key == "a5") f.a5 = val;
    else if (key == "a6") f.a6 = val;
    else if (key == "fnz") f.fnz = val;
    else if (key == "bnz") f.bnz = val;
    else if (key == "fnp") f.fnp = val;
    else if (key == "bnp") f.bnp = val;
    else if (key == "sw") {
        if (val != 0.0 && val != 1.0) {
            set_error(error, "Line " + std::to_string(line_no) + ": sw must be 0 or 1");
            return false;
        }
        f.sw = int(val);
    } else {
        set_error(error, "Line " + std::to_string(line_no) + ": unknown parameter '" + key + "'");
        return false;
    }
    return true;
}

} // namespace

std::string_view klatt_default_script() {
    // Original short test utterance: soft fricative onset -> /a/ -> /i/ -> /u/ -> gentle fade.
    return
        "# Clean-room Klatt-80 test sequence (dur in ms, freq/bw in Hz, amp in dB)\n"
        "dur=80 f0=0 av=0 ah=35 af=52 ab=40 f1=500 f2=1800 f3=2600 f4=3300 f5=3750 b1=60 b2=90 b3=150 b4=200 b5=200 a2=30 a3=45 a4=45 a5=40 a6=55 fnz=250 bnz=100 fnp=250 bnp=100 sw=0\n"
        "dur=160 f0=125 av=62 ah=18 af=0 ab=0 f1=720 f2=1180 f3=2520\n"
        "dur=140 f0=142 av=62 ah=10 f1=310 f2=2240 f3=2960\n"
        "dur=160 f0=132 av=60 ah=12 f1=340 f2=920 f3=2300\n"
        "dur=90 f0=110 av=40 ah=15 f1=450 f2=1200 f3=2400\n"
        "dur=60 f0=100 av=0 ah=0 af=0\n";
}

const char* klatt_preset_label(size_t index) {
    switch (index) {
    case 0: return "Default vowel glide (cascade)";
    case 1: return "Breathy whisper (cascade)";
    case 2: return "Robotic monotone (all-parallel)";
    default: return "Default vowel glide (cascade)";
    }
}

std::string_view klatt_preset_script(size_t index) {
    switch (index) {
    case 1:
        return
            "# Breathy whisper contour (cascade, high aspiration)\n"
            "dur=120 f0=0 av=0 ah=54 af=28 ab=20 f1=520 f2=1500 f3=2500 b1=90 b2=120 b3=180 sw=0\n"
            "dur=180 f0=115 av=36 ah=52 af=0 ab=0 f1=700 f2=1160 f3=2520\n"
            "dur=180 f0=118 av=32 ah=50 f1=320 f2=2200 f3=2940\n"
            "dur=140 f0=108 av=24 ah=48 f1=420 f2=1020 f3=2360\n"
            "dur=60 f0=0 av=0 ah=0 af=0\n";
    case 2:
        return
            "# All-parallel robotic monotone with alternating polarity branches\n"
            "dur=140 f0=120 av=60 ah=0 af=18 ab=10 a1=58 a2=54 a3=48 a4=44 a5=36 a6=32 f1=680 f2=1200 f3=2500 f4=3300 b1=60 b2=90 b3=140 sw=1\n"
            "dur=140 f0=120 f1=320 f2=2260 f3=2960\n"
            "dur=140 f0=120 f1=500 f2=1500 f3=2500\n"
            "dur=140 f0=120 f1=340 f2=920 f3=2300\n"
            "dur=60 f0=120 av=0 af=0 a1=0 a2=0 a3=0 a4=0 a5=0 a6=0\n";
    default:
        return klatt_default_script();
    }
}

bool parse_klatt80_script(std::string_view script,
                          std::vector<KlattFrame>& out,
                          std::string* error) {
    if (script.empty() || script.size() > klatt_max_script_bytes) {
        set_error(error, "Klatt-80 script must be 1-" + std::to_string(klatt_max_script_bytes) + " bytes");
        return false;
    }

    std::vector<KlattFrame> parsed;
    KlattFrame current{};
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

        if (parsed.size() >= klatt_max_frames) {
            set_error(error, "Klatt-80 script exceeds maximum of " + std::to_string(klatt_max_frames) + " frames");
            return false;
        }

        KlattFrame frame = current;
        while (!line.empty()) {
            const auto ws = line.find_first_of(" \t\r");
            const auto token = line.substr(0, ws);
            line = (ws == std::string_view::npos) ? std::string_view{} : trim(line.substr(ws));

            const auto eq = token.find('=');
            if (eq == std::string_view::npos || eq == 0 || eq + 1 >= token.size()) {
                set_error(error, "Line " + std::to_string(line_no) + ": expected key=value token");
                return false;
            }
            const std::string key = lowercase(token.substr(0, eq));
            double val = 0.0;
            if (!parse_double(token.substr(eq + 1), val)) {
                set_error(error, "Line " + std::to_string(line_no) + ": invalid numeric value for '" + key + "'");
                return false;
            }
            if (!apply_param(frame, key, val, error, line_no)) return false;
        }

        if (!validate_frame(frame, error, parsed.size())) return false;
        total_ms += frame.duration_ms;
        if (total_ms > double(klatt_max_ms)) {
            set_error(error, "Klatt-80 script exceeds maximum duration of " + std::to_string(klatt_max_ms) + " ms");
            return false;
        }
        current = frame;
        parsed.push_back(frame);
    }

    if (parsed.empty()) {
        set_error(error, "Klatt-80 script contains no frames");
        return false;
    }

    out = std::move(parsed);
    return true;
}

bool validate_options(const KlattOptions& opts, std::string* error) {
    if (opts.mode != -1 && opts.mode != 0 && opts.mode != 1) {
        set_error(error, "Klatt-80 mode must be -1 (script), 0 (cascade), or 1 (parallel)");
        return false;
    }
    if (!check_range(opts.pitch_scale, 0.5, 2.0)) {
        set_error(error, "Klatt-80 pitch_scale out of range (0.5-2.0)");
        return false;
    }
    if (!check_range(opts.rate, 0.5, 2.0)) {
        set_error(error, "Klatt-80 rate out of range (0.5-2.0)");
        return false;
    }
    if (!check_range(opts.breathiness_db, -20.0, 20.0)) {
        set_error(error, "Klatt-80 breathiness_db out of range (-20 to +20 dB)");
        return false;
    }
    return true;
}

bool render_klatt80_frames(const std::vector<KlattFrame>& frames,
                           std::vector<int16_t>& out,
                           const std::function<bool()>& keep_going,
                           std::string* error) {
    return render_klatt80_frames(frames, KlattOptions{}, out, keep_going, error);
}

bool render_klatt80_frames(const std::vector<KlattFrame>& frames,
                           const KlattOptions& options,
                           std::vector<int16_t>& out,
                           const std::function<bool()>& keep_going,
                           std::string* error) {
    auto cancelled = [&] { return keep_going && !keep_going(); };
    if (cancelled()) {
        set_error(error, "Cancelled");
        return false;
    }
    if (!validate_options(options, error)) return false;
    if (frames.empty() || frames.size() > klatt_max_frames) {
        set_error(error, "Frame count must be 1-" + std::to_string(klatt_max_frames));
        return false;
    }

    double total_ms = 0.0;
    for (size_t i = 0; i < frames.size(); ++i) {
        if (!validate_frame(frames[i], error, i)) return false;
        total_ms += frames[i].duration_ms / options.rate;
        if (total_ms > double(klatt_max_ms)) {
            set_error(error, "Total duration exceeds " + std::to_string(klatt_max_ms) + " ms");
            return false;
        }
    }

    // Apply global user overrides on a local copy so neutral defaults stay bit-identical.
    auto apply_options = [&](KlattFrame f) {
        if (options.mode == 0 || options.mode == 1) f.sw = options.mode;
        if (f.f0 > 0.0 && options.pitch_scale != 1.0)
            f.f0 = std::clamp(f.f0 * options.pitch_scale, 40.0, 500.0);
        if (options.breathiness_db != 0.0)
            f.ah = std::clamp(f.ah + options.breathiness_db, 0.0, max_db);
        return f;
    };

    // Resonator bank matching published Klatt (1980) topology.
    Resonator rgp;       // glottal low-pass resonator
    Resonator rgs;       // sinusoidal voicing low-pass resonator
    AntiResonator rgz;   // glottal shaping zero
    AntiResonator rnz;   // nasal zero (cascade)
    Resonator rnp;       // nasal pole (cascade)
    std::array<Resonator, 5> cascade{};   // R1..R5
    std::array<Resonator, 6> parallel{};  // R1..R6

    rgp.set(0.0, 100.0);
    rgs.set(0.0, 200.0);
    rgz.set(1500.0, 6000.0);

    std::vector<double> samples;
    samples.reserve(size_t(total_ms * klatt_rate / 1000.0) + 16);

    double phase = 0.0;
    double prev_voice = 0.0;
    double prev_noise = 0.0;
    double prev_out = 0.0;
    uint32_t rng = 0x51a77c80u;
    double elapsed_ms = 0.0;

    KlattFrame prev_frame = apply_options(frames.front());

    for (size_t idx = 0; idx < frames.size(); ++idx) {
        const KlattFrame target = apply_options(frames[idx]);
        elapsed_ms += target.duration_ms / options.rate;
        const size_t end_sample = size_t(std::llround(elapsed_ms * double(klatt_rate) / 1000.0));
        if (end_sample <= samples.size()) {
            prev_frame = target;
            continue;
        }
        const size_t count = end_sample - samples.size();
        const double inv_count = count > 1 ? 1.0 / double(count - 1) : 1.0;

        for (size_t i = 0; i < count; ++i) {
            if ((i & 255) == 0 && cancelled()) {
                set_error(error, "Cancelled");
                return false;
            }
            const double t = count > 1 ? double(i) * inv_count : 1.0;
            const KlattFrame p = (idx == 0) ? target : lerp_frame(prev_frame, target, t);

            // Deterministic noise source with gentle low-pass roll-off.
            rng ^= rng << 13;
            rng ^= rng >> 17;
            rng ^= rng << 5;
            const double raw_noise = (double(rng >> 8) / 8388608.0) - 1.0;
            const double noise = 0.5 * raw_noise + 0.5 * prev_noise;
            prev_noise = raw_noise;

            // Glottal pulse train at instantaneous F0.
            double glottal_pulse = 0.0;
            if (p.f0 > 0.0) {
                phase += p.f0 * sample_period;
                if (phase >= 1.0) {
                    phase -= std::floor(phase);
                    glottal_pulse = 1.0;
                }
            } else {
                phase = 0.0;
            }

            const double voiced_raw = rgz.step(rgp.step(glottal_pulse));
            const double voiced_sin = rgs.step(glottal_pulse);
            const double av = db_to_linear(p.av);
            const double avs = db_to_linear(p.avs);
            const double ah = db_to_linear(p.ah);
            const double af = db_to_linear(p.af);
            const double ab = db_to_linear(p.ab);

            // Scale glottal source so unit impulses give balanced vocal tract energy.
            const double voice = av * voiced_raw * 6.0 + avs * voiced_sin * 2.0;
            const double voice_diff = voice - prev_voice;
            prev_voice = voice;

            const double asp = ah * noise * 0.25;
            const double fric = af * noise * 0.25;

            const double a1 = db_to_linear(p.a1);
            const double a2 = db_to_linear(p.a2);
            const double a3 = db_to_linear(p.a3);
            const double a4 = db_to_linear(p.a4);
            const double a5 = db_to_linear(p.a5);
            const double a6 = db_to_linear(p.a6);

            double pre_rad = 0.0;
            if (p.sw == 0) {
                // Cascade branch: voicing + aspiration -> Rnz -> Rnp -> R1..R5.
                rnz.set(p.fnz, p.bnz);
                rnp.set(p.fnp, p.bnp);
                cascade[0].set(p.f1, p.b1);
                cascade[1].set(p.f2, p.b2);
                cascade[2].set(p.f3, p.b3);
                cascade[3].set(p.f4, p.b4);
                cascade[4].set(p.f5, p.b5);

                double c = rnp.step(rnz.step(voice + asp));
                for (auto& res : cascade) c = res.step(c);

                // Parallel frication branch (R2..R6 + bypass), alternating polarity per Klatt (1980).
                parallel[1].set(p.f2, p.b2);
                parallel[2].set(p.f3, p.b3);
                parallel[3].set(p.f4, p.b4);
                parallel[4].set(p.f5, p.b5);
                parallel[5].set(p.f6, p.b6);

                const double p_out =
                    -a2 * parallel[1].step(fric) +
                     a3 * parallel[2].step(fric) -
                     a4 * parallel[3].step(fric) +
                     a5 * parallel[4].step(fric) -
                     a6 * parallel[5].step(fric) +
                     ab * fric;
                pre_rad = c + p_out * 0.15;
            } else {
                // Parallel vocal tract: all formants driven in parallel with alternating polarity.
                parallel[0].set(p.f1, p.b1);
                parallel[1].set(p.f2, p.b2);
                parallel[2].set(p.f3, p.b3);
                parallel[3].set(p.f4, p.b4);
                parallel[4].set(p.f5, p.b5);
                parallel[5].set(p.f6, p.b6);

                const double exc_low = voice + asp + fric;
                const double exc_high = voice_diff + asp + fric;
                pre_rad =
                     a1 * parallel[0].step(exc_low) -
                     a2 * parallel[1].step(exc_high) +
                     a3 * parallel[2].step(exc_high) -
                     a4 * parallel[3].step(exc_high) +
                     a5 * parallel[4].step(fric) -
                     a6 * parallel[5].step(fric) +
                     ab * fric;
                pre_rad *= 0.25;
            }

            // First-difference lip radiation characteristic (+6 dB/oct).
            const double rad = pre_rad - prev_out;
            prev_out = pre_rad;
            samples.push_back(rad);
        }
        prev_frame = target;
    }

    if (samples.empty()) {
        set_error(error, "Empty output");
        return false;
    }

    // Apply short 5 ms fade envelope to prevent boundary clicks and verify finiteness.
    double peak = 0.0;
    const size_t fade = std::min<size_t>(klatt_rate / 200, samples.size() / 2);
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

bool render_klatt80(std::string_view script,
                    std::vector<int16_t>& out,
                    const std::function<bool()>& keep_going,
                    std::string* error) {
    return render_klatt80(script, KlattOptions{}, out, keep_going, error);
}

bool render_klatt80(std::string_view script,
                    const KlattOptions& options,
                    std::vector<int16_t>& out,
                    const std::function<bool()>& keep_going,
                    std::string* error) {
    std::vector<KlattFrame> frames;
    if (!parse_klatt80_script(script, frames, error)) return false;
    return render_klatt80_frames(frames, options, out, keep_going, error);
}

} // namespace hyperdsp
