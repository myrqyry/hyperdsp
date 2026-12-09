#pragma once
#include <array>
#include <atomic>
#include <algorithm>
#include <cstdint>
#include <cstring>

struct NativeCaptureQueue {
    static constexpr unsigned slots=32,block_samples=1600;
    struct Block {
        std::array<int16_t,block_samples> pcm{};
        uint32_t count=0,gap=0;
    };
    std::array<Block,slots> blocks{};
    std::atomic<unsigned> write{0},read{0};
    bool gap=false; // producer only
    static_assert(std::atomic<unsigned>::is_always_lock_free);
    void push(const int16_t* input,unsigned frames) noexcept {
        if(!input){gap=true;return;}
        while(frames){
            unsigned w=write.load(std::memory_order_relaxed),next=(w+1)%slots;
            if(next==read.load(std::memory_order_acquire)){gap=true;return;}
            auto& b=blocks[w];b.count=std::min(frames,block_samples);b.gap=gap?1:0;gap=false;
            std::memcpy(b.pcm.data(),input,b.count*sizeof(int16_t));
            input+=b.count;frames-=b.count;write.store(next,std::memory_order_release);
        }
    }
    const Block* front() noexcept {
        unsigned r=read.load(std::memory_order_relaxed);
        return r==write.load(std::memory_order_acquire)?nullptr:&blocks[r];
    }
    void pop() noexcept {read.store((read.load(std::memory_order_relaxed)+1)%slots,std::memory_order_release);}
};
