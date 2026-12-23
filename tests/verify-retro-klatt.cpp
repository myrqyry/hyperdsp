#include "retro-klatt.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <string>
#include <vector>

#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "KLATT FAIL %d: %s\n", __LINE__, #x); return 1; } } while (0)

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
        const double angle = 2.0 * std::numbers::pi * hz * double(i) / double(hyperdsp::klatt_rate);
        re += double(pcm[i]) * std::cos(angle);
        im += double(pcm[i]) * std::sin(angle);
    }
    return std::hypot(re, im);
}

int main() {
    using namespace hyperdsp;

    // Default script parses cleanly and renders deterministic, bounded PCM16 at 10 kHz.
    std::vector<KlattFrame> frames;
    std::string err;
    CHECK(parse_klatt80_script(klatt_default_script(), frames, &err));
    CHECK(frames.size() == 6);
    std::vector<int16_t> default_pcm, repeat_pcm;
    CHECK(render_klatt80(klatt_default_script(), default_pcm, {}, &err));
    CHECK(render_klatt80(klatt_default_script(), repeat_pcm, {}, &err));
    CHECK(default_pcm == repeat_pcm);
    // 80 + 160 + 140 + 160 + 90 + 60 = 690 ms -> 6900 samples at 10 kHz.
    CHECK(default_pcm.size() == 6900);
    int16_t peak = 0;
    for (int16_t s : default_pcm) peak = std::max<int16_t>(peak, int16_t(std::abs(int(s))));
    CHECK(peak > 15000 && peak <= 32767);

    // Voiced vs unvoiced vs silent energy ordering.
    std::vector<int16_t> voiced, unvoiced, silent;
    CHECK(render_klatt80("dur=200 f0=125 av=62 ah=0 af=0 f1=500 f2=1500 f3=2500\n", voiced));
    CHECK(render_klatt80("dur=200 f0=0 av=0 ah=0 af=55 ab=40 a3=50 a4=50\n", unvoiced));
    CHECK(render_klatt80("dur=200 f0=0 av=0 ah=0 af=0 ab=0\n", silent));
    CHECK(voiced.size() == 2000 && unvoiced.size() == 2000 && silent.size() == 2000);
    CHECK(rms(voiced, 200, 1800) > 0.05);
    CHECK(rms(unvoiced, 200, 1800) > 0.05);
    CHECK(rms(silent, 0, 2000) == 0.0);

    // Voiced vowel fundamental placement sanity: 125 Hz dominates 187.5 Hz.
    const double mag_f0 = spectral_mag(voiced, 400, 1800, 125.0);
    const double mag_between = spectral_mag(voiced, 400, 1800, 187.5);
    CHECK(mag_f0 > mag_between * 5.0);

    // Formant peak shift: /a/ (low F2) vs /i/ (high F2).
    std::vector<int16_t> vowel_a, vowel_i;
    CHECK(render_klatt80("dur=300 f0=120 av=62 f1=720 f2=1150 f3=2500\n", vowel_a));
    CHECK(render_klatt80("dur=300 f0=120 av=62 f1=300 f2=2300 f3=3000\n", vowel_i));
    CHECK(vowel_a != vowel_i);
    CHECK(spectral_mag(vowel_a, 500, 2500, 1200.0) > spectral_mag(vowel_a, 500, 2500, 2280.0));
    CHECK(spectral_mag(vowel_i, 500, 2500, 2280.0) > spectral_mag(vowel_i, 500, 2500, 1200.0));

    // Cascade (sw=0) vs Parallel (sw=1) produce distinct, valid outputs.
    std::vector<int16_t> cascade_pcm, parallel_pcm;
    CHECK(render_klatt80("dur=200 f0=125 av=62 a1=55 a2=50 a3=45 a4=40 f1=500 f2=1500 f3=2500 sw=0\n", cascade_pcm));
    CHECK(render_klatt80("dur=200 f0=125 av=62 a1=55 a2=50 a3=45 a4=40 f1=500 f2=1500 f3=2500 sw=1\n", parallel_pcm));
    CHECK(cascade_pcm.size() == parallel_pcm.size() && cascade_pcm != parallel_pcm);
    CHECK(rms(parallel_pcm, 200, 1800) > 0.05);

    // Invalid, malformed, and out-of-range inputs are rejected without mutating output.
    const auto saved = default_pcm;
    const char* bad_scripts[] = {
        "",
        "   # comment only\n",
        "badtoken\n",
        "dur=100 unknown=5\n",
        "dur=100 f0=abc\n",
        "dur=100 f0=nan\n",
        "dur=2 f0=125 av=60\n",
        "dur=2500 f0=125 av=60\n",
        "dur=100 f0=20 av=60\n",
        "dur=100 f0=600 av=60\n",
        "dur=100 av=95\n",
        "dur=100 f1=5000\n",
        "dur=100 f1=10\n",
        "dur=100 b1=5\n",
        "dur=100 sw=2\n",
    };
    for (const char* bad : bad_scripts) {
        err.clear();
        CHECK(!render_klatt80(bad, default_pcm, {}, &err));
        CHECK(!err.empty());
        CHECK(default_pcm == saved);
    }

    // Over-duration script (> 9000 ms) rejected.
    std::string too_long;
    for (int i = 0; i < 6; ++i) too_long += "dur=1600 f0=125 av=60\n";
    err.clear();
    CHECK(!render_klatt80(too_long, default_pcm, {}, &err));
    CHECK(!err.empty() && default_pcm == saved);

    // Too many frames (> 256) rejected.
    std::string too_many;
    for (unsigned i = 0; i <= klatt_max_frames; ++i) too_many += "dur=10 f0=125 av=60\n";
    err.clear();
    CHECK(!render_klatt80(too_many, default_pcm, {}, &err));
    CHECK(!err.empty() && default_pcm == saved);

    // Cooperative cancellation aborts without mutating output.
    unsigned polls = 0;
    err.clear();
    CHECK(!render_klatt80("dur=1000 f0=125 av=62\n", default_pcm, [&] { return ++polls < 4; }, &err));
    CHECK(polls == 4 && default_pcm == saved);

    std::printf("RETRO_KLATT_PASS rate=%u default_samples=%zu peak=%d voiced_rms=%.3f unvoiced_rms=%.3f\n",
                klatt_rate, default_pcm.size(), int(peak), rms(voiced, 200, 1800), rms(unvoiced, 200, 1800));
    return 0;
}
