#pragma once
#include "fractional_delay.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace hyperdsp {
// Fixed output latency is a deliberate graph configuration. The old path
// never changes its delay at the moment of a crossfade.
class GraphOutputDelay {
    FractionalDelay line_;
    unsigned extra_=0,channels_=0;
public:
    void prepare(unsigned extra,unsigned channels){
        extra_=extra;channels_=std::min(channels,8u);
        if(extra_)line_.prepare_samples(extra_,channels_);
    }
    void process(float*const* p,unsigned channels,unsigned frames){
        if(!extra_||!p)return;
        // Never write past the prepared channel bound; surplus planes
        // pass through untouched rather than corrupting the delay line.
        channels=std::min(channels,channels_);
        for(unsigned j=0;j<frames;++j){
            for(unsigned c=0;c<channels;++c){
                const float x=p[c]?p[c][j]:0.f;
                const float y=line_.read(c,float(extra_));
                line_.write(c,x);if(p[c])p[c][j]=y;
            }
            line_.advance();
        }
    }
};
class GraphCrossfade {
    static constexpr unsigned chunk=256;
    std::array<std::array<float,chunk>,8> scratch_{};
    unsigned warm_,duration_,elapsed_=0;
public:
    GraphCrossfade(unsigned warm,unsigned duration):warm_(warm),duration_(duration){}
    bool complete()const{return !warm_&&elapsed_>=duration_;}
    template<class Old,class Next>
    void process(float*const* p,unsigned channels,unsigned frames,Old old,Next next){
        if(!p)return;
        channels=std::min(channels,8u); // scratch planes are fixed at 8
        for(unsigned at=0;at<frames;){
            unsigned n=std::min(chunk,frames-at);
            std::array<float*,8> input{},previous{};
            for(unsigned c=0;c<channels;++c)input[c]=p[c]?p[c]+at:nullptr;
            if(complete()){next(input.data(),channels,n);at+=n;continue;}
            // Stop running the retired graph precisely at the end of fade.
            n=std::min(n,warm_?warm_:duration_-elapsed_);
            for(unsigned c=0;c<channels;++c){
                previous[c]=scratch_[c].data();
                if(input[c])std::copy_n(input[c],n,previous[c]);
                else std::fill_n(previous[c],n,0.f);
            }
            old(previous.data(),channels,n);next(input.data(),channels,n);
            for(unsigned j=0;j<n;++j){
                float t=0.f;
                if(warm_)--warm_;
                else t=float(++elapsed_)/float(duration_);
                for(unsigned c=0;c<channels;++c)if(input[c])
                    input[c][j]=std::lerp(previous[c][j],input[c][j],t);
            }
            at+=n;
        }
    }
};

// Merged ElasticTransition + Zero-Doppler AMDF-Locked Hopping Bus.
//
// Persistent bus invariant:
//   L_eff(n) = native_latency_samples() + current_delay_samples()
//
// Asymmetric two-phase protocol:
//   - PreEqualize (when L_B > L_eff): hop delay UP on active graph A until L_eff == L_B.
//   - Crossfade: run A and B time-aligned at L_eff and crossfade with raised cosine.
//   - PostDrain  (when L_B < L_eff): immediately release Graph A ownership
//                (requires_old_graph() == false) and hop delay DOWN on B to d == 0.
//   - Settled: d == 0, L_eff == L_active, zero extra delay.
//
// All memory is pre-allocated on the control thread via prepare().
// Zero heap allocations, mutexes, or syscalls on the audio thread.
class ElasticTransition {
public:
    static constexpr unsigned kMaxDelta = 16384;
    static constexpr unsigned kMaxChannels = 8;
    static constexpr unsigned kChunk = 256;

    enum class Phase : unsigned {
        Settled = 0,
        PreEqualize = 1,
        Crossfade = 2,
        PostDrain = 3,
    };

private:
    static constexpr double kPi = 3.14159265358979323846;
    static constexpr unsigned kWindowLen = 64;
    static constexpr unsigned kMinLag = 32;
    static constexpr unsigned kMaxSearchLag = 1024;
    // A 128-sample raised-cosine splice bounds the extra step of a
    // fully incoherent tap blend to ~pi/128 of the tap difference
    // (measured 997 Hz decreasing-latency max step 0.157 -> 0.131,
    // natural step 0.130); 32 samples allowed roughly 4x that.
    static constexpr unsigned kMinSpliceLen = 128;
    static constexpr unsigned kMaxSpliceLen = 192;
    static constexpr unsigned kFallbackSpliceLen = 128;
    static constexpr float kSlopeWeight = 0.5f;
    static constexpr float kSilenceRms = 0.002f;      // ~ -54 dBFS
    static constexpr float kLockCostThreshold = 0.08f; // normalized AMDF lock

    struct DelayChamber {
        std::vector<float> data;
        std::vector<float> mono;
        unsigned length = 0;
        unsigned channels = 0;
        unsigned pos = 0;
        unsigned history = 0;

        void prepare(unsigned max_delay, unsigned ch) {
            channels = std::clamp(ch, 1u, kMaxChannels);
            length = std::max(1u, max_delay) + 4u;
            data.assign(size_t(length) * channels, 0.f);
            mono.assign(length, 0.f);
            pos = 0;
            history = 0;
        }
        void clear() noexcept {
            pos = 0;
            history = 0;
        }
        void write(unsigned c, float v) noexcept {
            if (c < channels && length) data[size_t(c) * length + pos] = v;
        }
        void write_mono(float v) noexcept {
            if (length) mono[pos] = v;
        }
        float read_int(unsigned c, unsigned delay) const noexcept {
            if (c >= channels || !length) return 0.f;
            if (delay > history) return 0.f;
            if (delay >= length) delay = length - 1;
            const unsigned idx = pos >= delay ? pos - delay : pos + length - delay;
            return data[size_t(c) * length + idx];
        }
        float read_mono(unsigned delay) const noexcept {
            if (!length || delay > history) return 0.f;
            if (delay >= length) delay = length - 1;
            const unsigned idx = pos >= delay ? pos - delay : pos + length - delay;
            return mono[idx];
        }
        void advance() noexcept {
            if (!length) return;
            if (++pos == length) pos = 0;
            if (history < length - 1) ++history;
        }
    };

    DelayChamber chamber_;
    DelayChamber alt_chamber_;
    std::vector<float> amdf_;
    std::array<std::array<float, kChunk>, kMaxChannels> scratch_a_{};
    std::array<std::array<float, kChunk>, kMaxChannels> scratch_b_{};

    unsigned max_delta_ = 0;
    unsigned channels_ = 0;
    unsigned rate_ = 48000;

    Phase phase_ = Phase::Settled;
    unsigned active_latency_ = 0;
    unsigned target_latency_ = 0;
    unsigned current_delay_ = 0;
    unsigned target_delay_ = 0;

    unsigned warm_remaining_ = 0;
    unsigned fade_duration_ = 0;
    unsigned fade_elapsed_ = 0;
    unsigned crossfade_delay_a_ = 0;
    unsigned crossfade_delay_b_ = 0;
    unsigned pending_post_delay_ = 0;

    // Zero-Doppler AMDF-locked hop/splice state
    unsigned slew_budget_ = 0;
    unsigned slew_elapsed_ = 0;
    unsigned hops_since_reset_ = 0;
    unsigned search_wait_ = 0;
    unsigned amdf_warm_ = 0;
    unsigned amdf_base_delay_ = 0;
    unsigned max_lag_active_ = 0;
    bool splice_active_ = false;
    unsigned splice_elapsed_ = 0;
    unsigned splice_len_ = kMinSpliceLen;
    unsigned splice_target_delay_ = 0;
    bool amdf_initialized_ = false;

    static float raised_cosine(float t) noexcept {
        t = std::clamp(t, 0.f, 1.f);
        return 0.5f * (1.f - float(std::cos(kPi * double(t))));
    }

    void reset_amdf() noexcept {
        amdf_initialized_ = false;
        amdf_warm_ = 0;
        search_wait_ = 0;
        max_lag_active_ = 0;
    }

    void init_slew(unsigned target_d, unsigned max_slew_samples) noexcept {
        target_delay_ = std::min(target_d, max_delta_);
        slew_budget_ = std::max(1u, max_slew_samples);
        slew_elapsed_ = 0;
        hops_since_reset_ = 0;
        // An in-flight splice keeps blending to its target across a
        // re-trigger; cancelling it would jump back to the old tap.
        reset_amdf();
    }

    void begin_splice(unsigned new_delay, unsigned len) noexcept {
        new_delay = std::min(new_delay, max_delta_);
        if (new_delay == current_delay_) return;
        splice_active_ = true;
        splice_elapsed_ = 0;
        splice_target_delay_ = new_delay;
        splice_len_ = std::max(8u, len);
        reset_amdf();
        ++hops_since_reset_;
    }

    // Slope-weighted sample difference between (d_a) and (d_b) on mono ring.
    float pair_diff(unsigned d_a, unsigned d_b) const noexcept {
        const float xa = chamber_.read_mono(d_a);
        const float xb = chamber_.read_mono(d_b);
        const float dxa = xa - chamber_.read_mono(d_a + 1);
        const float dxb = xb - chamber_.read_mono(d_b + 1);
        return std::fabs(xa - xb) + kSlopeWeight * std::fabs(dxa - dxb);
    }

    // Compute local energy and slope energy in window starting at d_a.
    void window_energy(unsigned d_a, float& rms, float& norm) const noexcept {
        float sum_sq = 0.f;
        float sum_abs = 0.f;
        for (unsigned k = 0; k < kWindowLen; ++k) {
            const float x = chamber_.read_mono(d_a + k);
            const float dx = x - chamber_.read_mono(d_a + k + 1);
            sum_sq += x * x;
            sum_abs += std::fabs(x) + kSlopeWeight * std::fabs(dx);
        }
        rms = std::sqrt(sum_sq / float(kWindowLen));
        // Scale to average per-sample expected mismatch magnitude (~2 * mean |x|).
        norm = std::max(1e-6f, 2.f * (sum_abs / float(kWindowLen)));
    }

    // Evaluate O(1) rolling slope-weighted AMDF and decide whether to hop.
    void update_and_maybe_hop() noexcept {
        if (current_delay_ == target_delay_ || splice_active_) return;

        ++slew_elapsed_;
        ++search_wait_;

        const bool growing = target_delay_ > current_delay_;
        const unsigned remaining = growing
            ? (target_delay_ - current_delay_)
            : (current_delay_ - target_delay_);
        const unsigned avail_history = chamber_.history;

        // Compute remaining slew budget before we must finish.
        const unsigned budget_left = slew_budget_ > slew_elapsed_
            ? (slew_budget_ - slew_elapsed_)
            : 0u;

        // Energy gate: if input window is essentially silent, hop immediately.
        // Only apply when target delay is actually populated in history.
        const bool can_read_target = avail_history >= target_delay_ + kWindowLen;
        const bool can_read_cur = avail_history >= current_delay_ + kWindowLen + 1u;
        if (can_read_cur) {
            float rms = 0.f;
            float norm = 1.f;
            window_energy(current_delay_, rms, norm);

            if (rms < kSilenceRms && (can_read_target || !growing)) {
                const unsigned step = growing
                    ? std::min(remaining, avail_history > current_delay_ ? avail_history - current_delay_ : 0u)
                    : remaining;
                if (step > 0) {
                    const unsigned next_d = growing ? current_delay_ + step : current_delay_ - step;
                    begin_splice(next_d, kMinSpliceLen);
                    return;
                }
            }

            // Determine allowable lag search range in the direction of motion.
            unsigned max_lag = std::min(remaining, kMaxSearchLag);
            if (growing) {
                const unsigned max_by_hist = avail_history > (current_delay_ + kWindowLen + 2u)
                    ? (avail_history - (current_delay_ + kWindowLen + 2u))
                    : 0u;
                max_lag = std::min(max_lag, max_by_hist);
            } else {
                max_lag = std::min(max_lag, current_delay_);
            }

            // If we're out of slew budget (deadline fallback), make immediate progress.
            const unsigned reserve_for_splice = kFallbackSpliceLen + 8u;
            const bool urgent = budget_left <= (remaining > 256u ? remaining / 4u + reserve_for_splice : reserve_for_splice * 2u);

            if (max_lag >= kMinLag && amdf_.size() > kMaxSearchLag) {
                const unsigned base_d = current_delay_;
                if (!amdf_initialized_ || amdf_base_delay_ != base_d) {
                    amdf_base_delay_ = base_d;
                    amdf_initialized_ = true;
                    amdf_warm_ = 0;
                    max_lag_active_ = 0;
                }

                const unsigned active_before = max_lag_active_;

                // O(1) rolling update per lag for lags active before expansion.
                if (amdf_warm_ < kWindowLen) {
                    for (unsigned L = kMinLag; L <= active_before; ++L) {
                        const unsigned d_other = growing ? base_d + L : base_d - L;
                        amdf_[L] += pair_diff(base_d, d_other);
                    }
                    ++amdf_warm_;
                } else {
                    for (unsigned L = kMinLag; L <= active_before; ++L) {
                        const unsigned d_other = growing ? base_d + L : base_d - L;
                        const float enter = pair_diff(base_d, d_other);
                        const float leave = pair_diff(base_d + kWindowLen, d_other + kWindowLen);
                        float v = amdf_[L] + enter - leave;
                        amdf_[L] = v > 0.f ? v : 0.f;
                    }
                }

                // Seed only newly expanded lags from the window after this update.
                if (max_lag > active_before) {
                    const unsigned fill_n = std::min(amdf_warm_, kWindowLen);
                    for (unsigned L = std::max(kMinLag, active_before + 1u); L <= max_lag; ++L) {
                        float acc = 0.f;
                        const unsigned d_other = growing ? base_d + L : base_d - L;
                        for (unsigned k = 0; k < fill_n; ++k) {
                            acc += pair_diff(base_d + k, d_other + k);
                        }
                        amdf_[L] = acc;
                    }
                    max_lag_active_ = max_lag;
                }

                // Search for best lag once window is warm.
                const unsigned full_search_lag = std::min(remaining, kMaxSearchLag);
                if (amdf_warm_ >= kWindowLen && (max_lag_active_ >= full_search_lag || urgent)) {
                    unsigned best_lag = 0;
                    float best_cost = 1e9f;
                    for (unsigned L = kMinLag; L <= max_lag_active_; ++L) {
                        const float cost = (amdf_[L] / float(kWindowLen)) / norm;
                        if (cost < best_cost) {
                            best_cost = cost;
                            best_lag = L;
                        }
                    }

                    // Prefer a strong tonal lock (zero-Doppler exact cycle hop).
                    if (best_lag >= kMinLag && best_cost <= kLockCostThreshold) {
                        const unsigned next_d = growing ? base_d + best_lag : base_d - best_lag;
                        // Shorter splice when phase lock is very tight.
                        const unsigned s_len = best_cost < 0.08f ? kMinSpliceLen : kMaxSpliceLen;
                        begin_splice(next_d, s_len);
                        return;
                    }

                    // Coherence-gated fallback: if noise/transient prevents lock for
                    // too long, hop at the best lag we found so we never stall.
                    const unsigned patience = std::min(std::clamp(slew_budget_ / 4u, 256u, 1536u),
                                                       std::max(128u, budget_left / 3u));
                    if (search_wait_ >= patience || urgent) {
                        const unsigned hop = best_lag >= kMinLag ? best_lag : std::min(remaining, 256u);
                        const unsigned next_d = growing ? base_d + hop : base_d - hop;
                        begin_splice(next_d, kFallbackSpliceLen);
                        return;
                    }
                }
            }

            // Final remainder smaller than kMinLag, or deadline reached.
            if ((remaining < kMinLag && (!growing || can_read_target)) || urgent) {
                const unsigned max_step = growing
                    ? (avail_history > current_delay_ ? std::min(remaining, avail_history - current_delay_) : 0u)
                    : remaining;
                if (max_step > 0) {
                    const unsigned next_d = growing ? current_delay_ + max_step : current_delay_ - max_step;
                    const unsigned s_len = std::clamp(max_step, kMinSpliceLen, kMaxSpliceLen);
                    begin_splice(next_d, s_len);
                }
            }
        }
    }

    // Write one multi-channel sample into chamber_ and read one output sample
    // at current_delay_ (or raised-cosine blend during a micro-splice).
    void step_chamber_sample(float* const* out, unsigned channels, unsigned j) noexcept {
        float mono = 0.f;
        for (unsigned c = 0; c < channels; ++c) {
            const float x = out[c] ? out[c][j] : 0.f;
            chamber_.write(c, x);
            mono += x;
        }
        chamber_.write_mono(channels ? mono / float(channels) : 0.f);

        if (splice_active_) {
            const float t = float(splice_elapsed_ + 1u) / float(splice_len_);
            const float w = raised_cosine(t);
            for (unsigned c = 0; c < channels; ++c) {
                if (!out[c]) continue;
                const float a = chamber_.read_int(c, current_delay_);
                const float b = chamber_.read_int(c, splice_target_delay_);
                out[c][j] = a + w * (b - a);
            }
            if (++splice_elapsed_ >= splice_len_) {
                current_delay_ = splice_target_delay_;
                splice_active_ = false;
                splice_elapsed_ = 0;
            }
        } else {
            for (unsigned c = 0; c < channels; ++c) {
                if (out[c]) out[c][j] = chamber_.read_int(c, current_delay_);
            }
        }

        if (!splice_active_) {
            update_and_maybe_hop();
        }
        chamber_.advance();
    }

    void enter_crossfade(unsigned target_lat, unsigned fade_samples) noexcept {
        if (splice_active_) {
            // Crossfade reads a single tap; resolve to the nearer
            // splice endpoint so the tap jump is at most half the blend.
            if (splice_elapsed_ * 2u >= splice_len_) current_delay_ = splice_target_delay_;
            splice_active_ = false;
            splice_elapsed_ = 0;
        }
        const unsigned eff = effective_latency_samples();
        target_latency_ = target_lat;
        fade_duration_ = std::max(1u, fade_samples);
        fade_elapsed_ = 0;
        crossfade_delay_a_ = current_delay_;

        if (target_lat > eff) {
            phase_ = Phase::PreEqualize;
            init_slew(target_lat - active_latency_, slew_budget_);
            return;
        }

        // Decreasing (or equal) latency: align B up to eff, then PostDrain.
        const unsigned diff = eff - target_lat;
        crossfade_delay_b_ = diff;
        warm_remaining_ = diff;
        pending_post_delay_ = diff;
        alt_chamber_.clear();
        phase_ = Phase::Crossfade;
    }

public:
    void prepare(unsigned max_delta, unsigned channels, unsigned rate = 48000) {
        max_delta_ = std::clamp(max_delta, 1u, kMaxDelta);
        channels_ = std::clamp(channels, 1u, kMaxChannels);
        rate_ = std::max(1u, rate);
        chamber_.prepare(max_delta_, channels_);
        alt_chamber_.prepare(max_delta_, channels_);
        amdf_.assign(kMaxSearchLag + 1u, 0.f);
        phase_ = Phase::Settled;
        active_latency_ = 0;
        target_latency_ = 0;
        current_delay_ = 0;
        target_delay_ = 0;
        warm_remaining_ = 0;
        fade_duration_ = 0;
        fade_elapsed_ = 0;
        crossfade_delay_a_ = 0;
        crossfade_delay_b_ = 0;
        pending_post_delay_ = 0;
        splice_active_ = false;
        splice_elapsed_ = 0;
        reset_amdf();
    }

    // Begin (or re-trigger mid-transition) a transition from old_latency to new_latency.
    // Preserves L_eff(n) = L_active + d(n) across re-triggers with zero step clicks.
    // Returns false without changing state if the prepared delay budget cannot represent it.
    bool trigger(unsigned old_latency, unsigned new_latency, unsigned fade_samples, unsigned max_slew_samples) noexcept {
        const bool settled = phase_ == Phase::Settled;
        const unsigned active = settled ? old_latency : active_latency_;
        const uint64_t eff = settled ? old_latency : uint64_t(active_latency_) + current_delay_;
        const uint64_t required = new_latency > eff
            ? uint64_t(new_latency) - active
            : eff - new_latency;
        if (required > max_delta_) return false;

        // Initialize active_latency_ only when coming from Settled.
        if (settled) {
            active_latency_ = old_latency;
            current_delay_ = 0;
            target_delay_ = 0;
        }

        target_latency_ = new_latency;
        fade_duration_ = std::max(1u, fade_samples);
        slew_budget_ = std::max(1u, max_slew_samples);

        if (new_latency > eff) {
            // Need to grow bus delay so L_active + d == new_latency before crossfade.
            const unsigned desired_delay = new_latency - active_latency_;
            phase_ = Phase::PreEqualize;
            init_slew(desired_delay, slew_budget_);
        } else {
            // L_new <= L_eff: crossfade immediately (B padded by L_eff - L_new),
            // then PostDrain while releasing old graph early.
            enter_crossfade(new_latency, fade_duration_);
        }
        return true;
    }

    Phase phase() const noexcept { return phase_; }
    bool complete() const noexcept { return phase_ == Phase::Settled; }
    bool is_slewing() const noexcept {
        return phase_ == Phase::PreEqualize || phase_ == Phase::PostDrain;
    }
    // Split lifetime ownership: old graph is never called once PostDrain begins.
    bool requires_old_graph() const noexcept {
        return phase_ == Phase::PreEqualize || phase_ == Phase::Crossfade;
    }
    // Split latency reporting: avoids double-padding in GraphOutputDelay and
    // lets GraphMonitor detect active slewing intervals.
    unsigned native_latency_samples() const noexcept { return active_latency_; }
    unsigned effective_latency_samples() const noexcept { return active_latency_ + current_delay_; }
    unsigned current_delay_samples() const noexcept { return current_delay_; }
    unsigned target_latency_samples() const noexcept { return target_latency_; }
    unsigned max_delta_samples() const noexcept { return max_delta_; }

    template<class Old, class Next>
    void process(float* const* p, unsigned channels, unsigned frames, Old&& old_fn, Next&& next_fn) noexcept {
        const unsigned ch = std::min(channels, std::min(channels_, kMaxChannels));
        for (unsigned at = 0; at < frames;) {
            const unsigned n = std::min(kChunk, frames - at);
            std::array<float*, kMaxChannels> input{};
            for (unsigned c = 0; c < ch; ++c) input[c] = p[c] ? p[c] + at : nullptr;

            if (phase_ == Phase::Settled) {
                next_fn(input.data(), ch, n);
                at += n;
                continue;
            }

            if (phase_ == Phase::PreEqualize) {
                if (current_delay_ == target_delay_ && !splice_active_) {
                    enter_crossfade(target_latency_, fade_duration_);
                    continue;
                }
                // Never let the final splice finish mid-chunk: the
                // remaining raw samples would be re-processed by the
                // crossfade graphs (double-advance / time skip).
                unsigned m = n;
                if (splice_active_ && splice_target_delay_ == target_delay_)
                    m = std::min(m, splice_len_ - splice_elapsed_);
                old_fn(input.data(), ch, m);
                for (unsigned j = 0; j < m; ++j) {
                    step_chamber_sample(input.data(), ch, j);
                    if (current_delay_ == target_delay_ && !splice_active_) {
                        enter_crossfade(target_latency_, fade_duration_);
                        at += j + 1u;
                        goto next_iter;
                    }
                }
                at += m;
                continue;
            }

            if (phase_ == Phase::Crossfade) {
                const unsigned step_n = std::min(n, warm_remaining_ ? warm_remaining_ : (fade_duration_ - fade_elapsed_));
                std::array<float*, kMaxChannels> buf_a{};
                std::array<float*, kMaxChannels> buf_b{};
                for (unsigned c = 0; c < ch; ++c) {
                    buf_a[c] = scratch_a_[c].data();
                    buf_b[c] = scratch_b_[c].data();
                    if (input[c]) {
                        std::copy_n(input[c], step_n, buf_a[c]);
                        std::copy_n(input[c], step_n, buf_b[c]);
                    } else {
                        std::fill_n(buf_a[c], step_n, 0.f);
                        std::fill_n(buf_b[c], step_n, 0.f);
                    }
                }

                old_fn(buf_a.data(), ch, step_n);
                next_fn(buf_b.data(), ch, step_n);

                for (unsigned j = 0; j < step_n; ++j) {
                    float mono_a = 0.f;
                    float mono_b = 0.f;
                    for (unsigned c = 0; c < ch; ++c) {
                        chamber_.write(c, buf_a[c][j]);
                        alt_chamber_.write(c, buf_b[c][j]);
                        mono_a += buf_a[c][j];
                        mono_b += buf_b[c][j];
                    }
                    chamber_.write_mono(ch ? mono_a / float(ch) : 0.f);
                    alt_chamber_.write_mono(ch ? mono_b / float(ch) : 0.f);

                    float w = 0.f;
                    if (warm_remaining_) {
                        --warm_remaining_;
                    } else {
                        ++fade_elapsed_;
                        w = raised_cosine(float(fade_elapsed_) / float(fade_duration_));
                    }

                    for (unsigned c = 0; c < ch; ++c) {
                        const float ya = chamber_.read_int(c, crossfade_delay_a_);
                        const float yb = alt_chamber_.read_int(c, crossfade_delay_b_);
                        if (input[c]) input[c][j] = ya + w * (yb - ya);
                    }

                    chamber_.advance();
                    alt_chamber_.advance();
                }

                if (!warm_remaining_ && fade_elapsed_ >= fade_duration_) {
                    // Hand off chamber ownership to B without copying audio history.
                    std::swap(chamber_, alt_chamber_);
                    active_latency_ = target_latency_;
                    current_delay_ = pending_post_delay_;
                    if (current_delay_ > 0) {
                        phase_ = Phase::PostDrain;
                        init_slew(0, slew_budget_);
                    } else {
                        phase_ = Phase::Settled;
                        target_delay_ = 0;
                        splice_active_ = false;
                        reset_amdf();
                    }
                }

                at += step_n;
                continue;
            }

            if (phase_ == Phase::PostDrain) {
                // Graph A is already retired! Only B runs while draining down to d == 0.
                // Same final-splice sub-chunk rule as PreEqualize.
                unsigned m = n;
                if (splice_active_ && splice_target_delay_ == 0)
                    m = std::min(m, splice_len_ - splice_elapsed_);
                next_fn(input.data(), ch, m);
                for (unsigned j = 0; j < m; ++j) {
                    step_chamber_sample(input.data(), ch, j);
                    if (current_delay_ == 0 && !splice_active_) {
                        phase_ = Phase::Settled;
                        target_delay_ = 0;
                        reset_amdf();
                        at += j + 1u;
                        goto next_iter;
                    }
                }
                at += m;
                continue;
            }

        next_iter:
            continue;
        }
    }
};
}

#include "elastic_graph_transition.hpp"
