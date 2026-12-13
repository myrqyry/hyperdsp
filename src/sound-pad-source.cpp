#include <obs-module.h>
#include <util/platform.h>
#include "framework/dsp/wav_audio.hpp"
#include "platform/native_library.hpp"
#include <array>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <string>
#ifdef HYPERDSP_WITH_BUILDER
#include "ui/sound_pad_panel.hpp"
#endif
namespace {
constexpr unsigned count=16;
using Clock=std::chrono::steady_clock;
using Paths=std::array<std::string,count>;
struct PadSource {
    obs_source_t* source;
    std::mutex mutex;
    std::condition_variable cv;
    Paths paths;
    std::array<bool,count> ready{};
    std::array<int,count> pending{};
    std::array<int,count> notes{},channels{};
    int learning=-1;
    Clock::time_point learnUntil{};
    unsigned rate=48000;
    uint64_t revision=1,stopEpoch=0;
    bool closing=false;
    std::thread worker;
    explicit PadSource(obs_source_t* s):source(s){}
    ~PadSource(){{std::lock_guard lock(mutex);closing=true;cv.notify_all();}if(worker.joinable())worker.join();}
    bool active()const{return obs_source_active(source)&&obs_source_enabled(source)&&!obs_source_removed(source);}
    void update(obs_data_t* s){
        Paths next;
        std::array<int,count> n{},ch{};
        for(unsigned i=0;i<count;++i)next[i]=obs_data_get_string(s,("pad_"+std::to_string(i)).c_str());
        for(unsigned i=0;i<count;++i){const auto suffix=std::to_string(i);
            n[i]=int(std::clamp<int64_t>(obs_data_get_int(s,("midi_note_"+suffix).c_str()),-1,127));
            ch[i]=int(std::clamp<int64_t>(obs_data_get_int(s,("midi_channel_"+suffix).c_str()),0,16));}
        obs_audio_info ai{};unsigned r=obs_get_audio_info(&ai)?ai.samples_per_sec:48000;
        if(r<8000||r>192000)return;
        std::lock_guard lock(mutex);
        notes=n;channels=ch;
        if(next==paths&&r==rate)return;
        paths=std::move(next);rate=r;++revision;ready.fill(false);pending.fill(0);cv.notify_all();
    }
    bool trigger(int64_t pad,int64_t velocity){
        std::lock_guard lock(mutex);
        if(closing||!active()||pad<0||pad>=count||velocity<1||velocity>127||!ready[pad])return false;
        pending[pad]=int(velocity);cv.notify_all();return true;
    }
    bool learn(int64_t pad){
        std::lock_guard lock(mutex);
        if(closing||pad< -1||pad>=int64_t(count))return false;
        learning=int(pad);learnUntil=Clock::now()+std::chrono::seconds(15);return true;
    }
    int learningPad(){std::lock_guard lock(mutex);if(Clock::now()>=learnUntil)learning=-1;return learning;}
    bool midi(int64_t status,int64_t note,int64_t velocity){
        if(status<0x80||status>=0xf0||note<0||note>127||velocity<0||velocity>127)return false;
        int learned=-1;const int channel=int(status&15)+1;
        {
            std::lock_guard lock(mutex);
            if(closing||!active())return false;
            if(Clock::now()>=learnUntil)learning=-1;
            if((status&0xf0)==0xb0&&(note==120||note==123)){pending.fill(0);++stopEpoch;learning=-1;cv.notify_all();return true;}
            if((status&0xf0)!=0x90||!velocity)return false;
            if(learning>=0){learned=learning;learning=-1;}
            else{
                bool accepted=false;
                for(unsigned i=0;i<count;++i)if(notes[i]==note&&(!channels[i]||channels[i]==channel)&&ready[i]){pending[i]=int(velocity);accepted=true;}
                if(accepted)cv.notify_all();return accepted;
            }
        }
        // Persist only the learned fields; OBS owns settings and invokes update.
        // Do not call OBS update while holding the render-state mutex.
        auto* data=obs_data_create();const auto suffix=std::to_string(learned);
        obs_data_set_int(data,("midi_note_"+suffix).c_str(),note);
        obs_data_set_int(data,("midi_channel_"+suffix).c_str(),channel);
        obs_source_update(source,data);obs_data_release(data);return true;
    }
    void stop(){std::lock_guard lock(mutex);pending.fill(0);++stopEpoch;learning=-1;cv.notify_all();}
    void run(){
        std::array<std::vector<std::vector<float>>,count> samples;
        std::array<size_t,count> cursor{};
        std::array<float,count> gain{};
        std::array<float,1920> left{},right{};
        uint64_t applied=0,seenStop=0,timestamp=0,remainder=0;
        unsigned r=48000;bool wasActive=false;
        auto next=Clock::now();
        for(;;){
            Paths draft;uint64_t rev=0;std::array<int,count> events{};
            {
                std::unique_lock lock(mutex);
                if(closing)return;
                if(applied!=revision){draft=paths;rev=revision;r=rate;}
                else if(!active()){
                    gain.fill(0);pending.fill(0);wasActive=false;
                    cv.wait_for(lock,std::chrono::milliseconds(20));continue;
                }else if(wasActive&&Clock::now()<next){cv.wait_until(lock,next);continue;}
                else{
                    if(stopEpoch!=seenStop){gain.fill(0);seenStop=stopEpoch;}
                    events=pending;pending.fill(0);
                }
            }
            if(rev){
                std::array<bool,count> loaded{};
                size_t bytes=0;
                for(unsigned i=0;i<count;++i){
                    samples[i].clear();
                    if(draft[i].empty())continue;
                    try{
                        auto pcm=hyperdsp::load_bounded_wav(hyperdsp::platform::native_path(draft[i]),r,2,false,false,false);
                        size_t n=pcm.size()*pcm[0].size()*sizeof(float);
                        if(n<=64*1024*1024-bytes){bytes+=n;samples[i]=std::move(pcm);loaded[i]=true;}
                    }catch(const std::exception& e){blog(LOG_WARNING,"[HyperDSP] Pad %u: %s",i+1,e.what());}
                }
                applied=rev;gain.fill(0);wasActive=false;
                std::lock_guard lock(mutex);
                if(revision==rev)ready=loaded;
                continue;
            }
            const unsigned frames=r/100;
            const auto interval=std::chrono::nanoseconds(uint64_t(frames)*1000000000/r);
            if(!wasActive||Clock::now()>next+interval*2){next=Clock::now();timestamp=os_gettime_ns();remainder=0;if(wasActive)gain.fill(0);}
            wasActive=true;
            for(unsigned p=0;p<count;++p)if(events[p]&&!samples[p].empty()){cursor[p]=0;gain[p]=float(events[p])/127;}
            std::fill_n(left.data(),frames,0);std::fill_n(right.data(),frames,0);
            for(unsigned p=0;p<count;++p)if(gain[p]>0&&!samples[p].empty()){
                auto& pcm=samples[p];const auto& l=pcm[0];const auto& rr=pcm[pcm.size()-1];
                for(unsigned i=0;i<frames&&cursor[p]<l.size();++i,++cursor[p]){
                    left[i]+=l[cursor[p]]*gain[p];right[i]+=rr[cursor[p]]*gain[p];
                }
                if(cursor[p]>=l.size())gain[p]=0;
            }
            for(unsigned i=0;i<frames;++i){left[i]=std::clamp(left[i],-1.f,1.f);right[i]=std::clamp(right[i],-1.f,1.f);}
            obs_source_audio a{};a.data[0]=reinterpret_cast<uint8_t*>(left.data());a.data[1]=reinterpret_cast<uint8_t*>(right.data());
            a.frames=frames;a.samples_per_sec=r;a.speakers=SPEAKERS_STEREO;a.format=AUDIO_FORMAT_FLOAT_PLANAR;a.timestamp=timestamp;
            bool emit;{std::lock_guard lock(mutex);emit=!closing&&revision==applied&&stopEpoch==seenStop;}
            if(emit&&active())obs_source_output_audio(source,&a);
            auto numer=uint64_t(frames)*1000000000+remainder;timestamp+=numer/r;remainder=numer%r;next+=interval;
        }
    }
};
void* create(obs_data_t* s,obs_source_t* source){
    try{
        auto p=std::make_unique<PadSource>(source);p->update(s);
        auto* h=obs_source_get_proc_handler(source);
        proc_handler_add(h,"void hyperdsp_pad_trigger_v1(int pad, int velocity, out bool accepted)",[](void* v,calldata_t* d){calldata_set_bool(d,"accepted",static_cast<PadSource*>(v)->trigger(calldata_int(d,"pad"),calldata_int(d,"velocity")));},p.get());
        proc_handler_add(h,"void hyperdsp_pad_status_v1(int pad, out bool ready)",[](void* v,calldata_t* d){auto& p=*static_cast<PadSource*>(v);auto i=calldata_int(d,"pad");std::lock_guard lock(p.mutex);calldata_set_bool(d,"ready",i>=0&&i<count&&p.ready[i]);},p.get());
        proc_handler_add(h,"void hyperdsp_instrument_midi_v1(int status, int data1, int data2, out bool accepted)",[](void* v,calldata_t* d){calldata_set_bool(d,"accepted",static_cast<PadSource*>(v)->midi(calldata_int(d,"status"),calldata_int(d,"data1"),calldata_int(d,"data2")));},p.get());
        proc_handler_add(h,"void hyperdsp_pad_learn_v1(int pad, out bool accepted)",[](void* v,calldata_t* d){calldata_set_bool(d,"accepted",static_cast<PadSource*>(v)->learn(calldata_int(d,"pad")));},p.get());
        proc_handler_add(h,"void hyperdsp_pad_learning_v1(out int pad)",[](void* v,calldata_t* d){calldata_set_int(d,"pad",static_cast<PadSource*>(v)->learningPad());},p.get());
        proc_handler_add(h,"void hyperdsp_pad_stop_v1()",[](void* v,calldata_t*){static_cast<PadSource*>(v)->stop();},p.get());
        proc_handler_add(h,"void mqr_source_actions_v1(out string json)",[](void*,calldata_t* d){
#ifdef HYPERDSP_WITH_BUILDER
            calldata_set_string(d,"json",R"([{"id":"open_panel","label":"Open Sound Pad dock"},{"id":"panic","label":"Stop all pads"}])");
#else
            calldata_set_string(d,"json",R"([{"id":"panic","label":"Stop all pads"}])");
#endif
        },p.get());
        proc_handler_add(h,"void mqr_source_action_v1(string id, out bool accepted)",[](void* v,calldata_t* d){
            auto* p=static_cast<PadSource*>(v);const char* id=calldata_string(d,"id");bool ok=false;
            if(id&&std::string_view(id)=="panic"){p->stop();ok=true;}
#ifdef HYPERDSP_WITH_BUILDER
            else if(id&&std::string_view(id)=="open_panel")ok=hyperdsp::show_sound_pad(p->source);
#endif
            calldata_set_bool(d,"accepted",ok);
        },p.get());
        p->worker=std::thread([ptr=p.get()]{try{ptr->run();}catch(const std::exception& e){blog(LOG_ERROR,"[HyperDSP] Sound Pad: %s",e.what());std::lock_guard lock(ptr->mutex);ptr->ready.fill(false);}});
        return p.release();
    }catch(...){return nullptr;}
}
void destroy(void* p){delete static_cast<PadSource*>(p);}
void update(void* p,obs_data_t* s){static_cast<PadSource*>(p)->update(s);}
void deactivate(void* p){static_cast<PadSource*>(p)->stop();}
const char* name(void*){return "HyperDSP Sound Pad";}
void defaults(obs_data_t* s){for(unsigned i=0;i<count;++i){const auto key=std::to_string(i);obs_data_set_default_int(s,("midi_note_"+key).c_str(),36+i);obs_data_set_default_int(s,("midi_channel_"+key).c_str(),0);}}
obs_properties_t* properties(void* p){
    auto* props=obs_properties_create();
#ifdef HYPERDSP_WITH_BUILDER
    if(p)obs_properties_add_button2(props,"open_panel","Open Sound Pad dock",[](obs_properties_t*,obs_property_t*,void* v){hyperdsp::show_sound_pad(static_cast<PadSource*>(v)->source);return false;},p);
#endif
    for(unsigned i=0;i<count;++i){auto key="pad_"+std::to_string(i);auto label="Pad "+std::to_string(i+1);obs_properties_add_path(props,key.c_str(),label.c_str(),OBS_PATH_FILE,"WAV (*.wav)",nullptr);}
    auto* midi=obs_properties_create();
    for(unsigned i=0;i<count;++i){auto key=std::to_string(i),label="Pad "+std::to_string(i+1);obs_properties_add_int(midi,("midi_note_"+key).c_str(),(label+" note (-1 = off)").c_str(),-1,127,1);obs_properties_add_int(midi,("midi_channel_"+key).c_str(),(label+" channel (0 = any)").c_str(),0,16,1);}
    obs_properties_add_group(props,"midi_mapping","MIDI mapping",OBS_GROUP_NORMAL,midi);
    return props;
}
}
extern "C" {
obs_source_info sound_pad_source={.id="hyperdsp_sound_pad",.type=OBS_SOURCE_TYPE_INPUT,.output_flags=OBS_SOURCE_AUDIO,.get_name=name,.create=create,.destroy=destroy,.get_defaults=defaults,.get_properties=properties,.update=update,.deactivate=deactivate};
}
