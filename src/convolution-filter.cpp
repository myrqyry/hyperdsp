#include <obs-module.h>
#include "framework/dsp/convolution_wav.hpp"
#include "framework/dsp/realtime_handoff.hpp"
#include "platform/native_library.hpp"
#include <mutex>
namespace {
using namespace hyperdsp;
struct Packet {
    std::shared_ptr<Convolution> engine;
    unsigned rate=0,channels=0;
    float mix=1,gain=1;
};
struct Source {
    std::mutex control;
    std::string accepted_path;
    Packet accepted;
    RealtimeHandoff<Packet> handoff;
};
const char* name(void*){return "HyperDSP Convolution";}
void defaults(obs_data_t* s){
    obs_data_set_default_string(s,"ir_path","");
    obs_data_set_default_double(s,"mix",1);
    obs_data_set_default_double(s,"gain_db",0);
}
void update(void* p,obs_data_t* s){
    auto* f=static_cast<Source*>(p);if(!f)return;
    std::lock_guard lock(f->control);
    obs_audio_info ai{};if(!obs_get_audio_info(&ai))return;
    unsigned channels=get_audio_channels(ai.speakers);
    if(!channels||channels>MAX_AUDIO_CHANNELS||ai.samples_per_sec<8000||ai.samples_per_sec>192000)return;
    try{
        std::string path=obs_data_get_string(s,"ir_path");
        Packet next=f->accepted;
        if(path!=f->accepted_path||next.rate!=ai.samples_per_sec||next.channels!=channels){
            next.engine.reset();
            if(!path.empty()){
                auto native=platform::native_path(path);
                if(!native.is_absolute())throw std::runtime_error("Select an absolute WAV path");
                auto ir=load_convolution_wav(native,ai.samples_per_sec,channels);
                next.engine=std::make_shared<Convolution>();
                next.engine->prepare(ai.samples_per_sec,channels,ir);
            }
        }
        next.rate=ai.samples_per_sec;next.channels=channels;
        double mix=obs_data_get_double(s,"mix"),db=obs_data_get_double(s,"gain_db");
        next.mix=std::isfinite(mix)?float(std::clamp(mix,0.0,1.0)):1;
        next.gain=std::isfinite(db)?float(std::pow(10.0,std::clamp(db,-60.0,12.0)/20)):1;
        auto packet=std::make_unique<Packet>(next);
        f->accepted=std::move(next);f->accepted_path=std::move(path);
        f->handoff.publish(std::move(packet));
    }catch(const std::exception& e){blog(LOG_WARNING,"[HyperDSP Convolution] IR rejected; preserving last valid processor: %s",e.what());}
}
void* create(obs_data_t* s,obs_source_t*){auto f=std::make_unique<Source>();update(f.get(),s);return f.release();}
void destroy(void* p){delete static_cast<Source*>(p);}
obs_properties_t* properties(void*){
    auto* p=obs_properties_create();
    auto* ir=obs_properties_add_path(p,"ir_path","Impulse response",OBS_PATH_FILE,"WAV (*.wav *.WAV)",nullptr);
    obs_property_set_long_description(ir,"Mono or matching channel count; matching OBS sample rate; PCM16/24/32 or float32; up to four seconds. Empty path bypasses.");
    obs_properties_add_float_slider(p,"mix","Wet / dry",0,1,.01);
    auto* gain=obs_properties_add_float_slider(p,"gain_db","Output gain",-60,12,.1);
    obs_property_float_set_suffix(gain," dB");
    return p;
}
obs_audio_data* process(void* p,obs_audio_data* audio){
    auto* f=static_cast<Source*>(p);if(!f||!audio)return audio;
    auto* state=f->handoff.consume();obs_audio_info ai{};
    if(!state||!state->engine||!obs_get_audio_info(&ai)||ai.samples_per_sec!=state->rate||get_audio_channels(ai.speakers)!=state->channels)return audio;
    std::array<float*,MAX_AUDIO_CHANNELS> planes{};
    for(unsigned c=0;c<state->channels;++c)planes[c]=reinterpret_cast<float*>(audio->data[c]);
    state->engine->process(planes.data(),state->channels,audio->frames,state->mix,state->gain);
    return audio;
}
}
extern "C" {
struct obs_source_info convolution_filter={
    .id="hyperdsp_convolution_filter",.type=OBS_SOURCE_TYPE_FILTER,.output_flags=OBS_SOURCE_AUDIO,
    .get_name=name,.create=create,.destroy=destroy,.get_defaults=defaults,.get_properties=properties,.update=update,.filter_audio=process
};
}
