#include "framework/dsp/graph_transition.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <new>
#include <vector>

using hyperdsp::ElasticTransition;

namespace {
constexpr double kPi = 3.14159265358979323846;
constexpr unsigned kRate = 48000;
constexpr unsigned kBlock = 128;

// Allocation counter hook for real-time process() verification.
std::atomic<bool> g_track_allocs{false};
std::atomic<uint64_t> g_alloc_count{0};
} // namespace

void* operator new(std::size_t size) {
    if (g_track_allocs.load(std::memory_order_relaxed)) {
        g_alloc_count.fetch_add(1, std::memory_order_relaxed);
    }
    if (void* p = std::malloc(size ? size : 1)) return p;
    throw std::bad_alloc{};
}
void* operator new[](std::size_t size) {
    if (g_track_allocs.load(std::memory_order_relaxed)) {
        g_alloc_count.fetch_add(1, std::memory_order_relaxed);
    }
    if (void* p = std::malloc(size ? size : 1)) return p;
    throw std::bad_alloc{};
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }

namespace {

// Deterministic fixed-delay mock graph (no heap allocs on process).
// In continuous mode, a real graph already has continuous input history
// matching its latency when swapped in (warm-up happens during PreEqualize).
struct DelayGraph {
    std::vector<float> buf;
    unsigned delay = 0;
    unsigned channels = 1;
    unsigned len = 1;
    unsigned pos = 0;
    unsigned hist = 0;
    bool poisoned = false;
    uint64_t calls_while_poisoned = 0;

    void prepare(unsigned d, unsigned ch) {
        delay = d;
        channels = ch;
        len = std::max(1u, d) + 2u;
        buf.assign(size_t(len) * ch, 0.f);
        pos = 0;
        hist = 0;
        poisoned = false;
        calls_while_poisoned = 0;
    }

    // Feed historical signal into delay line without outputting it.
    void prime(const float* const* in, unsigned ch, unsigned frames) noexcept {
        if (delay == 0) return;
        for (unsigned j = 0; j < frames; ++j) {
            for (unsigned c = 0; c < ch; ++c) {
                if (!in[c]) continue;
                buf[size_t(c) * len + pos] = in[c][j];
            }
            if (++pos == len) pos = 0;
            if (hist < len - 1) ++hist;
        }
    }

    void process(float* const* p, unsigned ch, unsigned frames) noexcept {
        if (poisoned) {
            ++calls_while_poisoned;
            for (unsigned c = 0; c < ch; ++c) {
                if (p[c]) std::fill_n(p[c], frames, std::numeric_limits<float>::quiet_NaN());
            }
            return;
        }
        if (delay == 0) return;
        for (unsigned j = 0; j < frames; ++j) {
            for (unsigned c = 0; c < ch; ++c) {
                if (!p[c]) continue;
                const float x = p[c][j];
                const unsigned idx = pos >= delay ? pos - delay : pos + len - delay;
                const float y = (delay <= hist) ? buf[size_t(c) * len + idx] : 0.f;
                buf[size_t(c) * len + pos] = x;
                p[c][j] = y;
            }
            if (++pos == len) pos = 0;
            if (hist < len - 1) ++hist;
        }
    }
};

// Simple deterministic PRNG + 3-pole pinking filter.
struct PinkNoise {
    uint32_t state = 0x12345678u;
    float b0 = 0.f, b1 = 0.f, b2 = 0.f;
    float next() noexcept {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        const float w = (float(state & 0xFFFFFFu) / float(0x800000u)) - 1.f;
        b0 = 0.99765f * b0 + w * 0.0990460f;
        b1 = 0.96300f * b1 + w * 0.2965164f;
        b2 = 0.57000f * b2 + w * 1.0526913f;
        const float p = (b0 + b1 + b2 + w * 0.1848f) * 0.15f;
        return std::clamp(p, -0.95f, 0.95f);
    }
};

float max_derivative(const std::vector<float>& y, unsigned start = 0, unsigned end = 0, unsigned* where = nullptr) {
    if (end == 0 || end > y.size()) end = unsigned(y.size());
    float md = 0.f;
    unsigned idx = 0;
    for (unsigned i = start + 1; i < end; ++i) {
        const float d = std::fabs(y[i] - y[i - 1]);
        if (d > md) { md = d; idx = i; }
    }
    if (where) *where = idx;
    return md;
}

float rms_between(const std::vector<float>& y, unsigned start, unsigned end) {
    if (end > y.size()) end = unsigned(y.size());
    if (end <= start) return 0.f;
    double sum = 0.0;
    for (unsigned i = start; i < end; ++i) sum += double(y[i]) * double(y[i]);
    return float(std::sqrt(sum / double(end - start)));
}

double max_cents_deviation(const std::vector<float>& y, unsigned start, unsigned end, double target_hz) {
    if (end > y.size()) end = unsigned(y.size());
    std::vector<double> crossings;
    for (unsigned i = start + 1; i < end; ++i) {
        if (y[i - 1] <= 0.f && y[i] > 0.f) {
            const float denom = y[i] - y[i - 1];
            const double frac = denom > 1e-12f ? double(-y[i - 1]) / double(denom) : 0.0;
            crossings.push_back(double(i - 1) + frac);
        }
    }
    double max_cents = 0.0;
    for (size_t k = 1; k < crossings.size(); ++k) {
        const double period = crossings[k] - crossings[k - 1];
        if (period <= 1.0) continue;
        // Skip crossings across silence gaps (> 1.8x expected period).
        if (period > 1.8 * double(kRate) / target_hz) continue;
        const double freq = double(kRate) / period;
        const double cents = std::fabs(1200.0 * std::log2(freq / target_hz));
        if (std::isfinite(cents)) max_cents = std::max(max_cents, cents);
    }
    return max_cents;
}

// Measure peak frequency deviation of a partial in a chord using a
// sliding Hann-windowed DFT peak estimate (1-cent resolution, [-30, +30] cents).
double measure_chord_max_cents_deviation(const std::vector<float>& y, unsigned start, unsigned end,
                                         double target_hz, unsigned win_len = 2048, unsigned hop = 256) {
    double max_cents = 0.0;
    if (end > y.size()) end = unsigned(y.size());
    for (unsigned pos = start; pos + win_len <= end; pos += hop) {
        double best_mag = -1.0;
        double best_cents = 0.0;
        for (int c = -30; c <= 30; ++c) {
            const double f = target_hz * std::pow(2.0, double(c) / 1200.0);
            const double w = 2.0 * kPi * f / double(kRate);
            double re = 0.0, im = 0.0;
            for (unsigned k = 0; k < win_len; ++k) {
                const double hann = 0.5 * (1.0 - std::cos(2.0 * kPi * double(k) / double(win_len - 1)));
                const double s = double(y[pos + k]) * hann;
                re += s * std::cos(w * double(k));
                im -= s * std::sin(w * double(k));
            }
            const double mag = re * re + im * im;
            if (mag > best_mag) {
                best_mag = mag;
                best_cents = double(c);
            }
        }
        max_cents = std::max(max_cents, std::fabs(best_cents));
    }
    return max_cents;
}

// Test 1: 0 -> 1024 gapped 440 Hz sine (smoothly windowed speech-like gaps).
bool test_gapped_sine_0_to_1024() {
    const unsigned n_max = 12000; // 250 ms
    const unsigned n_fade = 480;  // 10 ms
    const unsigned total = 18000;
    ElasticTransition et;
    et.prepare(ElasticTransition::kMaxDelta, 1, kRate);

    DelayGraph a, b;
    a.prepare(0, 1);
    b.prepare(1024, 1);

    std::vector<float> input(total, 0.f);
    for (unsigned i = 0; i < total; ++i) {
        // Smooth raised-cosine envelope around speech gaps so input itself has no click.
        float env = 1.f;
        auto apply_gap = [&](unsigned s, unsigned e, unsigned ramp) {
            if (i >= s && i < e) env = 0.f;
            else if (i >= s - ramp && i < s) env = std::min(env, 0.5f * (1.f + std::cos(float(kPi) * float(i - (s - ramp)) / float(ramp))));
            else if (i >= e && i < e + ramp) env = std::min(env, 0.5f * (1.f - std::cos(float(kPi) * float(i - e) / float(ramp))));
        };
        apply_gap(2400, 3600, 120);
        apply_gap(9600, 10800, 120);
        input[i] = env * float(0.5 * std::sin(2.0 * kPi * 440.0 * double(i) / double(kRate)));
    }

    et.trigger(0, 1024, n_fade, n_max);
    std::vector<float> out = input;
    unsigned completed_at = 0;

    g_alloc_count.store(0);
    g_track_allocs.store(true);
    for (unsigned at = 0; at < total; at += kBlock) {
        const unsigned n = std::min(kBlock, total - at);

        float* ptrs[] = {out.data() + at};
        et.process(ptrs, 1, n,
            [&](float* const* p, unsigned ch, unsigned frames) { a.process(p, ch, frames); },
            [&](float* const* p, unsigned ch, unsigned frames) { b.process(p, ch, frames); });
        if (!completed_at && et.complete()) completed_at = at + n;
    }
    g_track_allocs.store(false);
    const uint64_t allocs = g_alloc_count.load();

    unsigned where = 0;
    const float max_d = max_derivative(out, 200, total, &where);
    // Measure pitch deviation across active non-gap tone regions.
    const double c1 = max_cents_deviation(out, 200, 2200, 440.0);
    const double c2 = max_cents_deviation(out, 3800, 9400, 440.0);
    const double c3 = max_cents_deviation(out, 11000, total, 440.0);
    const double dft_post = measure_chord_max_cents_deviation(out, completed_at, total, 440.0);
    const double transition_cents = std::max({c1, c2, c3});
    const bool ok = et.complete() && completed_at <= n_max + n_fade && max_d < 0.15f &&
                    transition_cents < 5.0 && dft_post < 5.0 && allocs == 0 &&
                    et.current_delay_samples() == 0 && et.effective_latency_samples() == 1024;
    std::printf("TEST gapped_sine_0_to_1024 ok=%d completed_at=%u limit=%u max_deriv=%.5f@%u zc_cents(pre/mid/post)=%.2f/%.2f/%.2f dft_post=%.2f allocs=%llu\n",
                ok, completed_at, n_max + n_fade, max_d, where, c1, c2, c3, dft_post, (unsigned long long)allocs);
    return ok;
}

// Test 2: 24 -> 0 and 1024 -> 0 PostDrain with poisoned/null Graph A after requires_old_graph() == false.
bool test_post_drain_early_release(unsigned start_latency) {
    const unsigned n_max = 12000;
    const unsigned n_fade = 480;
    const unsigned total = 18000;
    ElasticTransition et;
    et.prepare(ElasticTransition::kMaxDelta, 1, kRate);

    DelayGraph a, b;
    a.prepare(start_latency, 1);
    b.prepare(0, 1);

    std::vector<float> out(total, 0.f);
    for (unsigned i = 0; i < total; ++i) {
        out[i] = float(0.4 * std::sin(2.0 * kPi * 440.0 * double(i) / double(kRate)));
    }
    if (start_latency > 0) {
        const float* hp[] = {out.data()};
        a.prime(hp, 1, start_latency);
    }

    et.trigger(start_latency, 0, n_fade, n_max);
    bool saw_post_drain = false;
    bool released_early = false;
    bool any_nan = false;
    unsigned completed_at = 0;

    for (unsigned at = 0; at < total; at += kBlock) {
        const unsigned n = std::min(kBlock, total - at);
        float* ptrs[] = {out.data() + at};
        if (!et.requires_old_graph() && !a.poisoned) {
            a.poisoned = true;
            if (et.phase() == ElasticTransition::Phase::PostDrain) {
                saw_post_drain = true;
                released_early = true;
            }
        }
        et.process(ptrs, 1, n,
            [&](float* const* p, unsigned ch, unsigned frames) { a.process(p, ch, frames); },
            [&](float* const* p, unsigned ch, unsigned frames) { b.process(p, ch, frames); });
        if (!completed_at && et.complete()) completed_at = at + n;
    }

    for (float v : out) if (!std::isfinite(v)) any_nan = true;

    const float max_d = max_derivative(out, start_latency + 100, total);
    const double transition_cents = max_cents_deviation(out, start_latency + 100, start_latency + 400, 440.0);
    const double post_cents = max_cents_deviation(out, completed_at, total, 440.0);
    const float transition_rms = rms_between(out, start_latency + 100, completed_at);
    const float post_rms = rms_between(out, completed_at, total);
    const bool level_ok = transition_rms > 0.20f && transition_rms < 0.35f &&
                          post_rms > 0.20f && post_rms < 0.35f;
    const bool ok = et.complete() && saw_post_drain && released_early &&
                    a.calls_while_poisoned == 0 && !any_nan && level_ok &&
                    transition_cents < 5.0 && post_cents < 5.0 &&
                    completed_at <= start_latency + n_max + n_fade + kBlock &&
                    et.current_delay_samples() == 0 && et.effective_latency_samples() == 0;
    std::printf("TEST post_drain_%u_to_0 ok=%d saw_post_drain=%d poisoned_calls=%llu completed_at=%u max_deriv=%.5f nan=%d zc=%.2f/%.2f rms=%.4f/%.4f\n",
                start_latency, ok, saw_post_drain, (unsigned long long)a.calls_while_poisoned, completed_at, max_d, any_nan,
                transition_cents, post_cents, transition_rms, post_rms);
    return ok;
}

// Test 3: 0 -> 1024 continuous 0 dBFS A-major organ chord (440, 554.37, 659.25 Hz), T_max = 250 ms.
bool test_organ_chord_0_to_1024() {
    const unsigned n_max = kRate / 4; // 12000 samples = 250 ms
    const unsigned n_fade = 480;      // 10 ms
    const unsigned total = 18000;
    ElasticTransition et;
    et.prepare(ElasticTransition::kMaxDelta, 2, kRate);

    DelayGraph a, b;
    a.prepare(0, 2);
    b.prepare(1024, 2);

    std::vector<float> input(total, 0.f);
    for (unsigned i = 0; i < total; ++i) {
        const double t = double(i) / double(kRate);
        input[i] = float((std::sin(2.0 * kPi * 440.0 * t) +
                          std::sin(2.0 * kPi * 554.37 * t) +
                          std::sin(2.0 * kPi * 659.25 * t)) / 3.0);
    }
    std::vector<float> left = input, right = input;

    et.trigger(0, 1024, n_fade, n_max);
    unsigned completed_at = 0;

    g_alloc_count.store(0);
    g_track_allocs.store(true);
    for (unsigned at = 0; at < total; at += kBlock) {
        const unsigned n = std::min(kBlock, total - at);

        float* ptrs[] = {left.data() + at, right.data() + at};
        et.process(ptrs, 2, n,
            [&](float* const* p, unsigned ch, unsigned frames) { a.process(p, ch, frames); },
            [&](float* const* p, unsigned ch, unsigned frames) { b.process(p, ch, frames); });
        if (!completed_at && et.complete()) completed_at = at + n;
    }
    g_track_allocs.store(false);
    const uint64_t allocs = g_alloc_count.load();

    unsigned where = 0;
    const float max_d = max_derivative(left, 200, total, &where);
    // Measure steady-state pitch after transition completes and across full chord.
    const double c440_all = measure_chord_max_cents_deviation(left, 500, total, 440.0);
    const double c554_all = measure_chord_max_cents_deviation(left, 500, total, 554.37);
    const double c659_all = measure_chord_max_cents_deviation(left, 500, total, 659.25);
    const double c440_post = measure_chord_max_cents_deviation(left, completed_at, total, 440.0);
    const double c554_post = measure_chord_max_cents_deviation(left, completed_at, total, 554.37);
    const double c659_post = measure_chord_max_cents_deviation(left, completed_at, total, 659.25);
    const double max_post_cents = std::max({c440_post, c554_post, c659_post});
    const bool ok = et.complete() && completed_at <= n_max + n_fade + kBlock &&
                    max_d < 0.25f && max_post_cents <= 5.0 && allocs == 0 &&
                    et.current_delay_samples() == 0 && et.effective_latency_samples() == 1024;
    std::printf("TEST organ_chord_0_to_1024 ok=%d completed_at=%u limit=%u max_deriv=%.5f@%u all_cents(440/554/659)=%.2f/%.2f/%.2f post_cents(440/554/659)=%.2f/%.2f/%.2f allocs=%llu\n",
                ok, completed_at, n_max + n_fade, max_d, where, c440_all, c554_all, c659_all, c440_post, c554_post, c659_post, (unsigned long long)allocs);
    return ok;
}

// Test 4: Rapid 10 Hz A -> B -> A -> B re-trigger burst.
bool test_rapid_retrigger_burst() {
    const unsigned n_max = 12000;
    const unsigned n_fade = 240;
    const unsigned period = kRate / 10; // 10 Hz = 4800 samples per trigger
    const unsigned bursts = 4;
    const unsigned tail = 16000;
    const unsigned total = bursts * period + tail;

    ElasticTransition et;
    et.prepare(ElasticTransition::kMaxDelta, 1, kRate);

    DelayGraph a, b;
    a.prepare(0, 1);
    b.prepare(1024, 1);

    std::vector<float> input(total, 0.f);
    for (unsigned i = 0; i < total; ++i) {
        input[i] = float(0.4 * std::sin(2.0 * kPi * 440.0 * double(i) / double(kRate)));
    }
    const float* hp[] = {input.data()};
    b.prime(hp, 1, 1024);
    std::vector<float> out = input;

    unsigned prev_eff = 0;
    bool leff_valid = true;
    unsigned max_eff_seen = 0;
    bool active_b = false;
    bool target_b = false;
    unsigned next_trigger = 0;
    DelayGraph* cur_old = &a;
    DelayGraph* cur_next = &b;

    for (unsigned at = 0; at < total; at += kBlock) {
        if (at < bursts * period && at >= next_trigger) {
            next_trigger += period;
            const unsigned old_l = target_b ? 1024u : 0u;
            target_b = !target_b;
            const unsigned new_l = target_b ? 1024u : 0u;
            cur_old = active_b ? &b : &a;
            cur_next = target_b ? &b : &a;
            if (cur_next != cur_old) cur_next->prepare(new_l,1);
            const unsigned eff_before = et.effective_latency_samples();
            if (!et.trigger(old_l, new_l, n_fade, n_max)) leff_valid = false;
            const unsigned eff_after = et.effective_latency_samples();
            if (at > 0 && eff_before != eff_after) leff_valid = false;
        }
        const unsigned n = std::min(kBlock, total - at);
        float* ptrs[] = {out.data() + at};
        et.process(ptrs, 1, n,
            [&](float* const* p, unsigned ch, unsigned frames) { cur_old->process(p, ch, frames); },
            [&](float* const* p, unsigned ch, unsigned frames) { cur_next->process(p, ch, frames); });

        if (et.complete() || et.phase() == ElasticTransition::Phase::PostDrain) {
            active_b = target_b;
        }
        const unsigned eff = et.effective_latency_samples();
        max_eff_seen = std::max(max_eff_seen, eff);
        prev_eff = eff;
    }

    unsigned where = 0;
    const float max_d = max_derivative(out, 200, total, &where);
    const double transition_cents = max_cents_deviation(out, 200, 1000, 440.0);
    const double final_cents = max_cents_deviation(out, total - 2000, total, 440.0);
    const float transition_rms = rms_between(out, 200, total);
    const float final_rms = rms_between(out, total - 2000, total);
    const bool level_ok = transition_rms > 0.20f && transition_rms < 0.35f &&
                          final_rms > 0.20f && final_rms < 0.35f;
    const bool ok = leff_valid && et.complete() && et.current_delay_samples() == 0 &&
                    max_eff_seen <= 1024u && max_d < 0.25f && prev_eff == 0 && level_ok &&
                    transition_cents < 5.0 && final_cents < 5.0;
    std::printf("TEST rapid_retrigger_10hz ok=%d leff_continuous=%d max_eff=%u final_delay=%u final_eff=%u max_deriv=%.5f@%u complete=%d zc=%.2f/%.2f rms=%.4f/%.4f\n",
                ok, leff_valid, max_eff_seen, et.current_delay_samples(), prev_eff, max_d, where, et.complete(),
                transition_cents, final_cents, transition_rms, final_rms);
    return ok;
}

// Test 5: Pink noise / transient coherence fallback completes without stalling.
bool test_pink_noise_fallback() {
    const unsigned n_max = 6000;
    const unsigned n_fade = 256;
    const unsigned total = 10000;
    ElasticTransition et;
    et.prepare(ElasticTransition::kMaxDelta, 1, kRate);

    DelayGraph a, b;
    a.prepare(0, 1);
    b.prepare(1024, 1);

    PinkNoise rng;
    std::vector<float> out(total, 0.f);
    for (unsigned i = 0; i < total; ++i) {
        out[i] = rng.next();
        if (i % 1500 == 100) out[i] = 0.9f;
    }

    et.trigger(0, 1024, n_fade, n_max);
    unsigned completed_at = 0;
    bool any_nan = false;

    for (unsigned at = 0; at < total; at += kBlock) {
        const unsigned n = std::min(kBlock, total - at);
        float* ptrs[] = {out.data() + at};
        et.process(ptrs, 1, n,
            [&](float* const* p, unsigned ch, unsigned frames) { a.process(p, ch, frames); },
            [&](float* const* p, unsigned ch, unsigned frames) { b.process(p, ch, frames); });
        if (!completed_at && et.complete()) completed_at = at + n;
    }

    for (float v : out) if (!std::isfinite(v)) any_nan = true;

    const bool ok = et.complete() && !any_nan && completed_at <= n_max + n_fade + kBlock &&
                    et.current_delay_samples() == 0 && et.effective_latency_samples() == 1024;
    std::printf("TEST pink_noise_fallback ok=%d completed_at=%u limit=%u nan=%d\n",
                ok, completed_at, n_max + n_fade, any_nan);
    return ok;
}

// Test 6: Strict allocation-free assertion across full lifecycle.
bool test_zero_allocations_process() {
    ElasticTransition et;
    et.prepare(ElasticTransition::kMaxDelta, 2, kRate);

    DelayGraph a, b;
    a.prepare(0, 2);
    b.prepare(1024, 2);

    std::array<float, kBlock> l{}, r{};
    l.fill(0.25f);
    r.fill(-0.25f);
    float* ptrs[] = {l.data(), r.data()};

    g_alloc_count.store(0);
    g_track_allocs.store(true);

    const bool first_triggered = et.trigger(0, 1024, 256, 4000);
    for (unsigned i = 0; i < 60; ++i) {
        et.process(ptrs, 2, kBlock,
            [&](float* const* p, unsigned ch, unsigned frames) { a.process(p, ch, frames); },
            [&](float* const* p, unsigned ch, unsigned frames) { b.process(p, ch, frames); });
    }
    const bool first_settled = et.complete() && et.current_delay_samples() == 0 &&
                               et.effective_latency_samples() == 1024;
    const unsigned second_old_latency = et.effective_latency_samples();
    const bool second_triggered = et.trigger(second_old_latency, 0, 256, 4000);
    for (unsigned i = 0; i < 60; ++i) {
        et.process(ptrs, 2, kBlock,
            [&](float* const* p, unsigned ch, unsigned frames) { b.process(p, ch, frames); },
            [&](float* const* p, unsigned ch, unsigned frames) { a.process(p, ch, frames); });
    }

    g_track_allocs.store(false);
    const uint64_t allocs = g_alloc_count.load();
    const bool ok = allocs == 0 && first_triggered && first_settled && second_triggered &&
                    et.complete() && et.current_delay_samples() == 0 &&
                    et.effective_latency_samples() == 0;
    std::printf("TEST zero_allocs_process ok=%d allocs=%llu first_settled=%d second_old=%u\n",
                ok, (unsigned long long)allocs, first_settled, second_old_latency);
    return ok;
}

bool test_large_delta_and_equal_latency() {
    constexpr unsigned total = 24000;
    constexpr unsigned fade = 256;
    constexpr unsigned max_slew = 16000;
    ElasticTransition et;
    et.prepare(ElasticTransition::kMaxDelta, 1, kRate);
    DelayGraph a, b;
    a.prepare(0, 1);
    b.prepare(4096, 1);
    std::vector<float> input(total), out(total);
    for (unsigned i = 0; i < total; ++i)
        input[i] = out[i] = float(0.35 * std::sin(2.0 * kPi * 440.0 * double(i) / double(kRate)));

    const bool triggered = et.trigger(0, 4096, fade, max_slew);
    unsigned completed_at = 0;
    bool primed = false;
    for (unsigned at = 0; at < total; at += kBlock) {
        const unsigned n = std::min(kBlock, total - at);
        if (et.phase() == ElasticTransition::Phase::Crossfade) primed = true;
        float* ptrs[] = {out.data() + at};
        et.process(ptrs, 1, n,
            [&](float* const* p, unsigned ch, unsigned frames) { a.process(p, ch, frames); },
            [&](float* const* p, unsigned ch, unsigned frames) { b.process(p, ch, frames); });
        if (!completed_at && et.complete()) completed_at = at + n;
    }
    bool finite = true;
    for (float v : out) finite = finite && std::isfinite(v);
    const bool large_ok = triggered && et.complete() && finite && primed &&
                          completed_at <= max_slew + fade + kBlock &&
                          et.current_delay_samples() == 0 && et.effective_latency_samples() == 4096;

    constexpr unsigned equal_total = 6000;
    ElasticTransition equal;
    equal.prepare(ElasticTransition::kMaxDelta, 1, kRate);
    DelayGraph ea, eb;
    ea.prepare(512, 1);
    eb.prepare(512, 1);
    std::vector<float> equal_input(equal_total), equal_out(equal_total);
    for (unsigned i = 0; i < equal_total; ++i)
        equal_input[i] = equal_out[i] = float(0.3 * std::sin(2.0 * kPi * 440.0 * double(i) / double(kRate)));
    std::vector<float> zeros(512, 0.f);
    const float* history[] = {zeros.data()};
    ea.prime(history, 1, 512);
    eb.prime(history, 1, 512);
    const bool equal_triggered = equal.trigger(512, 512, fade, 4000);
    unsigned equal_completed = 0;
    for (unsigned at = 0; at < equal_total; at += kBlock) {
        const unsigned n = std::min(kBlock, equal_total - at);
        float* ptrs[] = {equal_out.data() + at};
        equal.process(ptrs, 1, n,
            [&](float* const* p, unsigned ch, unsigned frames) { ea.process(p, ch, frames); },
            [&](float* const* p, unsigned ch, unsigned frames) { eb.process(p, ch, frames); });
        if (!equal_completed && equal.complete()) equal_completed = at + n;
    }
    const bool equal_ok = equal_triggered && equal.complete() && equal_completed <= 512 + fade + kBlock &&
                          equal.current_delay_samples() == 0 && equal.effective_latency_samples() == 512;
    std::printf("TEST large_equal large=%d completed=%u equal=%d equal_completed=%u\n",
                large_ok, completed_at, equal_ok, equal_completed);
    return large_ok && equal_ok;
}

bool test_rejected_delta_preserves_state() {
    ElasticTransition increasing;
    increasing.prepare(64, 1, kRate);
    const bool accepted = increasing.trigger(0, 128, 256, 4000);
    const bool increasing_ok = !accepted && increasing.complete() &&
                               increasing.effective_latency_samples() == 0 &&
                               increasing.phase() == ElasticTransition::Phase::Settled;

    ElasticTransition decreasing;
    decreasing.prepare(64, 1, kRate);
    const bool equal_started = decreasing.trigger(128, 128, 1, 4000);
    std::array<float,129> samples{};
    float* ptrs[] = {samples.data()};
    decreasing.process(ptrs, 1, samples.size(),
        [](float* const*, unsigned, unsigned) {},
        [](float* const*, unsigned, unsigned) {});
    const bool settled = equal_started && decreasing.complete() &&
                         decreasing.effective_latency_samples() == 128;
    const bool decreasing_accepted = decreasing.trigger(128, 0, 256, 4000);
    const bool decreasing_ok = settled && !decreasing_accepted && decreasing.complete() &&
                               decreasing.effective_latency_samples() == 128 &&
                               decreasing.phase() == ElasticTransition::Phase::Settled;
    std::printf("TEST rejected_delta increasing=%d decreasing=%d\n", increasing_ok, decreasing_ok);
    return increasing_ok && decreasing_ok;
}

bool test_eight_channels() {
    constexpr unsigned channels = 8;
    constexpr unsigned total = 12000;
    constexpr unsigned fade = 256;
    constexpr unsigned max_slew = 12000;
    ElasticTransition et;
    et.prepare(ElasticTransition::kMaxDelta, channels, kRate);
    DelayGraph a, b;
    a.prepare(0, channels);
    b.prepare(1024, channels);
    std::array<std::vector<float>, channels> input, out;
    for (unsigned c = 0; c < channels; ++c) {
        input[c].resize(total);
        out[c].resize(total);
        for (unsigned i = 0; i < total; ++i)
            input[c][i] = out[c][i] = float(0.2 * std::sin(2.0 * kPi * 440.0 * double(i) / double(kRate) + 0.1 * c));
    }
    const bool triggered = et.trigger(0, 1024, fade, max_slew);
    unsigned completed_at = 0;
    bool primed = false;
    for (unsigned at = 0; at < total; at += kBlock) {
        const unsigned n = std::min(kBlock, total - at);
        if (et.phase() == ElasticTransition::Phase::Crossfade) primed = true;
        std::array<float*, channels> ptrs{};
        for (unsigned c = 0; c < channels; ++c) ptrs[c] = out[c].data() + at;
        et.process(ptrs.data(), channels, n,
            [&](float* const* p, unsigned ch, unsigned frames) { a.process(p, ch, frames); },
            [&](float* const* p, unsigned ch, unsigned frames) { b.process(p, ch, frames); });
        if (!completed_at && et.complete()) completed_at = at + n;
    }
    bool finite = true;
    for (unsigned c = 0; c < channels; ++c)
        for (float v : out[c]) finite = finite && std::isfinite(v);
    const bool ok = triggered && et.complete() && finite && primed &&
                    completed_at <= max_slew + fade + kBlock &&
                    et.current_delay_samples() == 0 && et.effective_latency_samples() == 1024;
    std::printf("TEST eight_channels ok=%d completed=%u\n", ok, completed_at);
    return ok;
}

bool test_silence_and_sample_rates() {
    auto run_case = [](unsigned rate, bool silent) {
        constexpr unsigned total = 12000;
        constexpr unsigned fade = 256;
        constexpr unsigned max_slew = 12000;
        ElasticTransition et;
        et.prepare(ElasticTransition::kMaxDelta, 1, rate);
        DelayGraph a, b;
        a.prepare(0, 1);
        b.prepare(1024, 1);
        std::vector<float> input(total, 0.f), out(total, 0.f);
        if (!silent) {
            for (unsigned i = 0; i < total; ++i)
                input[i] = out[i] = float(0.3 * std::sin(2.0 * kPi * 440.0 * double(i) / double(rate)));
        }
        const bool triggered = et.trigger(0, 1024, fade, max_slew);
        unsigned completed_at = 0;
        bool primed = false;
        for (unsigned at = 0; at < total; at += kBlock) {
            const unsigned n = std::min(kBlock, total - at);
            if (et.phase() == ElasticTransition::Phase::Crossfade) primed = true;
            float* ptrs[] = {out.data() + at};
            et.process(ptrs, 1, n,
                [&](float* const* p, unsigned ch, unsigned frames) { a.process(p, ch, frames); },
                [&](float* const* p, unsigned ch, unsigned frames) { b.process(p, ch, frames); });
            if (!completed_at && et.complete()) completed_at = at + n;
        }
        bool finite = true;
        bool zero = true;
        for (float v : out) {
            finite = finite && std::isfinite(v);
            zero = zero && v == 0.f;
        }
        const bool ok = triggered && et.complete() && finite && primed && (silent ? zero : true) &&
                        completed_at <= max_slew + fade + kBlock &&
                        et.current_delay_samples() == 0 && et.effective_latency_samples() == 1024;
        std::printf("TEST rate_%u_silence_%d ok=%d completed=%u\n", rate, silent, ok, completed_at);
        return ok;
    };
    const bool silence_ok = run_case(kRate, true);
    const bool rate_441_ok = run_case(44100, false);
    const bool rate_96_ok = run_case(96000, false);
    return silence_ok && rate_441_ok && rate_96_ok;
}

bool test_frame_sizes() {
    ElasticTransition et;
    et.prepare(ElasticTransition::kMaxDelta, 2, kRate);
    const bool triggered = et.trigger(0, 0, 256, 4000);
    std::array<float, 512> left{}, right{};
    float* ptrs[] = {left.data(), right.data()};
    unsigned next_frames = 0;
    const auto old_fn = [](float* const*, unsigned, unsigned) {};
    const auto next_fn = [&](float* const*, unsigned, unsigned frames) { next_frames += frames; };
    et.process(ptrs, 2, 0, old_fn, next_fn);
    const bool zero_ok = next_frames == 0;
    et.process(ptrs, 2, 256, old_fn, next_fn);
    et.process(ptrs, 2, 37, old_fn, next_fn);
    et.process(ptrs, 2, 300, old_fn, next_fn);
    const bool ok = triggered && zero_ok && next_frames == 593 && et.complete() &&
                    et.current_delay_samples() == 0 && et.effective_latency_samples() == 0;
    std::printf("TEST frame_sizes ok=%d next_frames=%u\n", ok, next_frames);
    return ok;
}

// A real graph modifies its input in place and a newly prepared graph has
// no history. Use distinguishable gains and a unique input ramp to catch
// reprocessing at phase boundaries, corrupt inputs and cold-path dropouts.
bool test_callback_sample_ownership() {
    auto run = [](unsigned old_lat, unsigned new_lat) {
        constexpr unsigned total = 26000, block = 173;
        ElasticTransition et;
        et.prepare(ElasticTransition::kMaxDelta, 1, kRate);
        DelayGraph old, next;
        old.prepare(old_lat, 1);
        next.prepare(new_lat, 1);
        auto signal = [](int i) { return .3f + float(i + 2048) * .000004f; };
        std::vector<float> before(old_lat);
        for (unsigned j=0;j<old_lat;++j) before[j]=signal(int(j)-int(old_lat));
        const float* history[]={before.data()};
        old.prime(history,1,old_lat);
        std::vector<float> input(total), output(total);
        for(unsigned i=0;i<total;++i) input[i]=output[i]=signal(int(i));
        bool ok=et.trigger(old_lat,new_lat,480,12000);
        unsigned old_at=0, next_at=0, settled=0;
        bool next_started=false;
        for(unsigned at=0;at<total;at+=block) {
            const unsigned n=std::min(block,total-at);
            float* p[]={output.data()+at};
            auto process=[&](DelayGraph& g, float gain, unsigned& pos,
                             float* const* samples,unsigned ch,unsigned frames) {
                for(unsigned j=0;j<frames;++j) {
                    if(pos>=total || samples[0][j]!=input[pos]) ok=false;
                    ++pos;
                }
                g.process(samples,ch,frames);
                for(unsigned j=0;j<frames;++j) samples[0][j]*=gain;
            };
            et.process(p,1,n,
                [&](float*const* q,unsigned ch,unsigned f){process(old,.25f,old_at,q,ch,f);},
                [&](float*const* q,unsigned ch,unsigned f){
                    if(!next_started) {
                        auto it=std::find(input.begin()+at,input.begin()+at+n,q[0][0]);
                        if(it==input.begin()+at+n) {ok=false;next_at=at;}
                        else next_at=unsigned(it-input.begin());
                        next_started=true;
                    }
                    process(next,.75f,next_at,q,ch,f);
                });
            if(et.complete()&&!settled) settled=at+n;
        }
        float min_out=1.f, max_error=0.f;
        for(unsigned j=0;j<total;++j) {
            min_out=std::min(min_out,output[j]);
            if(settled && j>settled+new_lat) max_error=std::max(max_error,
                std::abs(output[j]-.75f*input[j-new_lat]));
        }
        ok &= settled>0 && next_started && next_at==total && old_at<total &&
              min_out>.065f && max_error<1e-6f;
        std::printf("TEST callback_ownership %u->%u ok=%d old=%u new=%u settled=%u min=%g err=%g\n",
                    old_lat,new_lat,ok,old_at,next_at,settled,min_out,max_error);
        return ok;
    };
    const bool rising=run(0,1024), falling=run(1024,0);
    return rising&&falling;
}

bool test_full_delay_boundary() {
    constexpr unsigned max=ElasticTransition::kMaxDelta;
    ElasticTransition et;
    et.prepare(max,1,kRate);
    bool ok=et.trigger(0,max,256,48000);
    std::array<float,173> zero{};
    const auto no_op=[](float*const*,unsigned,unsigned){};
    unsigned frames=0;
    for(;frames<90000 && !et.complete();frames+=zero.size()) {
        float* p[]={zero.data()};
        et.process(p,1,zero.size(),no_op,no_op);
    }
    ok &= et.complete() && et.effective_latency_samples()==max;
    std::printf("TEST full_delay_boundary ok=%d frames=%u\n",ok,frames);
    return ok;
}

} // namespace

int main() {
    bool ok = true;
    ok &= test_gapped_sine_0_to_1024();
    ok &= test_post_drain_early_release(24);
    ok &= test_post_drain_early_release(1024);
    ok &= test_organ_chord_0_to_1024();
    ok &= test_rapid_retrigger_burst();
    ok &= test_pink_noise_fallback();
    ok &= test_zero_allocations_process();
    ok &= test_large_delta_and_equal_latency();
    ok &= test_rejected_delta_preserves_state();
    ok &= test_eight_channels();
    ok &= test_silence_and_sample_rates();
    ok &= test_frame_sizes();
    ok &= test_callback_sample_ownership();
    ok &= test_full_delay_boundary();
    std::printf("ELASTIC_TRANSITION_ALL_OK=%d\n", ok);
    return ok ? 0 : 1;
}
