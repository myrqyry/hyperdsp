#include "deferred_properties.hpp"
#include <algorithm>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>
namespace hyperdsp {
namespace {
using Weak=std::unique_ptr<obs_weak_source_t,decltype(&obs_weak_source_release)>;
std::mutex mutex;
std::condition_variable wake;
std::vector<Weak> pending;
std::thread worker;
bool stopping=true;
constexpr size_t limit=256;
void dispatch(){
    std::unique_lock lock(mutex);
    try{
    while(!stopping){
        wake.wait(lock,[]{return stopping||!pending.empty();});
        if(stopping)break;
        std::vector<Weak> work;work.swap(pending);
        lock.unlock();
        for(auto& weak:work){
            if(auto* source=obs_weak_source_get_source(weak.get())){
                if(!obs_source_removed(source))obs_source_update_properties(source);
                obs_source_release(source);
            }
        }
        work.clear();
        lock.lock();
    }
    }catch(...){} // top-level guard: never terminate from the worker
}
}
void start_properties_refresh(){
    std::lock_guard lock(mutex);
    if(worker.joinable())return;
    stopping=false;
    try{worker=std::thread(dispatch);}catch(...){stopping=true;blog(LOG_WARNING,"[HyperDSP] Property refresh worker unavailable");}
}
void request_properties_refresh(obs_source_t* source) noexcept{
    if(!source)return;
    Weak weak(obs_source_get_weak_source(source),obs_weak_source_release);
    if(!weak)return;
    try{
        std::lock_guard lock(mutex);
        if(stopping||pending.size()>=limit||
           std::any_of(pending.begin(),pending.end(),[&](const auto& entry){return entry.get()==weak.get();}))return;
        pending.push_back(std::move(weak));
    }catch(...){return;}
    wake.notify_one();
}
void stop_properties_refresh() noexcept{
    // Join bound: one batch of OBS property updates (host-controlled).
    {std::lock_guard lock(mutex);stopping=true;}
    wake.notify_all();
    if(worker.joinable())worker.join();
    std::vector<Weak> discard;
    {std::lock_guard lock(mutex);discard.swap(pending);}
}
}
