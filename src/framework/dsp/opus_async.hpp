#pragma once
#include "opus_lab.hpp"
#include <atomic>
#include <chrono>
#include <thread>

namespace hyperdsp {
// One audio producer, one worker consumer (and reverse for results).
// Fixed-size storage, no allocation or lock on either queue operation.
template<class T, unsigned Capacity> class OpusSpsc {
    static_assert(std::atomic<unsigned>::is_always_lock_free);
    std::array<T,Capacity> slots_{};
    alignas(64) std::atomic<unsigned> write_{0};
    alignas(64) std::atomic<unsigned> read_{0};
public:
    bool push(const T& v) noexcept {
        auto w=write_.load(std::memory_order_relaxed);
        if(w-read_.load(std::memory_order_acquire)==Capacity)return false;
        slots_[w%Capacity]=v;
        write_.store(w+1,std::memory_order_release);
        return true;
    }
    bool pop(T& v) noexcept {
        auto r=read_.load(std::memory_order_relaxed);
        if(r==write_.load(std::memory_order_acquire))return false;
        v=slots_[r%Capacity];
        read_.store(r+1,std::memory_order_release);
        return true;
    }
};
struct AsyncOpusHealth {
    uint64_t worker_frames=0, missed=0, dropped=0, worker_max_ns=0,
             callback_max_ns=0, callback_overruns=0, callback_count=0, result_drops=0;
};
// Two additional frame periods on the timeline. A completed input block
// has one full frame period of worker slack before its scheduled output.
// No waiting, codec call, allocation, or destruction on the audio path.
// A missing/late result uses the *same-time* delayed dry input, never
// the newest available wet block. Epochs prevent post-reset stale output.
class AsyncOpusLab {
    static constexpr unsigned frame=960, slack=2, max_channels=2, max_delay=frame*8;
    struct Block {
        uint64_t epoch=0, sequence=0;
        bool valid=false;
        std::array<std::array<float,frame>,max_channels> planes{};
    };
    OpusLab engine_;
    const unsigned channels_,delay_;
    const float mix_;
    OpusSpsc<Block,8> jobs_,results_;
    std::atomic<bool> stop_{false};
    std::atomic<uint64_t> requested_epoch_{1};
    std::atomic<uint64_t> worker_frames_{0},missed_{0},dropped_{0},worker_max_{0},
        callback_max_{0},callback_overruns_{0},callback_count_{0},result_drops_{0};
    std::atomic<uint64_t> encoded_{0},lost_{0},plc_{0},fec_{0},errors_{0},bytes_{0},dred_{0},stats_epoch_{0};
    static_assert(std::atomic<uint64_t>::is_always_lock_free);
    // Audio-owned
    Block input_{},wet_{},held_{};
    bool held_valid_=false,wet_valid_=false;
    std::array<std::array<float,max_delay>,max_channels> dry_{};
    uint64_t epoch_=1,sequence_=0;
    unsigned pos_=0,dry_pos_=0;
    // Declared last, started only after all other fields are initialized.
    std::thread worker_;
    static uint64_t elapsed(std::chrono::steady_clock::time_point t) noexcept {
        return uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::steady_clock::now()-t).count());
    }
    void run() noexcept {
        Block job;
        uint64_t epoch=0,next=0;
        unsigned warmup=0;
        while(!stop_.load(std::memory_order_acquire)){
            if(!jobs_.pop(job)){
                std::this_thread::sleep_for(std::chrono::microseconds(500));
                continue;
            }
            if(job.epoch!=requested_epoch_.load(std::memory_order_acquire))continue;
            auto start=std::chrono::steady_clock::now();
            if(job.epoch!=epoch||job.sequence!=next){
                engine_.reset();
                epoch=job.epoch;
                // New stream at index zero has exactly the synchronous
                // startup history. After a dropped input block, use dry
                // during codec re-priming instead of replaying old state.
                warmup=job.sequence==0?0:(engine_.latency_samples()+frame-1)/frame;
            }
            next=job.sequence+1;
            float* p[]={job.planes[0].data(),job.planes[1].data()};
            engine_.process(p,frame);
            job.valid=warmup==0;
            if(warmup)--warmup;
            auto s=engine_.stats();
            encoded_=s.encoded;lost_=s.lost;plc_=s.plc;fec_=s.fec;errors_=s.errors;bytes_=s.bytes;dred_=s.dred;
            stats_epoch_.store(epoch,std::memory_order_release);
            ++worker_frames_;
            auto ns=elapsed(start);
            if(ns>worker_max_.load(std::memory_order_relaxed))worker_max_.store(ns,std::memory_order_relaxed);
            if(job.epoch==requested_epoch_.load(std::memory_order_acquire)&&!results_.push(job))++result_drops_;
        }
    }
    void select_output() noexcept {
        wet_valid_=false;
        // Drain retired epochs even during startup; otherwise a full old
        // result queue could block the first new frame after a reset.
        const bool startup=sequence_<slack;
        const auto wanted=startup?0:sequence_-slack;
        // Drain only bounded queue capacity. Retain a future result
        // rather than consuming it before its scheduled presentation.
        for(unsigned i=0;i<9;++i){
            if(!held_valid_){if(!results_.pop(held_))break;held_valid_=true;}
            if(held_.epoch!=epoch_||held_.sequence<wanted){held_valid_=false;continue;}
            if(startup||held_.sequence>wanted)break;
            if(held_.valid){wet_=held_;wet_valid_=true;}
            held_valid_=false;break;
        }
        if(!startup&&!wet_valid_)++missed_;
    }
public:
    AsyncOpusLab(unsigned channels,OpusLabSettings cfg)
      :engine_(channels,cfg),channels_(channels),delay_(engine_.latency_samples()+slack*frame),
       mix_(std::isfinite(cfg.mix)?std::clamp(cfg.mix,0.f,1.f):1.f),
       worker_([this]{run();}) {}
    ~AsyncOpusLab(){stop_.store(true,std::memory_order_release);worker_.join();}
    AsyncOpusLab(const AsyncOpusLab&)=delete;
    AsyncOpusLab& operator=(const AsyncOpusLab&)=delete;
    unsigned latency_samples()const noexcept{return delay_;}
    OpusLabStats stats()const noexcept {
        if(stats_epoch_.load(std::memory_order_acquire)!=epoch_)return {};
        return {encoded_.load(),lost_.load(),plc_.load(),fec_.load(),errors_.load(),bytes_.load(),dred_.load()};
    }
    AsyncOpusHealth health()const noexcept {
        return {worker_frames_.load(),missed_.load(),dropped_.load(),worker_max_.load(),
                callback_max_.load(),callback_overruns_.load(),callback_count_.load(),result_drops_.load()};
    }
    void reset() noexcept {
        ++epoch_;requested_epoch_.store(epoch_,std::memory_order_release);
        pos_=dry_pos_=0;sequence_=0;held_valid_=wet_valid_=false;
        // Queue ownership stays unchanged. Old jobs/results are ignored.
        dry_={};
    }
    void process(float* const* data,unsigned count) noexcept {
        if(!data||!data[0]||(channels_==2&&!data[1])||!count)return;
        auto start=std::chrono::steady_clock::now();
        for(unsigned i=0;i<count;++i){
            if(pos_==0)select_output();
            for(unsigned c=0;c<channels_;++c){
                float x=data[c][i];if(!std::isfinite(x))x=0;
                input_.planes[c][pos_]=x;
                float dry=dry_[c][dry_pos_];dry_[c][dry_pos_]=x;
                // With mix zero preserve delayed dry exactly, regardless
                // of worker scheduling. Wet block already contains mix.
                data[c][i]=wet_valid_&&mix_!=0.f?wet_.planes[c][pos_]:dry;
            }
            if(++dry_pos_==delay_)dry_pos_=0;
            if(++pos_==frame){
                input_.epoch=epoch_;input_.sequence=sequence_++;
                if(!jobs_.push(input_))++dropped_;
                pos_=0;
            }
        }
        auto ns=elapsed(start);
        ++callback_count_;
        if(ns>callback_max_.load(std::memory_order_relaxed))callback_max_.store(ns,std::memory_order_relaxed);
        if(ns>uint64_t(count)*1000000000ULL/48000)++callback_overruns_;
    }
};
}
