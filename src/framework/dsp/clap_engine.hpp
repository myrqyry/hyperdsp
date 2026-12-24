#pragma once
#include "clap_state.hpp"
// Headless CLAP engine. Linux production uses a dedicated lifecycle worker.
// Explicit main-owner mode is for standalone hosts that pump lifecycle jobs
// on the program main thread. OBS does not opt in until its teardown and
// transaction dispatch have been qualified on non-Linux platforms.
#if defined(__linux__) || defined(HYPERDSP_CLAP_MAIN_OWNER)
#define HYPERDSP_CLAP_ENGINE_AVAILABLE 1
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
#ifndef _WIN32
#include <pthread.h>
#endif
#include <stdexcept>
#include <vector>
#include <cstring>

namespace hyperdsp {
namespace clap_live {
#ifdef _WIN32
using AudioThreadId=DWORD;
inline AudioThreadId current_audio_thread() noexcept{return GetCurrentThreadId();}
#else
using AudioThreadId=pthread_t;
inline AudioThreadId current_audio_thread() noexcept{return pthread_self();}
#endif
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
#ifdef HYPERDSP_CLAP_MAIN_OWNER
    std::thread::id main_owner_{};
#else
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
#endif
public:
#ifdef HYPERDSP_CLAP_MAIN_OWNER
    Service()=default;
    ~Service()=default;
    // Bind once, from the embedding application's main thread before using
    // any plugin. The owner must keep pumping while workers await jobs.
    bool bind_main_thread(){
#ifdef __APPLE__
        if(!pthread_main_np())return false;
#endif
        std::lock_guard lock(mutex_);
        auto now=std::this_thread::get_id();
        if(main_owner_!=std::thread::id{}&&main_owner_!=now)return false;
        main_owner_=now;return true;
    }
    bool ready(){
        std::lock_guard lock(mutex_);return main_owner_!=std::thread::id{};
    }
    bool pump(){
        std::vector<std::function<void()>> jobs;
        {
            std::lock_guard lock(mutex_);
            if(main_owner_!=std::this_thread::get_id())return false;
            jobs.swap(jobs_);
        }
        for(auto& job:jobs)job();
        for(auto& [_,cb]:callbacks_)cb();
        return true;
    }
#else
    Service():worker_([this]{loop();}){}
    ~Service(){{std::lock_guard lock(mutex_);stop_=true;}cv_.notify_one();worker_.join();}
    bool ready()const noexcept{return true;}
#endif
    static Service& instance(){static Service service;return service;}
    template<class Fn> auto call(Fn fn){
#ifdef HYPERDSP_CLAP_MAIN_OWNER
        bool owner=false;
        {
            std::lock_guard lock(mutex_);
            if(main_owner_==std::thread::id{})throw std::logic_error("CLAP main owner not bound");
            owner=main_owner_==std::this_thread::get_id();
        }
        if(owner)return fn();
#endif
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
    static_assert(std::atomic<clap_live::AudioThreadId>::is_always_lock_free);
    std::atomic<clap_live::AudioThreadId> audio_owner_{};
    struct AudioScope {
        ClapEngine* self;
        explicit AudioScope(ClapEngine* engine):self(engine){self->audio_owner_.store(clap_live::current_audio_thread(),std::memory_order_release);}
        ~AudioScope(){self->audio_owner_.store(clap_live::AudioThreadId{},std::memory_order_release);}
    };
    std::thread::id owner_;
    std::shared_ptr<clap_live::Library> library_;
    const clap_plugin_t* plugin_=nullptr;
    bool active_=false,processing_=false,opened_=false;
    std::atomic<bool> callback_{false},failed_{false};
    unsigned channels_=0,latency_=0,note_dialect_=0;
    bool instrument_=false;
    struct NoteEvent {clap_event_note_t note{};clap_event_midi_t midi{};};
    std::array<NoteEvent,512> notes_{};
    unsigned note_count_=0;
    // Some MIDI plugins do not clear held voices on reset. Send explicit
    // releases for delivered note-ons, then all-sounds-off / sustain-off.
    std::array<std::array<bool,128>,16> held_{};
    std::array<clap_event_midi_t,16*(128+3)> panic_midi_{};
    clap_event_note_t choke_{};
    unsigned panic_count_=0;
    int64_t time_=0;
    static ClapEngine& self(const clap_host_t* h){return *static_cast<ClapEngine*>(h->host_data);}
    static const void* extension(const clap_host_t*,const char* id){
        static const clap_host_thread_check_t thread{
            [](const clap_host_t* h){return std::this_thread::get_id()==self(h).owner_;},
            [](const clap_host_t* h){return self(h).audio_owner_.load(std::memory_order_acquire)==clap_live::current_audio_thread();}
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
        [](const clap_input_events_t* e){return static_cast<ClapEngine*>(e->ctx)->event_count_+static_cast<ClapEngine*>(e->ctx)->panic_count_+static_cast<ClapEngine*>(e->ctx)->note_count_;},
        [](const clap_input_events_t* e,uint32_t i)->const clap_event_header_t*{
            auto& s=*static_cast<ClapEngine*>(e->ctx);if(i<s.event_count_)return &s.pending_[s.indexes_[i]].header;
            i-=s.event_count_;
            if(i<s.panic_count_)return s.raw_midi()?&s.panic_midi_[i].header:&s.choke_.header;
            i-=s.panic_count_;if(i>=s.note_count_)return nullptr;
            return s.note_dialect_==CLAP_NOTE_DIALECT_CLAP?&s.notes_[i].note.header:&s.notes_[i].midi.header;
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
    bool open(const std::string& file,const std::string& id,unsigned rate,unsigned channels,bool instrument=false,const ClapState& state={},bool rawMidi=false){
        if((state&&state->size()>clap_state_limit)||opened_||!platform::absolute_library_path(file)||id.empty()||rate<8000||rate>192000||channels<1||channels>8||!clap_live::Service::instance().ready())return false;
        opened_=true;channels_=channels;instrument_=instrument;
        return clap_live::Service::instance().call([&,this]{
            owner_=std::this_thread::get_id();
            library_=clap_live::Service::instance().library(file);
            if(!library_)return false;
            plugin_=library_->factory->create_plugin(library_->factory,&host_,id.c_str());
            if(!plugin_)return false;
            if(!plugin_->destroy){plugin_=nullptr;return false;}
            if(!plugin_->init||!plugin_->get_extension||!plugin_->init(plugin_)||!drain_callbacks())return false;
            if(state){
                auto* ext=static_cast<const clap_plugin_state_t*>(plugin_->get_extension(plugin_,CLAP_EXT_STATE));
                if(!ext||!ext->load)return false;
                struct Reader{const std::string& bytes;size_t offset=0;bool error=false;} reader{*state};
                const clap_istream_t stream{&reader,[](const clap_istream_t* stream,void* data,uint64_t size)->int64_t{
                    auto& r=*static_cast<Reader*>(stream->ctx);
                    if(size&&!data){r.error=true;return -1;}
                    auto count=std::min<uint64_t>(size,r.bytes.size()-r.offset);
                    if(count)std::memcpy(data,r.bytes.data()+r.offset,size_t(count));
                    r.offset+=size_t(count);return int64_t(count);
                }};
                if(!ext->load(plugin_,&stream)||reader.error||!drain_callbacks())return false;
            }
            auto* ports=static_cast<const clap_plugin_audio_ports_t*>(plugin_->get_extension(plugin_,CLAP_EXT_AUDIO_PORTS));
            if(!ports||!ports->count||!ports->get)return false;
            for(bool input:{true,false}){
                if(input&&instrument_){if(ports->count(plugin_,true)!=0)return false;continue;}
                clap_audio_port_info_t info{};
                if(ports->count(plugin_,input)!=1||!ports->get(plugin_,0,input,&info))return false;
                if(instrument_){if(info.channel_count!=1&&info.channel_count!=2)return false;channels_=info.channel_count;}
                else if(info.channel_count!=channels)return false;
            }
            if(instrument_){
                auto* notes=static_cast<const clap_plugin_note_ports_t*>(plugin_->get_extension(plugin_,CLAP_EXT_NOTE_PORTS));
                clap_note_port_info_t info{};
                if(!plugin_->reset||!notes||!notes->count||!notes->get||
                    notes->count(plugin_,true)!=1||!notes->get(plugin_,0,true,&info))return false;
                note_dialect_=rawMidi&&(info.supported_dialects&CLAP_NOTE_DIALECT_MIDI)?CLAP_NOTE_DIALECT_MIDI:
                    (info.supported_dialects&CLAP_NOTE_DIALECT_CLAP)?CLAP_NOTE_DIALECT_CLAP:
                    (info.supported_dialects&CLAP_NOTE_DIALECT_MIDI)?CLAP_NOTE_DIALECT_MIDI:0;
                if(!note_dialect_)return false;
            }
            auto* params=static_cast<const clap_plugin_params_t*>(plugin_->get_extension(plugin_,CLAP_EXT_PARAMS));
            if(params){
                if(!params->count||!params->get_info)return false;
                auto count=params->count(plugin_);if(count>4096)return false;
                for(unsigned i=0;i<count;++i){
                    clap_param_info_t p{};
                    if(!params->get_info(plugin_,i,&p)||p.id==CLAP_INVALID_ID)return false;
                    if(p.flags&(CLAP_PARAM_IS_HIDDEN|CLAP_PARAM_IS_READONLY))continue;
                    if(instrument_&&parameters.size()==max_params)break;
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
            if(latency_>16384||(instrument_&&latency_!=0))return false;
            {AudioScope scope(this);processing_=plugin_->start_processing(plugin_);}
            if(!processing_||!drain_callbacks())return false;
            clap_live::Service::instance().watch(this,[this]{callbacks();});
            return true;
        });
    }
    // Only call on an unpublished, exclusively owned instance. No audio
    // callback may be running while this synchronous lifecycle job executes.
    ClapState snapshot(){
        if(!plugin_||failed())return {};
        return clap_live::Service::instance().call([this]()->ClapState{
            auto* ext=static_cast<const clap_plugin_state_t*>(plugin_->get_extension(plugin_,CLAP_EXT_STATE));
            if(!ext||!ext->save)return {};
            struct Writer{std::string bytes;bool error=false;} writer;
            const clap_ostream_t stream{&writer,[](const clap_ostream_t* stream,const void* data,uint64_t size)->int64_t{
                auto& w=*static_cast<Writer*>(stream->ctx);
                if(w.error||(size&&!data)||size>clap_state_limit-w.bytes.size()){w.error=true;return -1;}
                try{if(size)w.bytes.append(static_cast<const char*>(data),size_t(size));}
                catch(...){w.error=true;return -1;}
                return int64_t(size);
            }};
            if(!ext->save(plugin_,&stream)||writer.error||!drain_callbacks())return {};
            return std::move(writer.bytes);
        });
    }
    unsigned latency()const{return latency_;}
    unsigned channels()const{return channels_;}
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
    bool raw_midi()const{return note_dialect_==CLAP_NOTE_DIALECT_MIDI;}
    bool note(unsigned status,unsigned key,unsigned velocity){
        if(!instrument_||failed()||key>127||velocity>127||status<0x80||status>=0xf0)return false;
        if(!raw_midi()&&(status&0xf0)!=0x90&&(status&0xf0)!=0x80)return false;
        if(note_count_==notes_.size()){panic();failed_.store(true,std::memory_order_release);return false;}
        auto& e=notes_[note_count_++];
        bool on=(status&0xf0)==0x90&&velocity!=0;
        e.note={};e.note.header={sizeof(clap_event_note_t),0,CLAP_CORE_EVENT_SPACE_ID,uint16_t(on?CLAP_EVENT_NOTE_ON:CLAP_EVENT_NOTE_OFF),0};
        e.note.note_id=-1;e.note.port_index=0;e.note.channel=int16_t(status&15);e.note.key=int16_t(key);e.note.velocity=velocity/127.;
        e.midi={};e.midi.header={sizeof(clap_event_midi_t),0,CLAP_CORE_EVENT_SPACE_ID,CLAP_EVENT_MIDI,0};
        e.midi.port_index=0;e.midi.data[0]=uint8_t(status);e.midi.data[1]=uint8_t(key);e.midi.data[2]=uint8_t(velocity);
        return true;
    }
    void panic(){
        note_count_=0;
        if(!instrument_||!processing_||failed())return;
        {AudioScope scope(this);plugin_->reset(plugin_);}
        panic_count_=0;
        if(raw_midi()){
            auto add=[this](unsigned status,unsigned key){
                auto& e=panic_midi_[panic_count_++];e={};
                e.header={sizeof(clap_event_midi_t),0,CLAP_CORE_EVENT_SPACE_ID,CLAP_EVENT_MIDI,0};
                e.port_index=0;e.data[0]=uint8_t(status);e.data[1]=uint8_t(key);
            };
            for(unsigned ch=0;ch<16;++ch){
                add(0xb0|ch,64);
                for(unsigned key=0;key<128;++key)if(held_[ch][key])add(0x80|ch,key);
                add(0xb0|ch,123);add(0xb0|ch,120);
            }
        }else{
            choke_={};choke_.header={sizeof(clap_event_note_t),0,CLAP_CORE_EVENT_SPACE_ID,CLAP_EVENT_NOTE_CHOKE,0};
            choke_.note_id=-1;choke_.port_index=0;choke_.channel=-1;choke_.key=-1;panic_count_=1;
        }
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
        clap_process_t data{time_,frames,nullptr,instrument_?nullptr:&ib,&ob,instrument_?0u:1u,1,&input_events_,&output_events_};
        clap_process_status status;
        {AudioScope scope(this);status=plugin_->process(plugin_,&data);}
        if(raw_midi()){
            if(panic_count_)for(auto& channel:held_)channel.fill(false);
            for(unsigned i=0;i<note_count_;++i){
                const auto& e=notes_[i].midi;auto& channel=held_[e.data[0]&15];
                if((e.data[0]&0xf0)==0x90)channel[e.data[1]]=e.data[2]!=0;
                else if((e.data[0]&0xf0)==0x80)channel[e.data[1]]=false;
            }
        }
        panic_count_=0;note_count_=0;time_+=frames;
        if(status<CLAP_PROCESS_CONTINUE||status>CLAP_PROCESS_SLEEP||failed_.load(std::memory_order_acquire)){
            failed_.store(true,std::memory_order_release);silence();return;
        }
        for(unsigned c=0;c<channels;++c)for(unsigned i=0;i<frames;++i){
            if(!std::isfinite(out[c][i])){failed_.store(true,std::memory_order_release);silence();return;}
            audio[c][i]=out[c][i];
        }
    }
};
}
#endif
