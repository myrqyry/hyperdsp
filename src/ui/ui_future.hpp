#pragma once
#include <atomic>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <system_error>
#include <thread>
#include <vector>
namespace hyperdsp::ui {
struct UiFutureState {
    std::function<void()> wait;
    std::atomic<bool> done{false};
};
struct UiFutureJob {
    std::shared_ptr<UiFutureState> state;
    std::thread thread;
    ~UiFutureJob(){if(thread.joinable())thread.detach();}
};
inline std::mutex& ui_future_mutex(){static std::mutex value;return value;}
inline std::vector<std::shared_ptr<UiFutureJob>>& ui_future_jobs(){static std::vector<std::shared_ptr<UiFutureJob>> value;return value;}
inline bool& ui_future_stopping(){static bool value=false;return value;}
inline bool ui_futures_accepting(){std::lock_guard lock(ui_future_mutex());return !ui_future_stopping();}
inline void stop_ui_futures(){std::lock_guard lock(ui_future_mutex());ui_future_stopping()=true;}
// Symmetric with stop/drain so an in-process module restart accepts
// retained futures again instead of detaching every waiter forever.
inline void start_ui_futures(){std::lock_guard lock(ui_future_mutex());ui_future_stopping()=false;}
inline void reap_ui_futures(){
    std::lock_guard lock(ui_future_mutex());
    auto& jobs=ui_future_jobs();
    for(auto it=jobs.begin();it!=jobs.end();){
        if((*it)->state->done.load(std::memory_order_acquire)){
            if((*it)->thread.joinable())(*it)->thread.join();
            it=jobs.erase(it);
        }else ++it;
    }
}
template<class T>
inline void retain_ui_future(const std::shared_future<T>& future){
    auto state=std::make_shared<UiFutureState>();
    state->wait=[future]{future.wait();};
    auto job=std::make_shared<UiFutureJob>();job->state=state;
    {
        std::lock_guard lock(ui_future_mutex());
        try{
            if(ui_future_stopping())std::thread([state]{state->wait();state->done.store(true,std::memory_order_release);}).detach();
            else job->thread=std::thread([state]{state->wait();state->done.store(true,std::memory_order_release);});
        }catch(const std::system_error&){}
        ui_future_jobs().push_back(job);
    }
    reap_ui_futures();
}
inline void drain_ui_futures(){
    for(;;){
        std::vector<std::shared_ptr<UiFutureJob>> jobs;
        {
            std::lock_guard lock(ui_future_mutex());
            ui_future_stopping()=true;
            jobs.swap(ui_future_jobs());
        }
        if(jobs.empty())return;
        for(auto& job:jobs){
            if(job->thread.joinable())job->thread.join();
            else if(job->state->wait)job->state->wait();
        }
    }
}
}
