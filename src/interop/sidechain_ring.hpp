#pragma once
#include "../runtime/spsc-ring.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
namespace hyperdsp {
struct SidechainSample {
    float value=0;
    std::uint64_t timestamp=0;
};
// Single-producer (capture callback) / single-consumer (filter audio)
// ring of timestamped mono sidechain samples.
//
// read() aligns samples to the main input block: frame i of the block
// is matched to the sidechain sample nearest timestamp + i/rate, so
// ducking/gating tracks the main signal instead of whenever the ring
// happened to be drained. Samples after the block are held in a
// consumer-owned staging buffer for the next block, never consumed
// early, and samples before the block are discarded once covering
// data exists.
//
// OBS does not guarantee the sidechain capture callback runs before
// the main source's filter for the same interval. When delivery lags
// (every staged sample predates the block), exact alignment would
// discard the sidechain forever, so the most recent samples within
// the stale window are used for the block instead: the detector runs
// one delivery interval late rather than not at all. As soon as
// covering data arrives, alignment is exact again.
//
// Availability is reported per frame because "no data" and "silent
// data" are different detector inputs: a present-but-silent (or muted)
// sidechain is a real signal and must close a gate, while frames with
// no sidechain data at all (source absent/removed, underrun, stale or
// overflow discard) let the caller fall back to the main detector.
// available[i] is true exactly when dst[i] came from the sidechain,
// including when that sample is zero.
class SidechainRing {
public:
    static constexpr std::size_t capacity=8192;
    static constexpr std::uint64_t stale_after_ns=100'000'000;
private:
    starter::runtime::SpscRing<SidechainSample,capacity> ring_;
    std::atomic<bool> overflow_{false};
    // Consumer thread only.
    std::array<SidechainSample,capacity> staging_{};
    std::size_t staged_=0;
    void drain() noexcept {
        while(staged_<capacity){
            const auto n=ring_.read(staging_.data()+staged_,capacity-staged_);
            if(!n)break;
            staged_+=n;
        }
    }
    void drop_prefix(std::size_t n) noexcept {
        if(!n)return;
        staged_-=n;
        if(staged_)std::memmove(staging_.data(),staging_.data()+n,staged_*sizeof(SidechainSample));
    }
    static std::int64_t frame_offset(std::uint64_t sample_ts,std::uint64_t block_ts,std::uint32_t rate) noexcept {
        const auto delta_ns=std::int64_t(sample_ts)-std::int64_t(block_ts);
        const auto scaled=delta_ns*std::int64_t(rate);
        return (scaled>=0?scaled+500'000'000:scaled-500'000'000)/1'000'000'000;
    }
public:
    bool write(const float* samples,std::uint64_t timestamp,std::uint32_t rate,std::size_t frame_offset,std::size_t count) noexcept {
        if(!samples||!count)return true;
        std::array<SidechainSample,256> block{};
        bool complete=true;
        for(std::size_t pos=0;pos<count;){
            const auto n=std::min(block.size(),count-pos);
            for(std::size_t i=0;i<n;++i){
                const auto frame=frame_offset+pos+i;
                const auto sample_timestamp=rate?timestamp+std::uint64_t(frame)*1'000'000'000ULL/rate:timestamp;
                block[i]={samples[pos+i],sample_timestamp};
            }
            if(ring_.write(block.data(),n)!=n)complete=false;
            pos+=n;
        }
        if(!complete)overflow_.store(true,std::memory_order_release);
        return complete;
    }
    // Fills dst[0..count) (zero where unavailable) and available[].
    // Returns the number of frames backed by sidechain data.
    unsigned read(float* dst,bool* available,std::size_t count,std::uint64_t timestamp,std::uint32_t rate) noexcept {
        if(!dst||!available||!count)return 0;
        std::fill_n(dst,count,0.f);
        std::fill_n(available,count,false);
        if(overflow_.exchange(false,std::memory_order_acq_rel)){
            ring_.discard_available();
            staged_=0;
            return 0;
        }
        drain();
        if(!staged_)return 0;
        if(!timestamp||!rate||!staging_[0].timestamp){
            // No clock to align against: consume sequentially.
            const auto n=std::min(count,staged_);
            for(std::size_t i=0;i<n;++i){dst[i]=staging_[i].value;available[i]=true;}
            drop_prefix(n);
            return unsigned(n);
        }
        const auto stale_frames=std::int64_t(stale_after_ns/1'000'000)*std::int64_t(rate)/1000;
        // First staged sample at or after the block start.
        std::size_t first_covering=staged_;
        for(std::size_t i=0;i<staged_;++i){
            if(frame_offset(staging_[i].timestamp,timestamp,rate)>=0){first_covering=i;break;}
        }
        unsigned covered=0;
        if(first_covering==staged_){
            // Lagging delivery: use the most recent samples inside the
            // stale window, oldest of those first.
            std::size_t begin=staged_;
            while(begin>0&&frame_offset(staging_[begin-1].timestamp,timestamp,rate)>=-stale_frames)--begin;
            const auto usable=staged_-begin;
            const auto take=std::min(count,usable);
            const auto start=staged_-take;
            for(std::size_t i=0;i<take;++i){dst[i]=staging_[start+i].value;available[i]=true;}
            covered=unsigned(take);
            drop_prefix(staged_); // everything staged is now past
            return covered;
        }
        std::size_t consumed=first_covering; // past samples are superseded
        for(std::size_t i=first_covering;i<staged_;++i){
            const auto offset=frame_offset(staging_[i].timestamp,timestamp,rate);
            if(offset>=std::int64_t(count))break; // future: keep staged
            consumed=i+1;
            const auto pos=std::size_t(offset);
            if(!available[pos]){
                available[pos]=true;
                dst[pos]=staging_[i].value;
                ++covered;
            }else if(std::abs(staging_[i].value)>std::abs(dst[pos])){
                dst[pos]=staging_[i].value; // denser writer rate: keep the peak
            }
        }
        drop_prefix(consumed);
        return covered;
    }
    void discard() noexcept {
        ring_.discard_available();
        staged_=0;
        overflow_.store(false,std::memory_order_release);
    }
};
}
