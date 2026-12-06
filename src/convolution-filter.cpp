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
    obs_source_t* source=nullptr;
    std::string accepted_path;
    bool accepted_normalize=false,accepted_matrix=false;
    unsigned accepted_predelay=0;
    Packet accepted;
    RealtimeHandoff<Packet> handoff;
};
const char* name(void*){return "HyperDSP Convolution";}
void defaults(obs_data_t* s){
    obs_data_set_default_string(s,"ir_path","");
    obs_data_set_default_bool(s,"normalize",false);
    obs_data_set_default_bool(s,"true_stereo",false);
    obs_data_set_default_int(s,"predelay_ms",0);
    obs_data_set_default_double(s,"mix",1);
    obs_data_set_default_double(s,"gain_db",0);
}
void apply(void* p,obs_data_t* s,bool force_reload){
    auto* f=static_cast<Source*>(p);if(!f)return;
    std::lock_guard lock(f->control);
    obs_audio_info ai{};if(!obs_get_audio_info(&ai))return;
    unsigned channels=get_audio_channels(ai.speakers);
    if(!channels||channels>MAX_AUDIO_CHANNELS||ai.samples_per_sec<8000||ai.samples_per_sec>192000)return;
    try{
        std::string path=obs_data_get_string(s,"ir_path");
        const bool normalize=obs_data_get_bool(s,"normalize");
        const bool matrix=obs_data_get_bool(s,"true_stereo");
        const auto predelay=unsigned(std::clamp<long long>(obs_data_get_int(s,"predelay_ms"),0,200));
        Packet next=f->accepted;
        if(force_reload||matrix!=f->accepted_matrix||predelay!=f->accepted_predelay||normalize!=f->accepted_normalize||path!=f->accepted_path||next.rate!=ai.samples_per_sec||next.channels!=channels){
            next.engine.reset();
            if(!path.empty()){
                auto native=platform::native_path(path);
                if(!native.is_absolute())throw std::runtime_error("Select an absolute WAV path");
                auto ir=load_convolution_wav(native,ai.samples_per_sec,channels,normalize,matrix);
                next.engine=std::make_shared<Convolution>();
                next.engine->prepare(ai.samples_per_sec,channels,ir,matrix,predelay);
            }
        }
        next.rate=ai.samples_per_sec;next.channels=channels;
        double mix=obs_data_get_double(s,"mix"),db=obs_data_get_double(s,"gain_db");
        next.mix=std::isfinite(mix)?float(std::clamp(mix,0.0,1.0)):1;
        next.gain=std::isfinite(db)?float(std::pow(10.0,std::clamp(db,-60.0,12.0)/20)):1;
        auto packet=std::make_unique<Packet>(next);
        f->accepted=std::move(next);f->accepted_path=std::move(path);f->accepted_normalize=normalize;f->accepted_matrix=matrix;f->accepted_predelay=predelay;
        f->handoff.publish(std::move(packet));
    }catch(const std::exception& e){blog(LOG_WARNING,"[HyperDSP Convolution] IR rejected; preserving last valid processor: %s",e.what());}
}
void update(void* p,obs_data_t* s){apply(p,s,false);}
void* create(obs_data_t* s,obs_source_t* source){auto f=std::make_unique<Source>();f->source=source;update(f.get(),s);return f.release();}
bool reload(obs_properties_t*,obs_property_t*,void* ptr){
    auto* f=static_cast<Source*>(ptr);if(!f||!f->source)return false;
    auto* settings=obs_source_get_settings(f->source);
    if(settings){apply(f,settings,true);obs_data_release(settings);}
    return false;
}
void destroy(void* p){delete static_cast<Source*>(p);}
obs_properties_t* properties(void* ptr){
    auto* p=obs_properties_create();
    auto* ir=obs_properties_add_path(p,"ir_path","Impulse response",OBS_PATH_FILE,"WAV (*.wav *.WAV)",nullptr);
    obs_property_set_long_description(ir,"Mono or matching channel count; 8–192 kHz automatically resampled to OBS rate; PCM16/24/32 or float32; up to four seconds. Empty path bypasses.");
    auto* normalize=obs_properties_add_bool(p,"normalize","Normalize IR peak");
    obs_property_set_long_description(normalize,"Scale all IR channels together to a peak of 1; preserves relative channel levels, not loudness. Off preserves the source coefficients.");
    auto* matrix=obs_properties_add_bool(p,"true_stereo","True stereo (four-channel IR)");
    obs_property_set_long_description(matrix,"Stereo stream only. WAV channel order: L to L, L to R, R to L, R to R. Off uses independent channels.");
    auto* predelay=obs_properties_add_int_slider(p,"predelay_ms","Pre-delay",0,200,1);
    obs_property_int_set_suffix(predelay," ms");
    obs_property_set_long_description(predelay,"Wet path only. Changing this value rebuilds the IR and resets its tail.");
    if(ptr)obs_properties_add_button2(p,"reload_ir","Reload impulse response",reload,ptr);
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
