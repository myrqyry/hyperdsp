#include "retro-sc01.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <string>
#include <vector>

#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "SC01 FAIL %d: %s\n", __LINE__, #x); return 1; } } while (0)

static double rms(const std::vector<int16_t>& pcm, size_t begin, size_t end) {
    if (begin >= end || end > pcm.size()) return 0.0;
    double sum = 0.0;
    for (size_t i = begin; i < end; ++i) {
        const double v = double(pcm[i]) / 32768.0;
        sum += v * v;
    }
    return std::sqrt(sum / double(end - begin));
}

static double spectral_mag(const std::vector<int16_t>& pcm, size_t begin, size_t end, double hz) {
    double re = 0.0, im = 0.0;
    for (size_t i = begin; i < end; ++i) {
        const double angle = 2.0 * std::numbers::pi * hz * double(i) / double(hyperdsp::sc01_rate);
        re += double(pcm[i]) * std::cos(angle);
        im += double(pcm[i]) * std::sin(angle);
    }
    return std::hypot(re, im);
}

int main() {
    using namespace hyperdsp;

    // Default script parses cleanly and renders deterministic, bounded PCM16 at 10 kHz.
    std::vector<Sc01Cue> cues;
    Sc01Options opts;
    std::string err;
    CHECK(parse_sc01_script(sc01_default_script(), cues, opts, &err));
    CHECK(cues.size() == 10);

    std::vector<int16_t> default_pcm, repeat_pcm;
    CHECK(render_sc01(sc01_default_script(), Sc01Options{}, default_pcm, {}, &err));
    CHECK(render_sc01(sc01_default_script(), Sc01Options{}, repeat_pcm, {}, &err));
    CHECK(default_pcm == repeat_pcm);
    // HH(65)+EH(100)+L(75)+OW(130)+PA1(80)+R(75)+OW(130)+B(70)+AA(120)+T(75) = 920 ms -> 9200 samples.
    CHECK(default_pcm.size() == 9200);
    int16_t peak = 0;
    for (int16_t s : default_pcm) peak = std::max<int16_t>(peak, int16_t(std::abs(int(s))));
    CHECK(peak > 15000 && peak <= 32767);

    // 2-bit inflection steps (0..3) produce distinct pitch contours.
    std::vector<int16_t> infl0, infl3;
    Sc01Options pitch_opts;
    pitch_opts.base_pitch_hz = 120.0;
    CHECK(render_sc01("AA:0:2.5", pitch_opts, infl0));
    CHECK(render_sc01("AA:3:2.5", pitch_opts, infl3));
    CHECK(infl0.size() == infl3.size() && infl0 != infl3);
    const double f0_low = 120.0 * 0.82;
    const double f0_high = 120.0 * 1.34;
    CHECK(spectral_mag(infl0, 500, 2500, f0_low) > spectral_mag(infl0, 500, 2500, f0_high));
    CHECK(spectral_mag(infl3, 500, 2500, f0_high) > spectral_mag(infl3, 500, 2500, f0_low));

    // Clock/rate scaling changes duration proportionally.
    std::vector<int16_t> slow_pcm, fast_pcm;
    Sc01Options slow_opts, fast_opts;
    slow_opts.rate = 0.5;
    fast_opts.rate = 2.0;
    CHECK(render_sc01("AA:1", slow_opts, slow_pcm));
    CHECK(render_sc01("AA:1", fast_opts, fast_pcm));
    CHECK(slow_pcm.size() == 2400 && fast_pcm.size() == 600);

    // Voiced vs unvoiced vs pause energy ordering.
    std::vector<int16_t> voiced, unvoiced, silent;
    CHECK(render_sc01("AA:1:2.0", Sc01Options{}, voiced));
    CHECK(render_sc01("S:1:2.0", Sc01Options{}, unvoiced));
    CHECK(render_sc01("PA2:0:1.5", Sc01Options{}, silent));
    CHECK(rms(voiced, 300, 2000) > 0.05);
    CHECK(rms(unvoiced, 300, 1700) > 0.05);
    CHECK(rms(silent, 300, 2000) < 0.001);
    CHECK(voiced != unvoiced);

    // Inline key=value directives (case-insensitive tokens + comments).
    std::vector<int16_t> directive_pcm;
    CHECK(render_sc01("# comment\npitch=140 rate=1.25 infl=2\naa eh iy\n", Sc01Options{}, directive_pcm, {}, &err));
    CHECK(!directive_pcm.empty());

    // Invalid tokens, malformed syntax, and out-of-range parameters reject without mutating out.
    const auto saved = default_pcm;
    const char* bad_scripts[] = {
        "",
        "   # comment only\n",
        "UNKNOWN_PHONE",
        "AA:4",
        "AA:-1",
        "AA:1:0.1",
        "AA:1:5.0",
        "AA:1:1.0:extra",
        "AA:abc",
        "pitch=20 AA",
        "pitch=500 AA",
        "rate=0.2 AA",
        "rate=3.0 AA",
        "infl=5 AA",
        "infl=1.5 AA",
        "bogus=1 AA",
        "pitch=nan AA",
    };
    for (const char* bad : bad_scripts) {
        err.clear();
        CHECK(!render_sc01(bad, Sc01Options{}, default_pcm, {}, &err));
        CHECK(!err.empty());
        CHECK(default_pcm == saved);
    }

    // Over-duration (> 9000 ms) rejected.
    std::string too_long;
    for (int i = 0; i < 20; ++i) too_long += "AA:1:4.0 ";
    err.clear();
    CHECK(!render_sc01(too_long, Sc01Options{}, default_pcm, {}, &err));
    CHECK(!err.empty() && default_pcm == saved);

    // Too many tokens (> 128) rejected.
    std::string too_many;
    for (unsigned i = 0; i <= sc01_max_tokens; ++i) too_many += "PA0 ";
    err.clear();
    CHECK(!render_sc01(too_many, Sc01Options{}, default_pcm, {}, &err));
    CHECK(!err.empty() && default_pcm == saved);

    // Cooperative cancellation aborts without mutating output.
    unsigned polls = 0;
    err.clear();
    CHECK(!render_sc01("AA:1:4.0 EH:2:4.0 OW:1:4.0", Sc01Options{}, default_pcm, [&] { return ++polls < 4; }, &err));
    CHECK(polls == 4 && default_pcm == saved);

    // Invalid phoneme error includes a helpful hint.
    err.clear();
    CHECK(!render_sc01("NO_SUCH_PHONE", Sc01Options{}, default_pcm, {}, &err));
    CHECK(err.find("HH:1") != std::string::npos);

    // Chip-specific Sc01Options: formant shift, RC smoothing, and inflection depth.
    Sc01Options fs_lo, fs_hi;
    fs_lo.formant_shift = 0.75;
    fs_hi.formant_shift = 1.35;
    std::vector<int16_t> s_fl, s_fh;
    CHECK(render_sc01("AA:1:2.0 IY:1:2.0", fs_lo, s_fl, {}, &err));
    CHECK(render_sc01("AA:1:2.0 IY:1:2.0", fs_hi, s_fh, {}, &err));
    CHECK(s_fl.size() == s_fh.size() && s_fl != s_fh);

    Sc01Options sm_lo, sm_hi;
    sm_lo.smooth = 0.25;
    sm_hi.smooth = 2.5;
    std::vector<int16_t> s_sl, s_sh;
    CHECK(render_sc01("AA:0:1.5 IY:3:1.5", sm_lo, s_sl, {}, &err));
    CHECK(render_sc01("AA:0:1.5 IY:3:1.5", sm_hi, s_sh, {}, &err));
    CHECK(s_sl.size() == s_sh.size() && s_sl != s_sh);

    Sc01Options id_flat, id_wide;
    id_flat.inflection_depth = 0.0;
    id_wide.inflection_depth = 2.0;
    std::vector<int16_t> s_flat, s_wide;
    CHECK(render_sc01("AA:0:2.0", id_flat, s_flat, {}, &err));
    std::vector<int16_t> s_flat3;
    CHECK(render_sc01("AA:3:2.0", id_flat, s_flat3, {}, &err));
    // Monotone inflection depth 0 makes step 0 and step 3 identical.
    CHECK(s_flat == s_flat3);
    CHECK(render_sc01("AA:3:2.0", id_wide, s_wide, {}, &err));
    CHECK(s_wide != s_flat);

    // Out-of-range new options reject without mutating output.
    Sc01Options bad_sc;
    bad_sc.formant_shift = 2.0;
    CHECK(!render_sc01("AA", bad_sc, default_pcm, {}, &err) && default_pcm == saved);
    bad_sc = {}; bad_sc.smooth = 0.1;
    CHECK(!render_sc01("AA", bad_sc, default_pcm, {}, &err) && default_pcm == saved);
    bad_sc = {}; bad_sc.inflection_depth = 3.0;
    CHECK(!render_sc01("AA", bad_sc, default_pcm, {}, &err) && default_pcm == saved);

    std::printf("RETRO_SC01_PASS rate=%u default_samples=%zu peak=%d voiced_rms=%.3f unvoiced_rms=%.3f\n",
                sc01_rate, default_pcm.size(), int(peak), rms(voiced, 300, 2000), rms(unvoiced, 300, 1700));
    return 0;
}
