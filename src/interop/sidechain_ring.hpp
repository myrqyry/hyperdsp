#pragma once
#include "../runtime/spsc-ring.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
namespace hyperdsp {
struct SidechainSample {
    float value=0;
    std::uint64_t timestamp=0;
};
class SidechainRing {
public:
    static constexpr std::size_t capacity=8192;
    static constexpr std::uint64_t stale_after_ns=100'000'000;
private:
    starter::runtime::SpscRing<SidechainSample,capacity> ring_;
    std::atomic<bool> overflow_{false};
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
    unsigned read(float* dst,std::size_t count,std::uint64_t timestamp) noexcept {
        if(!dst||!count)return 0;
        if(overflow_.exchange(false,std::memory_order_acq_rel)){
            ring_.discard_available();
            return 0;
        }
        std::array<SidechainSample,512> block{};
        std::size_t output=0;
        while(output<count){
            const auto n=ring_.read(block.data(),std::min(block.size(),count-output));
            if(!n)break;
            for(std::size_t i=0;i<n;++i){
                const auto& sample=block[i];
                if(timestamp&&sample.timestamp&&timestamp>sample.timestamp&&timestamp-sample.timestamp>stale_after_ns)continue;
                dst[output++]=sample.value;
                if(output==count)break;
            }
        }
        return unsigned(output);
    }
    void discard() noexcept {
        ring_.discard_available();
        overflow_.store(false,std::memory_order_release);
    }
};
}
