#pragma once
// Linux headless CLAP effects. Lifecycle belongs to a single non-audio
// service thread; the existing graph handoff owns processing and retirement.
#ifdef __linux__
#include "../../../third_party/clap/include/clap/clap.h"
#include "../../platform/native_library.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <functional>
#include <future>
#include <map>
#include <memory>
#include <mutex>
#include <thread>
#include <pthread.h>
#include <vector>
#include <cstring>

namespace hyperdsp {
namespace clap_live {
struct Library {
    void* handle=nullptr;
    const clap_plugin_entry_t* entry=nullptr;
    const clap_plugin_factory_t* factory=nullptr;
    bool initialized=false;
    ~Library(){if(initialized)entry->deinit();platform::close_library(handle);}
    bool open(const std::string& path){
        handle=platform::open_library(path);
        entry=platform::library_symbol<const clap_plugin_entry_t*>(handle,"clap_entry");
        if(!entry||!clap_version_is_compatible(entry->clap_version)||!entry->init||!entry->deinit||!entry->get_factory||!entry->init(path.c_str()))return false;
        initialized=true;
        factory=static_cast<const clap_plugin_factory_t*>(entry->get_factory(CLAP_PLUGIN_FACTORY_ID));
        return factory&&factory->create_plugin;
    }
};
class Service {
    std::mutex mutex_;
    std::condition_variable cv_;
    bool stop_=false;
    std::vector<std::function<void()>> jobs_;
    std::map<std::string,std::weak_ptr<Library>> libraries_;
    std::map<void*,std::function<void()>> callbacks_;
    std::thread worker_;
    void loop(){
        for(;;){
            std::vector<std::function<void()>> jobs;
            {
                std::unique_lock lock(mutex_);
                if(callbacks_.empty())cv_.wait(lock,[&]{return stop_||!jobs_.empty();});
                else cv_.wait_for(lock,std::chrono::milliseconds(10),[&]{return stop_||!jobs_.empty();});
                if(stop_&&jobs_.empty())return;
                jobs.swap(jobs_);
            }
            for(auto& job:jobs)job();
            for(auto& [_,cb]:callbacks_)cb();
        }
    }
public:
    Service():worker_([this]{loop();}){}
    ~Service(){{std::lock_guard lock(mutex_);stop_=true;}cv_.notify_one();worker_.join();}
    static Service& instance(){static Service service;return service;}
    template<class Fn> auto call(Fn fn){
        auto task=std::make_shared<std::packaged_task<decltype(fn())()>>(std::move(fn));
        auto result=task->get_future();
        {std::lock_guard lock(mutex_);jobs_.emplace_back([task]{(*task)();});}
        cv_.notify_one();return result.get();
    }
    // Service-thread only. Canonical identities prevent multiple entry.init
    // calls while other instances from the same DSO may be processing.
    std::shared_ptr<Library> library(const std::string& file){
        std::error_code ec;auto canonical=std::filesystem::canonical(platform::native_path(file),ec);
        if(ec)return {};
        auto path=platform::utf8_path(canonical);
        if(auto it=libraries_.find(path);it!=libraries_.end())if(auto lib=it->second.lock())return lib;
        for(auto it=libraries_.begin();it!=libraries_.end();){
            if(auto lib=it->second.lock()){
                std::error_code same_error;
                if(std::filesystem::equivalent(canonical,platform::native_path(it->first),same_error)&&!same_error)return lib;
                ++it;
            }else it=libraries_.erase(it);
        }
        auto lib=std::make_shared<Library>();if(!lib->open(path))return {};
        libraries_[path]=lib;return lib;
    }
    void watch(void* p,std::function<void()> cb){callbacks_.emplace(p,std::move(cb));}
    void unwatch(void* p){callbacks_.erase(p);}
};
}
class ClapEngine {
    static constexpr unsigned block=256,max_params=256;
    // A symbolic audio owner may migrate between serialized calls. Avoid
    // first-use dynamic TLS allocation on the host callback.
    static_assert(std::atomic<pthread_t>::is_always_lock_free);
    std::atomic<pthread_t> audio_owner_{};
    struct AudioScope {
        ClapEngine* self;
        explicit AudioScope(ClapEngine* engine):self(engine){self->audio_owner_.store(pthread_self(),std::memory_order_release);}
        ~AudioScope(){self->audio_owner_.store(pthread_t{},std::memory_order_release);}
    };
    std::thread::id owner_;
    std::shared_ptr<clap_live::Library> library_;
    const clap_plugin_t* plugin_=nullptr;
    bool active_=false,processing_=false,opened_=false;
    std::atomic<bool> callback_{false},failed_{false};
    unsigned channels_=0,latency_=0;
    int64_t time_=0;
    static ClapEngine& self(const clap_host_t* h){return *static_cast<ClapEngine*>(h->host_data);}
    static const void* extension(const clap_host_t*,const char* id){
        static const clap_host_thread_check_t thread{
            [](const clap_host_t* h){return std::this_thread::get_id()==self(h).owner_;},
            [](const clap_host_t* h){return self(h).audio_owner_.load(std::memory_order_acquire)==pthread_self();}
        };
        return id&&!std::strcmp(id,CLAP_EXT_THREAD_CHECK)?&thread:nullptr;
    }
    clap_host_t host_{CLAP_VERSION,this,"HyperDSP","HyperDSP","https://github.com/myrqyry/hyperdsp","0.1",extension,
        [](const clap_host_t* h){self(h).failed_.store(true,std::memory_order_release);},
        [](const clap_host_t*){}, // continuous processing
        [](const clap_host_t* h){self(h).callback_.store(true,std::memory_order_release);}};
    std::array<clap_event_param_value_t,max_params> pending_{};
    std::array<bool,max_params> dirty_{};
    std::array<unsigned,max_params> indexes_{};
    unsigned event_count_=0;
    clap_input_events_t input_events_{this,
        [](const clap_input_events_t* e){return static_cast<ClapEngine*>(e->ctx)->event_count_;},
        [](const clap_input_events_t* e,uint32_t i)->const clap_event_header_t*{
            auto& s=*static_cast<ClapEngine*>(e->ctx);return i<s.event_count_?&s.pending_[s.indexes_[i]].header:nullptr;
        }};
    clap_output_events_t output_events_{nullptr,[](const clap_output_events_t*,const clap_event_header_t* e){return e&&e->size>=sizeof(clap_event_header_t);}};
    std::array<std::array<float,block>,8> output_{};
    void callbacks(){
        if(callback_.exchange(false,std::memory_order_acq_rel)){
            if(plugin_&&plugin_->on_main_thread)plugin_->on_main_thread(plugin_);
            else failed_.store(true,std::memory_order_release);
        }
    }
    bool drain_callbacks(){
        for(unsigned n=0;n<64;++n){
            if(!callback_.load(std::memory_order_acquire))return !failed_.load(std::memory_order_acquire);
            callbacks();
        }
        return false;
    }
    void close(){
        clap_live::Service::instance().unwatch(this);
        if(plugin_){
            if(processing_){AudioScope scope(this);plugin_->stop_processing(plugin_);}
            if(active_)plugin_->deactivate(plugin_);
            plugin_->destroy(plugin_);plugin_=nullptr;
        }
        library_.reset();
    }
public:
    struct Parameter {clap_id id;double min,max,initial;bool stepped,automatable;};
    std::vector<Parameter> parameters;
    ClapEngine()=default;
    ClapEngine(const ClapEngine&)=delete;
    ClapEngine& operator=(const ClapEngine&)=delete;
    ~ClapEngine(){if(opened_)clap_live::Service::instance().call([this]{close();});}
    bool open(const std::string& file,const std::string& id,unsigned rate,unsigned channels){
        if(opened_||!platform::absolute_library_path(file)||id.empty()||channels<1||channels>8)return false;
        opened_=true;channels_=channels;
        return clap_live::Service::instance().call([&,this]{
            owner_=std::this_thread::get_id();
            library_=clap_live::Service::instance().library(file);
            if(!library_)return false;
            plugin_=library_->factory->create_plugin(library_->factory,&host_,id.c_str());
            if(!plugin_)return false;
            if(!plugin_->destroy){plugin_=nullptr;return false;}
            if(!plugin_->init||!plugin_->get_extension||!plugin_->init(plugin_)||!drain_callbacks())return false;
            auto* ports=static_cast<const clap_plugin_audio_ports_t*>(plugin_->get_extension(plugin_,CLAP_EXT_AUDIO_PORTS));
            if(!ports||!ports->count||!ports->get)return false;
            for(bool input:{true,false}){
                clap_audio_port_info_t info{};
                if(ports->count(plugin_,input)!=1||!ports->get(plugin_,0,input,&info)||info.channel_count!=channels)return false;
            }
            auto* params=static_cast<const clap_plugin_params_t*>(plugin_->get_extension(plugin_,CLAP_EXT_PARAMS));
            if(params){
                if(!params->count||!params->get_info)return false;
                auto count=params->count(plugin_);if(count>4096)return false;
                for(unsigned i=0;i<count;++i){
                    clap_param_info_t p{};
                    if(!params->get_info(plugin_,i,&p)||p.id==CLAP_INVALID_ID)return false;
                    if(p.flags&(CLAP_PARAM_IS_HIDDEN|CLAP_PARAM_IS_READONLY))continue;
                    if(!std::isfinite(p.min_value)||!std::isfinite(p.max_value)||!std::isfinite(p.default_value)||
                        p.min_value>p.default_value||p.default_value>p.max_value||parameters.size()==max_params||
                        std::any_of(parameters.begin(),parameters.end(),[&](auto& x){return x.id==p.id;}))return false;
                    parameters.push_back({p.id,p.min_value,p.max_value,p.default_value,
                        bool(p.flags&CLAP_PARAM_IS_STEPPED),bool(p.flags&CLAP_PARAM_IS_AUTOMATABLE)});
                }
            }
            if(!plugin_->activate||!plugin_->deactivate||!plugin_->start_processing||!plugin_->stop_processing||!plugin_->process)return false;
            active_=plugin_->activate(plugin_,rate,1,block);
            if(!active_||!drain_callbacks())return false;
            auto* latency=static_cast<const clap_plugin_latency_t*>(plugin_->get_extension(plugin_,CLAP_EXT_LATENCY));
            if(latency&&!latency->get)return false;
            latency_=latency?latency->get(plugin_):0;
            if(latency_>16384)return false;
            {AudioScope scope(this);processing_=plugin_->start_processing(plugin_);}
            if(!processing_||!drain_callbacks())return false;
            clap_live::Service::instance().watch(this,[this]{callbacks();});
            return true;
        });
    }
    unsigned latency()const{return latency_;}
    bool failed()const{return failed_.load(std::memory_order_acquire);}
    int find(std::string_view key)const{
        if(!key.starts_with("param_"))return -1;
        auto id=key.substr(6);
        for(unsigned i=0;i<parameters.size();++i)if(id==std::to_string(parameters[i].id))return int(i);
        return -1;
    }
    bool valid(unsigned index,double value,bool macro=false)const{
        const auto& p=parameters[index];
        return std::isfinite(value)&&value>=p.min&&value<=p.max&&(!p.stepped||std::trunc(value)==value)&&
            (!macro||(!p.stepped&&p.automatable));
    }
    // Initial values before publication; thereafter only graph audio owner.
    void set(unsigned index,double value){
        auto& e=pending_[index];
        e.header={sizeof(clap_event_param_value_t),0,CLAP_CORE_EVENT_SPACE_ID,CLAP_EVENT_PARAM_VALUE,0};
        e.param_id=parameters[index].id;e.cookie=nullptr;e.note_id=-1;e.port_index=-1;e.channel=-1;e.key=-1;e.value=value;
        dirty_[index]=true;
    }
    void process(float*const* audio,unsigned channels,unsigned frames){
        if(!frames||channels!=channels_||frames>block)return;
        auto silence=[&]{for(unsigned c=0;c<channels;++c)std::fill_n(audio[c],frames,0.f);};
        if(failed_.load(std::memory_order_acquire)){silence();return;}
        std::array<float*,8> in{},out{};
        for(unsigned c=0;c<channels;++c){in[c]=audio[c];out[c]=output_[c].data();std::fill_n(out[c],frames,0.f);}
        event_count_=0;
        for(unsigned i=0;i<parameters.size();++i)if(dirty_[i]){indexes_[event_count_++]=i;dirty_[i]=false;}
        clap_audio_buffer_t ib{in.data(),nullptr,channels,0,0},ob{out.data(),nullptr,channels,0,0};
        clap_process_t data{time_,frames,nullptr,&ib,&ob,1,1,&input_events_,&output_events_};
        clap_process_status status;
        {AudioScope scope(this);status=plugin_->process(plugin_,&data);}
        time_+=frames;
        if(status<CLAP_PROCESS_CONTINUE||status>CLAP_PROCESS_SLEEP||failed_.load(std::memory_order_acquire)){
            failed_.store(true,std::memory_order_release);silence();return;
        }
        for(unsigned c=0;c<channels;++c)for(unsigned i=0;i<frames;++i)audio[c][i]=std::isfinite(out[c][i])?out[c][i]:0.f;
    }
};
}
#endif
