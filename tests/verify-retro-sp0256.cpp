#include "retro-sp0256.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <string>
#include <vector>

#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "SP0256 FAIL %d: %s\n", __LINE__, #x); return 1; } } while (0)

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
        const double angle = 2.0 * std::numbers::pi * hz * double(i) / double(hyperdsp::sp0256_rate);
        re += double(pcm[i]) * std::cos(angle);
        im += double(pcm[i]) * std::sin(angle);
    }
    return std::hypot(re, im);
}

int main() {
    using namespace hyperdsp;

    // Default script parses cleanly and renders deterministic, bounded PCM16 at 10 kHz.
    std::vector<Sp0256Cue> cues;
    Sp0256Options opts;
    std::string err;
    CHECK(parse_sp0256_script(sp0256_default_script(), cues, opts, &err));
    CHECK(cues.size() == 9);

    std::vector<int16_t> default_pcm, repeat_pcm;
    CHECK(render_sp0256(sp0256_default_script(), Sp0256Options{}, default_pcm, {}, &err));
    CHECK(render_sp0256(sp0256_default_script(), Sp0256Options{}, repeat_pcm, {}, &err));
    CHECK(default_pcm == repeat_pcm);
    // RR(75)+EH(100)+DD(70)+YY(75)+PA3(50)+PP(75)+LL(75)+EY(125)+PA2(30) = 675 ms -> 6750 samples.
    CHECK(default_pcm.size() == 6750);
    int16_t peak = 0;
    for (int16_t s : default_pcm) peak = std::max<int16_t>(peak, int16_t(std::abs(int(s))));
    CHECK(peak > 15000 && peak <= 32767);

    // Pitch multiplier scaling produces distinct pitch contours.
    std::vector<int16_t> low_pcm, high_pcm;
    Sp0256Options pitch_opts;
    pitch_opts.base_pitch_hz = 120.0;
    CHECK(render_sp0256("AA:0.8:2.5", pitch_opts, low_pcm));
    CHECK(render_sp0256("AA:1.3:2.5", pitch_opts, high_pcm));
    CHECK(low_pcm.size() == high_pcm.size() && low_pcm != high_pcm);
    CHECK(spectral_mag(low_pcm, 500, 2500, 96.0) > spectral_mag(low_pcm, 500, 2500, 156.0));
    CHECK(spectral_mag(high_pcm, 500, 2500, 156.0) > spectral_mag(high_pcm, 500, 2500, 96.0));

    // Clock/rate scaling changes duration proportionally.
    std::vector<int16_t> slow_pcm, fast_pcm;
    Sp0256Options slow_opts, fast_opts;
    slow_opts.rate = 0.5;
    fast_opts.rate = 2.0;
    CHECK(render_sp0256("AA", slow_opts, slow_pcm));
    CHECK(render_sp0256("AA", fast_opts, fast_pcm));
    CHECK(slow_pcm.size() == 2400 && fast_pcm.size() == 600);

    // Voiced vs unvoiced vs pause energy ordering.
    std::vector<int16_t> voiced, unvoiced, silent;
    CHECK(render_sp0256("AA:1.0:2.0", Sp0256Options{}, voiced));
    CHECK(render_sp0256("SS:1.0:2.0", Sp0256Options{}, unvoiced));
    CHECK(render_sp0256("PA5:1.0:1.0", Sp0256Options{}, silent));
    CHECK(rms(voiced, 300, 2000) > 0.05);
    CHECK(rms(unvoiced, 300, 1700) > 0.05);
    CHECK(rms(silent, 300, 1700) < 0.001);
    CHECK(voiced != unvoiced);

    // Inline key=value directives (case-insensitive tokens + comments).
    std::vector<int16_t> directive_pcm;
    CHECK(render_sp0256("# comment\npitch=140 rate=1.25\naa eh iy pa1 mm nn\n", Sp0256Options{}, directive_pcm, {}, &err));
    CHECK(!directive_pcm.empty());

    // Verify all pause tokens PA1..PA5 and SIL parse and render.
    std::vector<int16_t> pause_pcm;
    CHECK(render_sp0256("PA1 PA2 PA3 PA4 PA5 SIL", Sp0256Options{}, pause_pcm, {}, &err));
    // 10+30+50+100+200+80 = 470 ms -> 4700 samples.
    CHECK(pause_pcm.size() == 4700);

    // Invalid tokens, malformed syntax, and out-of-range parameters reject without mutating out.
    const auto saved = default_pcm;
    const char* bad_scripts[] = {
        "",
        "   # comment only\n",
        "UNKNOWN_ALLOPHONE",
        "AA:0.2",
        "AA:3.0",
        "AA:1.0:0.1",
        "AA:1.0:5.0",
        "AA:1.0:1.0:extra",
        "AA:abc",
        "pitch=20 AA",
        "pitch=500 AA",
        "rate=0.2 AA",
        "rate=3.0 AA",
        "bogus=1 AA",
        "pitch=nan AA",
    };
    for (const char* bad : bad_scripts) {
        err.clear();
        CHECK(!render_sp0256(bad, Sp0256Options{}, default_pcm, {}, &err));
        CHECK(!err.empty());
        CHECK(default_pcm == saved);
    }

    // Over-duration (> 9000 ms) rejected.
    std::string too_long;
    for (int i = 0; i < 20; ++i) too_long += "AA:1.0:4.0 ";
    err.clear();
    CHECK(!render_sp0256(too_long, Sp0256Options{}, default_pcm, {}, &err));
    CHECK(!err.empty() && default_pcm == saved);

    // Too many tokens (> 128) rejected.
    std::string too_many;
    for (unsigned i = 0; i <= sp0256_max_tokens; ++i) too_many += "PA1 ";
    err.clear();
    CHECK(!render_sp0256(too_many, Sp0256Options{}, default_pcm, {}, &err));
    CHECK(!err.empty() && default_pcm == saved);

    // Cooperative cancellation aborts without mutating output.
    unsigned polls = 0;
    err.clear();
    CHECK(!render_sp0256("AA:1.0:4.0 EH:1.2:4.0 OW:0.9:4.0", Sp0256Options{}, default_pcm, [&] { return ++polls < 4; }, &err));
    CHECK(polls == 4 && default_pcm == saved);

    std::printf("RETRO_SP0256_PASS rate=%u default_samples=%zu peak=%d voiced_rms=%.3f unvoiced_rms=%.3f\n",
                sp0256_rate, default_pcm.size(), int(peak), rms(voiced, 300, 2000), rms(unvoiced, 300, 1700));
    return 0;
}
