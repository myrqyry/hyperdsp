#include <obs-module.h>
#include <util/platform.h>
#include <callback/proc.h>
#include <callback/calldata.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cmath>
#include <cstdint>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <vector>
#include <memory>

namespace {
using namespace std::chrono_literals;
constexpr unsigned sam_rate=22050;
constexpr size_t sam_capacity=10*sam_rate;
constexpr const char* unavailable="SAM backend unavailable";
constexpr const char* invalid_text="Invalid text (1-80 supported ASCII characters required)";
using Render=int(*)(const char*,unsigned,unsigned,unsigned,unsigned,int,int,uint8_t*,size_t,size_t*);
using Version=unsigned(*)();
// This is a trusted build-time local dependency, never a path from a scene.
// Standard public builds neither load nor package any historical code.
struct Backend {
    void* module=nullptr;
    Render render=nullptr;
    Backend(){
#ifdef HYPERDSP_SAM_REFERENCE_LIBRARY
        module=os_dlopen(HYPERDSP_SAM_REFERENCE_LIBRARY);
        if(module){
            auto version=reinterpret_cast<Version>(os_dlsym(module,"voice_sam_abi_version"));
            if(version&&version()==1)
                render=reinterpret_cast<Render>(os_dlsym(module,"voice_sam_render"));
            if(!render){os_dlclose(module);module=nullptr;}
        }
#endif
    }
    ~Backend(){if(module)os_dlclose(module);}
    Backend(const Backend&)=delete;
    Backend& operator=(const Backend&)=delete;
};
std::mutex render_gate; // historical reference has global state; workers only.
struct Request {
    std::string text;
    bool sam=true;
    unsigned pitch=64,speed=72,mouth=128,throat=128;
    bool sing=false,phonetic=false;
    unsigned repeat_count=1,repeat_gap=0,dac_bits=8,sample_hold=1;
    float volume=1;
};
bool valid(const std::string& text){
    if(text.empty()||text.size()>80)return false;
    bool meaningful=false;
    for(unsigned char c:text){
        const bool alnum=(c>='A'&&c<='Z')||(c>='a'&&c<='z')||(c>='0'&&c<='9');
        meaningful|=alnum;
        if(!alnum&&std::string_view(" .,!?'-/").find(char(c))==std::string_view::npos)return false;
    }
    return meaningful;
}
struct State {
    explicit State(obs_source_t* s):source(s){}
    obs_source_t* source;
    Backend backend;
    std::mutex mutex;
    std::condition_variable cv;
    std::thread worker;
    std::atomic<uint64_t> generation{0};
    bool closing=false,pending=false,replay=false;
    Request request;
    const char* status="Ready";
    bool current(uint64_t g)const{return generation.load(std::memory_order_acquire)==g;}
    void report(uint64_t g,const char* value){
        std::lock_guard lock(mutex);
        if(current(g))status=value;
    }
    void stop(){
        std::lock_guard lock(mutex);
        ++generation;pending=false;status="Stopped";cv.notify_all();
    }
    bool enqueue(bool repeat,Request r={}){
        std::lock_guard lock(mutex);
        if(closing)return false;
        ++generation;pending=true;replay=repeat;
        request=std::move(r);
        status="Queued";cv.notify_all();return true;
    }
};
bool play(State& s,const std::vector<float>& samples,uint64_t g){
    constexpr size_t block=441; // 20 ms at native rate
    const auto start=std::chrono::steady_clock::now();
    const auto stamp=os_gettime_ns();
    for(size_t pos=0;pos<samples.size();pos+=block){
        const auto elapsed=std::chrono::nanoseconds(uint64_t(pos)*1000000000ULL/sam_rate);
        {
            std::unique_lock lock(s.mutex);
            s.cv.wait_until(lock,start+elapsed,[&]{return !s.current(g);});
            if(!s.current(g))return false;
        }
        if(!obs_source_enabled(s.source)||!obs_source_active(s.source))return false;
        if(std::chrono::steady_clock::now()>start+elapsed+250ms)return false;
        obs_source_audio audio{};
        audio.data[0]=reinterpret_cast<const uint8_t*>(samples.data()+pos);
        audio.frames=uint32_t(std::min(block,samples.size()-pos));
        audio.speakers=SPEAKERS_MONO;
        audio.format=AUDIO_FORMAT_FLOAT_PLANAR;
        audio.samples_per_sec=sam_rate;
        audio.timestamp=stamp+uint64_t(elapsed.count());
        obs_source_output_audio(s.source,&audio);
    }
    std::unique_lock lock(s.mutex);
    s.cv.wait_until(lock,start+std::chrono::nanoseconds(uint64_t(samples.size())*1000000000ULL/sam_rate),
                    [&]{return !s.current(g);});
    return s.current(g);
}
void run(State* s){
    std::vector<uint8_t> last;
    for(;;){
        Request r;uint64_t g;bool replay;
        {
            std::unique_lock lock(s->mutex);
            s->cv.wait(lock,[&]{return s->closing||s->pending;});
            if(s->closing)return;
            g=s->generation.load();r=std::move(s->request);replay=s->replay;s->pending=false;
        }
        try{
            if(!s->backend.render){s->report(g,unavailable);continue;}
            if(!obs_source_enabled(s->source)||!obs_source_active(s->source)){
                s->report(g,"Activate and enable this source first");continue;
            }
            if(!replay){
                if(!r.sam){s->report(g,"Unknown speech engine");continue;}
                if(!valid(r.text)){s->report(g,invalid_text);continue;}
                s->report(g,"Rendering");
                std::vector<uint8_t> raw(sam_capacity);size_t n=0;int rc;
                {
                    std::lock_guard gate(render_gate);
                    if(!s->current(g))continue;
                    rc=s->backend.render(r.text.c_str(),r.pitch,r.speed,r.mouth,r.throat,r.sing,r.phonetic,raw.data(),raw.size(),&n);
                }
                if(!s->current(g))continue;
                if(rc||!n||n>raw.size()){
                    s->report(g,"SAM render rejected or failed");continue;
                }
                raw.resize(n);last=std::move(raw);
            }
            if(last.empty()){s->report(g,"Nothing to replay");continue;}
            if(!s->current(g))continue;
            // Keep the successful native DAC render unchanged. Playback
            // coloration can be adjusted even when replaying cached speech.
            std::vector<float> pcm(last.size());
            const unsigned mask=0xffu<<(8-r.dac_bits);
            for(size_t i=0;i<last.size();++i){
                const unsigned value=last[i-i%r.sample_hold]&mask;
                pcm[i]=(int(value)-128)*(0.70710678f/128.f)*r.volume;
            }
            bool completed=true;
            for(unsigned i=0;i<r.repeat_count;++i){
                if(!s->current(g)){completed=false;break;}
                s->report(g,"Speaking");
                if(!play(*s,pcm,g)){completed=false;break;}
                if(i+1<r.repeat_count&&r.repeat_gap){
                    s->report(g,"Repeat gap");
                    std::unique_lock lock(s->mutex);
                    if(s->cv.wait_for(lock,std::chrono::milliseconds(r.repeat_gap),[&]{return !s->current(g);})){
                        completed=false;break;
                    }
                }
            }
            s->report(g,completed?"Finished":"Stopped");
        }catch(...){s->report(g,"Speech render failed");}
    }
}
void defaults(obs_data_t* d){
    obs_data_set_default_string(d,"engine","sam");
    obs_data_set_default_string(d,"text","");
    obs_data_set_default_int(d,"pitch",64);obs_data_set_default_int(d,"speed",72);
    obs_data_set_default_int(d,"mouth",128);obs_data_set_default_int(d,"throat",128);
    obs_data_set_default_bool(d,"sing",false);obs_data_set_default_bool(d,"phonetic",false);
    obs_data_set_default_int(d,"repeat_count",1);obs_data_set_default_int(d,"repeat_gap",0);
    obs_data_set_default_int(d,"dac_bits",8);obs_data_set_default_int(d,"sample_hold",1);
    obs_data_set_default_double(d,"volume",1);
}
Request read_request(obs_data_t* d){
    Request r;r.text=obs_data_get_string(d,"text");
    r.sam=std::string_view(obs_data_get_string(d,"engine"))=="sam";
    auto value=[&](const char* key){return unsigned(std::clamp<int64_t>(obs_data_get_int(d,key),1,255));};
    r.pitch=value("pitch");r.speed=value("speed");r.mouth=value("mouth");r.throat=value("throat");
    r.sing=obs_data_get_bool(d,"sing");r.phonetic=obs_data_get_bool(d,"phonetic");
    r.repeat_count=unsigned(std::clamp<int64_t>(obs_data_get_int(d,"repeat_count"),1,16));
    r.repeat_gap=unsigned(std::clamp<int64_t>(obs_data_get_int(d,"repeat_gap"),0,5000));
    r.dac_bits=unsigned(std::clamp<int64_t>(obs_data_get_int(d,"dac_bits"),2,8));
    r.sample_hold=unsigned(std::clamp<int64_t>(obs_data_get_int(d,"sample_hold"),1,16));
    const double volume=obs_data_get_double(d,"volume");
    r.volume=std::isfinite(volume)?float(std::clamp(volume,0.,1.)):1.f;
    return r;
}
bool speak(obs_properties_t*,obs_property_t*,void* p){
    auto* s=static_cast<State*>(p);if(!s)return false;
    auto* d=obs_source_get_settings(s->source);
    Request r=read_request(d);obs_data_release(d);
    s->enqueue(false,std::move(r));return true;
}
bool replay(obs_properties_t*,obs_property_t*,void* p){
    if(p){
        auto* s=static_cast<State*>(p);auto* d=obs_source_get_settings(s->source);
        Request r=read_request(d);obs_data_release(d);
        s->enqueue(true,std::move(r));
    }
    return true;
}
bool stop(obs_properties_t*,obs_property_t*,void* p){
    if(p)static_cast<State*>(p)->stop();
    return true;
}
bool refresh(obs_properties_t* props,obs_property_t*,void* p){
    if(!p)return false;
    auto* s=static_cast<State*>(p);std::lock_guard lock(s->mutex);
    obs_property_set_description(obs_properties_get(props,"status"),s->status);
    return true;
}
obs_properties_t* properties(void* p){
    auto* props=obs_properties_create();
    auto* engine=obs_properties_add_list(props,"engine","Voice engine",OBS_COMBO_TYPE_LIST,OBS_COMBO_FORMAT_STRING);
    obs_property_list_add_string(engine,"SAM — C64 C-port reference (experimental)","sam");
    obs_properties_add_text(props,"text","Text / phonemes",OBS_TEXT_MULTILINE);
    obs_properties_add_int_slider(props,"pitch","Pitch",1,255,1);
    obs_properties_add_int_slider(props,"speed","Speed (higher = slower)",1,255,1);
    obs_properties_add_int_slider(props,"mouth","Mouth",1,255,1);
    obs_properties_add_int_slider(props,"throat","Throat",1,255,1);
    obs_properties_add_bool(props,"sing","Singing mode");
    obs_properties_add_bool(props,"phonetic","Phonetic input");
    obs_properties_add_int_slider(props,"dac_bits","DAC resolution",2,8,1);
    obs_properties_add_int_slider(props,"sample_hold","Sample hold",1,16,1);
    obs_properties_add_float_slider(props,"volume","Playback volume",0,1,.01);
    obs_properties_add_int_slider(props,"repeat_count","Play count",1,16,1);
    auto* gap=obs_properties_add_int_slider(props,"repeat_gap","Pause between repeats",0,5000,10);
    obs_property_int_set_suffix(gap," ms");
    auto* s=static_cast<State*>(p);
    const char* current="Ready";
    if(s){std::lock_guard lock(s->mutex);current=s->status;}
    auto* note=obs_properties_add_text(props,"status",current,OBS_TEXT_INFO);
    obs_property_text_set_info_word_wrap(note,true);
    obs_properties_add_button2(props,"speak","Speak",speak,nullptr);
    obs_properties_add_button2(props,"stop","Stop",stop,nullptr);
    obs_properties_add_button2(props,"replay","Replay last successful render",replay,nullptr);
    obs_properties_add_button2(props,"refresh_status","Refresh status",refresh,nullptr);
    return props;
}
void status(void* p,calldata_t* d){
    auto* s=static_cast<State*>(p);std::lock_guard lock(s->mutex);
    calldata_set_string(d,"status",s->status);
}
void* create(obs_data_t*,obs_source_t* source){
    try{
        auto s=std::make_unique<State>(source);
        if(!s->backend.render)s->status=unavailable;
        proc_handler_add(obs_source_get_proc_handler(source),"void hyperdsp_retro_speech_status_v1(out string status)",status,s.get());
        s->worker=std::thread(run,s.get());
        return s.release();
    }catch(...){return nullptr;}
}
void destroy(void* p){
    auto* s=static_cast<State*>(p);
    {std::lock_guard lock(s->mutex);s->closing=true;++s->generation;s->cv.notify_all();}
    if(s->worker.joinable())s->worker.join();
    delete s;
}
void deactivate(void* p){static_cast<State*>(p)->stop();}
const char* name(void*){return "HyperDSP Retro Speech";}
}
extern "C" {
obs_source_info retro_speech_source={
    .id="hyperdsp_retro_speech",.type=OBS_SOURCE_TYPE_INPUT,.output_flags=OBS_SOURCE_AUDIO,
    .get_name=name,.create=create,.destroy=destroy,.get_defaults=defaults,
    .get_properties=properties,.deactivate=deactivate
};
}
