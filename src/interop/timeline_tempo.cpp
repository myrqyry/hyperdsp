#include "timeline_tempo.hpp"
#include "musical-transport-v1.h"
#include <obs.h>
#include <util/platform.h>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cmath>
#include <mutex>
#include <thread>
namespace hyperdsp {
namespace {
std::mutex guard;
std::condition_variable wake;
std::thread worker;
unsigned users=0;
bool stopping=false;
std::atomic<uint64_t> snapshot{0};
static_assert(std::atomic<uint64_t>::is_always_lock_free);
void poll(){
    std::unique_lock lock(guard);
    while(!stopping){
        wake.wait(lock,[]{return stopping||users;});
        if(stopping)break;
        lock.unlock();
        auto* module=obs_get_module("timeline");
        auto reader=module?reinterpret_cast<mqr_musical_transport_v1_fn>(
            os_dlsym(obs_get_module_lib(module),"timeline_musical_transport_v1")):nullptr;
        mqr_musical_transport_v1 state{};
        double beat=0,bar=0;
        uint64_t packed=0;
        const bool received=reader&&reader(&state,sizeof(state));
        if(received&&mqr_transport_phases(&state,os_gettime_ns(),&beat,&bar)){
            const uint64_t stamp=state.timestamp_ns/1000000;
            packed=(stamp<<16)|uint64_t(std::lround(state.bpm*100));
        }
        lock.lock();
        // A contended provider snapshot is a missed poll, not a tempo change.
        // The actual producer timestamp still expires after 100 ms.
        if(users&&!stopping&&(!reader||received))snapshot.store(packed,std::memory_order_release);
        wake.wait_for(lock,std::chrono::milliseconds(20),[]{return stopping||!users;});
    }
}
}
TimelineTempoInterest::~TimelineTempoInterest(){configure(false);}
void TimelineTempoInterest::configure(bool enabled){
    std::lock_guard lock(guard);
    if(enabled==enabled_)return;
    if(enabled){
        if(stopping)return;
        if(!worker.joinable()){
            try{worker=std::thread(poll);}catch(...){return;}
        }
        ++users;
    }else if(users){
        if(!--users)snapshot.store(0,std::memory_order_release);
    }
    enabled_=enabled;wake.notify_one();
}
float timeline_tempo_bpm() noexcept{
    const auto value=snapshot.load(std::memory_order_acquire), stamp=value>>16;
    const auto now=os_gettime_ns()/1000000;
    return stamp&&now>=stamp&&now-stamp<100?float(value&65535)/100.f:0.f;
}
void stop_timeline_tempo(){
    {std::lock_guard lock(guard);stopping=true;snapshot.store(0,std::memory_order_release);}
    wake.notify_all();
    if(worker.joinable())worker.join();
}
}
