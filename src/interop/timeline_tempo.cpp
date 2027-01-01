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
mqr_musical_transport_v1 launchState{};
uint64_t launchEpoch=1;
bool running(const mqr_musical_transport_v1& s,uint64_t now){
    double beat=0,bar=0;
    return mqr_transport_phases(&s,now,&beat,&bar)&&s.playing&&!s.frozen&&
        (s.end_ms<=0||s.position_ms+double(now-s.timestamp_ns)/1e6<s.end_ms);
}
void clearLaunch(){launchState={};++launchEpoch;}
void publishLaunch(const mqr_musical_transport_v1& s,uint64_t now){
    if(!running(s,now)){if(launchState.timestamp_ns)clearLaunch();return;}
    if(launchState.timestamp_ns){
        // Detect observable seeks/loops, clock gaps and tempo/meter edits.
        // The v1 producer has no explicit seek sequence number.
        const bool forward=s.timestamp_ns>=launchState.timestamp_ns;
        const auto dt=forward?s.timestamp_ns-launchState.timestamp_ns:0;
        const double predicted=launchState.position_ms+double(dt)/1e6;
        if(!forward||dt>=MQR_TRANSPORT_MAX_AGE_NS||
           std::abs(s.position_ms-predicted)>60.0||
           s.bpm!=launchState.bpm||s.beats_per_bar!=launchState.beats_per_bar||
           s.end_ms!=launchState.end_ms)++launchEpoch;
    }
    launchState=s;
}
static_assert(std::atomic<uint64_t>::is_always_lock_free);
void poll(){
    std::unique_lock lock(guard);
    try{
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
        if(users&&!stopping&&(!reader||received)){
            snapshot.store(packed,std::memory_order_release);
            publishLaunch(state,os_gettime_ns());
        }
        wake.wait_for(lock,std::chrono::milliseconds(20),[]{return stopping||!users;});
    }
    }catch(...){} // top-level guard: never terminate from the poll worker
}
}
TimelineTempoInterest::~TimelineTempoInterest(){configure(false);}
void TimelineTempoInterest::configure(bool enabled){
    std::lock_guard lock(guard);
    if(enabled==enabled_)return;
    if(enabled){
        // Register even while stopped; start_timeline_tempo() spawns the
        // worker. Returning early here would strand the interest disabled.
        if(!stopping&&!worker.joinable()){
            try{worker=std::thread(poll);}catch(...){return;}
        }
        ++users;
    }else if(users){
        if(!--users){snapshot.store(0,std::memory_order_release);clearLaunch();}
    }
    enabled_=enabled;wake.notify_one();
}
float timeline_tempo_bpm() noexcept{
    const auto value=snapshot.load(std::memory_order_acquire), stamp=value>>16;
    const auto now=os_gettime_ns()/1000000;
    return stamp&&now>=stamp&&now-stamp<100?float(value&65535)/100.f:0.f;
}
bool timeline_launch_clock(TimelineLaunchClock& out) noexcept{
    std::lock_guard lock(guard);
    const auto now=os_gettime_ns();
    if(!running(launchState,now))return false;
    out={launchState.position_ms+double(now-launchState.timestamp_ns)/1e6,
         launchState.end_ms,launchState.bpm,launchState.beats_per_bar,launchEpoch};
    return true;
}
void start_timeline_tempo(){
    std::lock_guard lock(guard);
    stopping=false;
    if(users&&!worker.joinable()){
        try{worker=std::thread(poll);}catch(...){}
    }
    wake.notify_all();
}
void stop_timeline_tempo(){
    // Join bound: one provider read plus the 20 ms poll wait.
    {std::lock_guard lock(guard);stopping=true;snapshot.store(0,std::memory_order_release);clearLaunch();}
    wake.notify_all();
    if(worker.joinable())worker.join();
}
}
