#include "framework/obs/source_audio_pacing.hpp"
#include <obs-module.h>
#include "framework/obs/runtime_properties.hpp"
#include <util/platform.h>
#include <callback/calldata.h>
#include "framework/dsp/fluidsynth_instrument.hpp"
#include "framework/dsp/chip_instrument.hpp"
#include "framework/dsp/bass_instrument.hpp"
#include "framework/dsp/impulse_instrument.hpp"
#include "framework/dsp/clap_instrument.hpp"
#include "clap-catalog.hpp"
#ifdef HYPERDSP_WITH_BUILDER
#include "ui/instrument_keyboard.hpp"
#endif
#ifdef HYPERDSP_WITH_ALSA_MIDI
#include <alsa/asoundlib.h>
#endif
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <condition_variable>
#include <chrono>
#include <mutex>
#include <thread>
#include <vector>
#include <string_view>
namespace {
using namespace hyperdsp;
using Clock=std::chrono::steady_clock;
struct Config{
    std::string path,clap_id;
    float gain=.3f;
    unsigned rate=48000,engine=0,chip_preset=0;
    bool alsa=false,chip_mono=false;
    ChipSettings chip_settings;
    BassSettings bass_settings;unsigned bass_preset=0;
    bool operator==(const Config&)const=default;
};
class MidiPort{
#ifdef HYPERDSP_WITH_ALSA_MIDI
    snd_seq_t* seq_=nullptr;
    int port_=-1;
#endif
public:
    MidiPort()=default;MidiPort(const MidiPort&)=delete;
    ~MidiPort(){
#ifdef HYPERDSP_WITH_ALSA_MIDI
        if(seq_)snd_seq_close(seq_);
#endif
    }
    bool open(){
#ifdef HYPERDSP_WITH_ALSA_MIDI
        if(snd_seq_open(&seq_,"default",SND_SEQ_OPEN_INPUT,SND_SEQ_NONBLOCK)<0){seq_=nullptr;return false;}
        snd_seq_set_client_name(seq_,"HyperDSP MIDI Instrument");
        port_=snd_seq_create_simple_port(seq_,"MIDI In",SND_SEQ_PORT_CAP_WRITE|SND_SEQ_PORT_CAP_SUBS_WRITE,SND_SEQ_PORT_TYPE_MIDI_GENERIC|SND_SEQ_PORT_TYPE_APPLICATION);
        return port_>=0;
#else
        return false;
#endif
    }
    int client()const{
#ifdef HYPERDSP_WITH_ALSA_MIDI
        return seq_&&port_>=0?snd_seq_client_id(seq_):-1;
#else
        return -1;
#endif
    }
    int port()const{
#ifdef HYPERDSP_WITH_ALSA_MIDI
        return port_;
#else
        return -1;
#endif
    }
    void drain(MidiQueue& queue){
#ifdef HYPERDSP_WITH_ALSA_MIDI
        if(!seq_||port_<0)return;
        for(unsigned n=0;n<1024;++n){
            snd_seq_event_t* e=nullptr;int result=snd_seq_event_input(seq_,&e);
            if(result<0||!e){if(result==-ENOSPC)queue.panic();break;}
            MidiMessage m{};
            const auto& note=e->data.note;const auto& ctrl=e->data.control;
            switch(e->type){
            case SND_SEQ_EVENT_NOTEON:m={unsigned(0x90|note.channel),note.note,note.velocity};break;
            case SND_SEQ_EVENT_NOTEOFF:m={unsigned(0x80|note.channel),note.note,note.velocity};break;
            case SND_SEQ_EVENT_KEYPRESS:m={unsigned(0xa0|note.channel),note.note,note.velocity};break;
            case SND_SEQ_EVENT_CONTROLLER:if(ctrl.param<128&&ctrl.value>=0&&ctrl.value<128)m={unsigned(0xb0|ctrl.channel),ctrl.param,unsigned(ctrl.value)};break;
            case SND_SEQ_EVENT_PGMCHANGE:if(ctrl.value>=0&&ctrl.value<128)m={unsigned(0xc0|ctrl.channel),unsigned(ctrl.value),0};break;
            case SND_SEQ_EVENT_CHANPRESS:if(ctrl.value>=0&&ctrl.value<128)m={unsigned(0xd0|ctrl.channel),unsigned(ctrl.value),0};break;
            case SND_SEQ_EVENT_PITCHBEND:if(ctrl.value>=-8192&&ctrl.value<8192){unsigned v=ctrl.value+8192;m={unsigned(0xe0|ctrl.channel),v&127,v>>7};}break;
            case SND_SEQ_EVENT_RESET:queue.panic();break;
            default:break;
            }
            if(m.valid())queue.push(m);
            snd_seq_free_event(e);
        }
#endif
    }
};
struct State{
    obs_source_t* source;
    std::mutex mutex;
    std::condition_variable cv;
    Config config;
    uint64_t revision=0;
    bool closing=false,ready=false,audition=false,raw_midi=false;
    int client=-1,port=-1;
    std::string status="Preparing instrument";
    MidiQueue queue;
    std::array<unsigned char,128> note_activity{}; // last delivered MIDI note state, not voice envelope
    std::thread worker;
    explicit State(obs_source_t* s):source(s){}
    ~State(){{std::lock_guard lock(mutex);closing=true;cv.notify_all();}if(worker.joinable())worker.join();}
    void update(Config c){
        std::lock_guard lock(mutex);
        if(revision&&config==c)return;
        config=std::move(c);++revision;queue.panic();note_activity.fill(0);audition=false;ready=false;client=port=-1;
        status=config.engine==impulse_engine_id?"Preparing impulse exciter":config.engine==clap_engine_id?"Preparing CLAP instrument":config.engine==bass_engine_id?"Preparing Bass Finger":config.engine?"Preparing chip":config.path.empty()?"Select a SoundFont":"Loading SoundFont";cv.notify_all();
    }
    bool is_active() const {return obs_source_active(source)&&obs_source_enabled(source)&&!obs_source_removed(source);}
    void activate(bool on){
        std::lock_guard lock(mutex);if(!on){queue.panic();note_activity.fill(0);audition=false;}cv.notify_all();
    }
    bool midi(MidiMessage message){
        std::lock_guard lock(mutex);
        if(config.engine==clap_engine_id&&!raw_midi&&(message.status&0xf0)!=0x80&&(message.status&0xf0)!=0x90)return false;
        return ready&&is_active()&&!closing&&queue.push(message);
    }
    bool action(std::string_view id){
        std::lock_guard lock(mutex);
        if(id=="retry"&&!closing){++revision;ready=false;status="Preparing instrument";queue.panic();cv.notify_all();return true;}
        if(id=="panic"){queue.panic();note_activity.fill(0);audition=false;return true;}
        if(id!="audition"||!ready||!is_active()||closing)return false;
        audition=true;return true;
    }
    void run(){
        uint64_t applied=0;
        std::unique_ptr<Instrument> engine;
        std::unique_ptr<MidiPort> input;
        MidiQueue events;
        std::array<std::array<unsigned char,128>,16> channel_notes{};
        auto clear_notes=[&]{for(auto& ch:channel_notes)ch.fill(0);};
        auto track=[&](MidiMessage event){
            const auto status=event.status&0xf0,ch=event.status&15;
            if(status==0x80||status==0x90)channel_notes[ch][event.data1]=status==0x80?0:static_cast<unsigned char>(event.data2);
            else if(status==0xb0&&(event.data1==120||event.data1==123))channel_notes[ch].fill(0);
        };
        Config cfg;
        unsigned audition_remaining=0;
        bool was_active=false;
        std::vector<float> l,r;
        auto next=Clock::now();
        uint64_t timestamp=0,remainder=0;
        for(;;){
            Config change;uint64_t generation=0;bool playing=false,start_note=false;
            {
                std::unique_lock lock(mutex);
                if(closing)break;
                if(applied!=revision){change=config;generation=revision;}
                else{
                    playing=is_active();
                    if(!playing||!engine){
                        if(was_active&&engine){engine->panic();queue.panic();clear_notes();note_activity.fill(0);audition=false;}
                        was_active=false;audition_remaining=0;
                        if(input){MidiQueue ignored;input->drain(ignored);}
                        cv.wait_for(lock,std::chrono::milliseconds(20),[&]{return closing||revision!=applied||(is_active()&&engine);});
                        continue;
                    }
                    if(Clock::now()<next){cv.wait_until(lock,next,[&]{return closing||revision!=applied||!is_active();});continue;}
                    if(queue.take_panic())events.panic();
                    MidiMessage m;while(queue.pop(m))events.push(m);
                    start_note=audition;audition=false;
                }
            }
            if(generation){
                engine.reset();events.panic();clear_notes();audition_remaining=0;was_active=false;
                // Keep a successfully opened ALSA endpoint across sound
                // edits: replacing the synth must not drop subscriptions.
                if(!change.alsa)input.reset();
                if(input){MidiQueue ignored;input->drain(ignored);}
                std::string result="Select a SoundFont";
                bool raw=false;
                try{
                    if(!valid_source_audio_rate(change.rate))throw std::runtime_error("Unsupported audio rate");
                    if(change.engine==impulse_engine_id){engine=std::make_unique<ImpulseInstrument>(change.gain);result="Impulse exciter ready · attach a Neural Resonator filter";}
                    else if(change.engine==clap_engine_id){
#ifdef __linux__
                        auto allowed=clap_instrument_allowlist();
                        if(std::find(allowed.begin(),allowed.end(),change.clap_id)==allowed.end())throw std::runtime_error("CLAP instrument missing from local scanned catalog");
                        auto synth=std::make_unique<ClapInstrument>(change.clap_id,change.rate,change.gain,ClapPatch{},ClapState{},true);
                        raw=synth->raw_midi();engine=std::move(synth);
                        result=raw?"CLAP instrument ready (MIDI channel voice)":"CLAP instrument ready (notes only)";
#else
                        throw std::runtime_error("CLAP instrument hosting requires Linux");
#endif
                    }else if(change.engine==bass_engine_id){
                        engine=std::make_unique<BassInstrument>(change.rate,change.gain,change.bass_preset,change.bass_settings);
                        result="Bass Finger ready";
                    }else if(change.engine){
                        engine=std::make_unique<ChipInstrument>(ChipKind(change.engine-1),change.rate,change.gain,change.chip_preset,change.chip_settings,change.chip_mono);
                        result=std::string(chip_names[change.engine-1])+" ready";
                    }else if(!change.path.empty()){
                        engine=std::make_unique<FluidInstrument>(change.path,change.rate,change.gain);
                        result="SoundFont ready";
                    }
                    if(engine&&change.alsa&&!input){input=std::make_unique<MidiPort>();if(!input->open()){input.reset();result+="; ALSA MIDI unavailable";}}
                    if(!engine)input.reset();
                    if(input){MidiQueue ignored;input->drain(ignored);}
                }catch(const std::exception& e){result=e.what();engine.reset();input.reset();}
                cfg=std::move(change);applied=generation;
                bool refresh=false;
                {
                    std::lock_guard lock(mutex);
                    if(!closing&&revision==generation){ready=bool(engine);raw_midi=raw;status=std::move(result);client=input?input->client():-1;port=input?input->port():-1;refresh=true;}
                }
                if(refresh&&!obs_source_removed(source))obs_source_update_properties(source);
                continue;
            }
            if(!engine||!playing)continue;
            const unsigned frames=source_audio_frames(cfg.rate);
            if(!frames){engine.reset();continue;}
            if(l.size()!=frames){l.resize(frames);r.resize(frames);}
            const auto interval=source_audio_interval(cfg.rate);
            const auto now=Clock::now();
            const auto pacing=hyperdsp::source_audio_pacing(was_active,now-next,interval);
            if(pacing!=hyperdsp::SourceAudioPacing::keep){
                next=now;timestamp=os_gettime_ns();remainder=0;
                if(pacing==hyperdsp::SourceAudioPacing::restart){events.panic();audition_remaining=0;}
            }
            was_active=true;
            if(input)input->drain(events);
            bool notes_changed=false;
            if(events.take_panic()){engine->panic();clear_notes();notes_changed=true;audition_remaining=0;}
            auto deliver=[&](MidiMessage event){
                const bool accepted=engine->midi(event);
                const auto status=event.status&0xf0;
                // An already stolen voice can reject its note-off. The
                // incoming MIDI key is nevertheless no longer held.
                if(accepted||status==0x80||(status==0x90&&event.data2==0)||
                    (status==0xb0&&(event.data1==120||event.data1==123))){track(event);notes_changed=true;}
            };
            MidiMessage event;while(events.pop(event))deliver(event);
            if(start_note){deliver({0x80,60,0});deliver({0x90,60,100});audition_remaining=40;}
            if(audition_remaining&&!--audition_remaining)deliver({0x80,60,0});
            if(notes_changed){
                std::array<unsigned char,128> snapshot{};
                for(const auto& ch:channel_notes)for(size_t i=0;i<snapshot.size();++i)snapshot[i]=std::max(snapshot[i],ch[i]);
                std::lock_guard lock(mutex);
                if(!closing&&revision==applied&&is_active())note_activity=snapshot;
            }
            if(!engine->render(l.data(),r.data(),frames)){std::fill_n(l.data(),frames,0.f);std::fill_n(r.data(),frames,0.f);}
            if(!engine->healthy()){
                engine.reset();events.panic();
                bool refresh=false;
                {
                    std::lock_guard lock(mutex);
                    if(!closing&&revision==applied){ready=false;queue.panic();note_activity.fill(0);status="CLAP processing stopped; Retry instrument to recover";refresh=true;}
                }
                if(refresh&&!obs_source_removed(source))obs_source_update_properties(source);
                continue;
            }
            for(unsigned i=0;i<frames;++i){l[i]=std::isfinite(l[i])?std::clamp(l[i],-1.f,1.f):0;r[i]=std::isfinite(r[i])?std::clamp(r[i],-1.f,1.f):0;}
            obs_source_audio audio{};audio.data[0]=reinterpret_cast<uint8_t*>(l.data());audio.data[1]=reinterpret_cast<uint8_t*>(r.data());
            audio.frames=frames;audio.speakers=SPEAKERS_STEREO;audio.format=AUDIO_FORMAT_FLOAT_PLANAR;audio.samples_per_sec=cfg.rate;audio.timestamp=timestamp;
            bool emit=false;{std::lock_guard lock(mutex);emit=is_active()&&!closing&&revision==applied;}
            if(emit)obs_source_output_audio(source,&audio);
            const auto numer=uint64_t(frames)*1000000000+remainder;timestamp+=numer/cfg.rate;remainder=numer%cfg.rate;next+=interval;
        }
    }
};
void defaults(obs_data_t* s){obs_data_set_default_int(s,"engine",bass_engine_id);obs_data_set_default_int(s,"chip_preset",0);obs_data_set_default_bool(s,"show_register_overrides",false);obs_data_set_default_bool(s,"chip_mono",false);obs_data_set_default_double(s,"gain",.3);obs_data_set_default_bool(s,"alsa_midi",false);for(const auto& spec:chip_setting_specs)obs_data_set_default_int(s,spec.key,-1);obs_data_set_default_int(s,"bass_preset",0);for(auto& f:bass_fields)obs_data_set_default_double(s,f.key,-1);}
void update(void* p,obs_data_t* s){
    Config c;c.path=obs_data_get_string(s,"soundfont");double gain=obs_data_get_double(s,"gain");c.gain=float(std::isfinite(gain)?std::clamp(gain,0.,1.):.3);
    auto selected=obs_data_get_int(s,"engine");
    c.engine=selected==impulse_engine_id?impulse_engine_id:selected==clap_engine_id?clap_engine_id:selected==bass_engine_id?bass_engine_id:unsigned(std::clamp<int64_t>(selected,0,chip_count));
    if(c.engine==clap_engine_id)c.clap_id=obs_data_get_string(s,"clap_id");
    if(c.engine==bass_engine_id){
        c.bass_preset=unsigned(std::clamp<int64_t>(obs_data_get_int(s,"bass_preset"),0,bass_presets.size()-1));
        for(auto& f:bass_fields){
            double v=obs_data_get_double(s,f.key);
            c.bass_settings.*f.member=std::isfinite(v)&&v>=0?float(std::clamp(v,double(f.min),double(f.max))):-1;
        }
    }
    c.chip_preset=unsigned(std::clamp<int64_t>(obs_data_get_int(s,"chip_preset"),0,c.engine&&c.engine<=chip_count?chip_presets(ChipKind(c.engine-1)).size()-1:0));
    c.chip_mono=c.engine>0&&c.engine<=chip_count&&obs_data_get_bool(s,"chip_mono");
    if(c.engine&&c.engine<=chip_count)for(unsigned f=0;f<unsigned(ChipSetting::Count);++f){
        auto field=ChipSetting(f);int max=chip_setting_max(ChipKind(c.engine-1),field);
        if(max>=0)c.chip_settings.set(field,int(std::clamp<int64_t>(obs_data_get_int(s,chip_setting_specs[f].key),-1,max)));
    }
    if(c.engine>0&&c.engine<=chip_count){
        auto kind=ChipKind(c.engine-1);
        if(auto* key=chip_wave_key(kind))c.chip_settings.custom_wave=decode_chip_wave(kind,obs_data_get_string(s,key),c.chip_settings.wave);
    }
    c.alsa=obs_data_get_bool(s,"alsa_midi");obs_audio_info ai{};if(obs_get_audio_info(&ai))c.rate=ai.samples_per_sec;
    static_cast<State*>(p)->update(std::move(c));
}
void status(void* p,calldata_t* d){
    auto& s=*static_cast<State*>(p);std::lock_guard lock(s.mutex);
    calldata_set_bool(d,"ready",s.ready);calldata_set_string(d,"status",s.status.c_str());calldata_set_int(d,"midi_client",s.client);calldata_set_int(d,"midi_port",s.port);
}
void notes(void* p,calldata_t* d){
    auto& s=*static_cast<State*>(p);std::array<char,257> text{};
    constexpr char hex[]="0123456789abcdef";
    {std::lock_guard lock(s.mutex);
     for(size_t i=0;i<s.note_activity.size();++i){auto v=s.ready?s.note_activity[i]:0;text[2*i]=hex[v>>4];text[2*i+1]=hex[v&15];}}
    calldata_set_string(d,"velocities",text.data());
}
void midi(void* p,calldata_t* d){
    const auto a=calldata_int(d,"status"),b=calldata_int(d,"data1"),c=calldata_int(d,"data2");
    bool ok=a>=0x80&&a<0xf0&&b>=0&&b<128&&c>=0&&c<128;
    calldata_set_bool(d,"accepted",ok&&static_cast<State*>(p)->midi({unsigned(a),unsigned(b),unsigned(c)}));
}
void discover(void*,calldata_t* d){calldata_set_string(d,"json",R"([{"id":"audition","label":"Audition instrument"},{"id":"panic","label":"All sounds off"},{"id":"retry","label":"Retry instrument"}])");}
void action(void* p,calldata_t* d){const auto* id=calldata_string(d,"id");calldata_set_bool(d,"accepted",id&&static_cast<State*>(p)->action(id));}
void* create(obs_data_t* s,obs_source_t* source){
    try{
        auto state=std::make_unique<State>(source);update(state.get(),s);
        auto* proc=obs_source_get_proc_handler(source);
        proc_handler_add(proc,"void hyperdsp_instrument_status_v1(out bool ready, out string status, out int midi_client, out int midi_port)",status,state.get());
        proc_handler_add(proc,"void hyperdsp_instrument_midi_v1(int status, int data1, int data2, out bool accepted)",midi,state.get());
        proc_handler_add(proc,"void hyperdsp_instrument_notes_v1(out string velocities)",notes,state.get());
        proc_handler_add(proc,"void mqr_source_actions_v1(out string json)",discover,state.get());
        proc_handler_add(proc,"void mqr_source_action_v1(string id, out bool accepted)",action,state.get());
        state->worker=std::thread([p=state.get()]{try{p->run();}catch(const std::exception& e){std::lock_guard lock(p->mutex);p->ready=false;p->note_activity.fill(0);p->status=e.what();}});
        return state.release();
    }catch(...){return nullptr;}
}
void destroy(void* p){delete static_cast<State*>(p);}
void activate(void* p){static_cast<State*>(p)->activate(true);}
void deactivate(void* p){static_cast<State*>(p)->activate(false);}
const char* name(void*){return "HyperDSP MIDI Instrument / Chip Lab";}
// Native OBS groups and controls inherit the active frontend theme.
// Keep existing setting keys and register values; only presentation changes.
enum class Panel:unsigned {FM,Op1,Op2,Op3,Op4,Oscillator,Envelope,Filter,Noise,Count};
struct PanelSpec{const char* key;const char* title;};
constexpr PanelSpec chip_panels[]={
    {"chip_fm_controls","FM routing"},
    {"chip_op1_controls","Operator 1"},
    {"chip_op2_controls","Operator 2"},
    {"chip_op3_controls","Operator 3"},
    {"chip_op4_controls","Operator 4"},
    {"chip_oscillator_controls","Oscillator & waveform"},
    {"chip_envelope_controls","Amplitude envelope (ADSR)"},
    {"chip_filter_controls","Filter"},
    {"chip_noise_controls","Noise & percussion"}
};
static_assert(std::size(chip_panels)==unsigned(Panel::Count));
unsigned control_group(unsigned f){
    if(f<=unsigned(ChipSetting::FmFeedback))return unsigned(Panel::FM);
    if(f>=unsigned(ChipSetting::Op1Detune))return unsigned(Panel::Op1)+(f-unsigned(ChipSetting::Op1Detune))/5;
    if(f>=unsigned(ChipSetting::Op1Multiple))return unsigned(Panel::Op1)+(f-unsigned(ChipSetting::Op1Multiple))/6;
    switch(ChipSetting(f)){
    case ChipSetting::SidAttack:case ChipSetting::SidDecay:case ChipSetting::SidSustain:case ChipSetting::SidRelease:return unsigned(Panel::Envelope);
    case ChipSetting::SidCutoff:case ChipSetting::SidResonance:case ChipSetting::SidFilter:return unsigned(Panel::Filter);
    case ChipSetting::SsgNoise:case ChipSetting::SnNoise:case ChipSetting::ConsoleNoise:case ChipSetting::GbNoiseShift:case ChipSetting::GbNoiseWidth:case ChipSetting::PokeyDistortion:case ChipSetting::TiaMode:return unsigned(Panel::Noise);
    default:return unsigned(Panel::Oscillator);
    }
}
obs_properties_t* section(obs_properties_t* p,const char* key,const char* label){
    auto* children=obs_properties_create();
    obs_properties_add_group(p,key,label,OBS_GROUP_NORMAL,children);
    return children;
}
void show_property(obs_properties_t* p,const char* key,bool visible){
    if(auto* prop=obs_properties_get(p,key))obs_property_set_visible(prop,visible);
}
const char* chip_label(unsigned f){
    if(f>=unsigned(ChipSetting::Op1Detune))return chip_setting_specs[f].label;
    if(f>=unsigned(ChipSetting::Op1Multiple)){
        constexpr const char* labels[]={"Frequency multiplier","Level (attenuation)","Attack rate","Decay rate","Sustain attenuation","Release rate"};
        return labels[(f-unsigned(ChipSetting::Op1Multiple))%6];
    }
    constexpr const char* labels[]={"Algorithm","Feedback","Waveform","Pulse width","Attack","Decay","Sustain","Release","Cutoff","Resonance","Mode","Pulse duty","Wave shape","Noise period","Noise mode","Noise divider","Noise clock shift","Noise register width","Saw accumulator rate","Polynomial / distortion","Tone attenuation","AUDC waveform mode"};
    return labels[f];
}
bool chip_choice(ChipSetting f){
    switch(f){
    case ChipSetting::FmAlgorithm:case ChipSetting::SidWave:case ChipSetting::SidFilter:case ChipSetting::Duty:case ChipSetting::Wave:case ChipSetting::SnNoise:case ChipSetting::GbNoiseWidth:return true;
    default:return false;
    }
}
std::string choice_label(ChipKind kind,ChipSetting f,int v){
    switch(f){
    case ChipSetting::FmAlgorithm:
        if(chip_opl(kind))return v?"Parallel (additive)":"Serial (FM)";
        return "Algorithm "+std::to_string(v);
    case ChipSetting::SidWave:{
        if(!v)return "Off (0)";
        std::string label;
        const char* names[]={"Triangle","Saw","Pulse","Noise"};
        for(unsigned bit=0;bit<4;++bit)if(v&(1<<bit)){if(!label.empty())label+=" + ";label+=names[bit];}
        return label;
    }
    case ChipSetting::SidFilter:{
        constexpr const char* names[]={"Bypass","Low-pass","Band-pass","Low + band","High-pass","Low + high (notch)","Band + high","Low + band + high"};
        return names[v];
    }
    case ChipSetting::Duty:
        if(kind==ChipKind::VRC6){
            constexpr const char* names[]={"6.25%","12.5%","18.75%","25%","31.25%","37.5%","43.75%","50%"};
            return names[v];
        }else{
            constexpr const char* names[]={"12.5%","25%","50%","75%"};
            return v==3&&kind==ChipKind::NES?"25% (inverted)":names[v];
        }
    case ChipSetting::Wave:{
        constexpr const char* names[]={"Square","Narrow pulse","Triangle","Ramp"};
        return names[v];
    }
    case ChipSetting::SnNoise:{
        constexpr const char* names[]={"Periodic · fast","Periodic · medium","Periodic · slow","Periodic · tone 3 clock","White · fast","White · medium","White · slow","White · tone 3 clock"};
        return names[v];
    }
    case ChipSetting::GbNoiseWidth:return v?"7-bit (short)":"15-bit (long)";
    default:return std::to_string(v);
    }
}
void update_chip_controls(obs_properties_t* props,int64_t engine,bool expanded=false){
    bool any[std::size(chip_panels)]{};
    for(unsigned f=0;f<unsigned(ChipSetting::Count);++f){
        const auto& spec=chip_setting_specs[f];
        auto field=ChipSetting(f);
        int max=engine>0&&engine<=chip_count?chip_setting_max(ChipKind(engine-1),field):-1;
        auto* prop=obs_properties_get(props,spec.key);
        if(!prop)continue;
        obs_property_set_visible(prop,max>=0&&expanded);
        if(max>=0){
            if(chip_choice(field)){
                obs_property_list_clear(prop);
                obs_property_list_add_int(prop,"Use preset",-1);
                for(int v=0;v<=max;++v)obs_property_list_add_int(prop,choice_label(ChipKind(engine-1),field,v).c_str(),v);
            }else obs_property_int_set_limits(prop,-1,max,1);
            any[control_group(f)]=true;
        }
    }
    for(unsigned i=0;i<std::size(chip_panels);++i)show_property(props,chip_panels[i].key,any[i]&&expanded);
    show_property(props,"chip_edit_hint",engine>0&&engine<=chip_count);
    show_property(props,"chip_opll_hint",expanded&&engine>0&&engine<=chip_count&&chip_opll(ChipKind(engine-1)));
}
void add_chip_controls(obs_properties_t* props){
    obs_properties_t* groups[std::size(chip_panels)];
    for(unsigned i=0;i<std::size(chip_panels);++i)groups[i]=section(props,chip_panels[i].key,chip_panels[i].title);
    // Logical oscillator/filter order instead of register-address order.
    auto add=[&](unsigned f){
        const auto& spec=chip_setting_specs[f];auto field=ChipSetting(f);
        auto* group=groups[control_group(f)];
        auto* p=chip_choice(field)?obs_properties_add_list(group,spec.key,chip_label(f),OBS_COMBO_TYPE_LIST,OBS_COMBO_FORMAT_INT):
            obs_properties_add_int_slider(group,spec.key,chip_label(f),-1,spec.max,1);
        const char* hint="-1 or Use preset = inherit the selected instrument. Other values are native register units.";
        if(field==ChipSetting::SidFilter)hint="Shared filter for all voices. Bypass leaves voices unfiltered; combination modes use the corresponding hardware mode bits.";
        else if(field==ChipSetting::SidCutoff||field==ChipSetting::SidResonance)hint="Enable the filter mode to hear this control. -1 inherits the preset.";
        else if(field==ChipSetting::SidWave)hint="Hardware waveform bits. Some combinations may be silent or lock the noise generator.";
        else if(field==ChipSetting::Wave)hint="Standard SCC voices D/E retain their fixed shared square wave.";
        else if(field==ChipSetting::TiaMode)hint="-1 = automatic preset. Raw AUDC 0–15; modes 0 and 11 can be DC/silent. Noise modes do not promise chromatic pitch.";
        else if(f>=unsigned(ChipSetting::Op1Multiple)&&f<unsigned(ChipSetting::Op1Detune)&&(f-unsigned(ChipSetting::Op1Multiple))%6==1)hint="-1 = preset. Higher attenuation means quieter; MIDI volume and velocity apply. OPLL modulator level is shared.";
        obs_property_set_long_description(p,hint);
    };
    add(unsigned(ChipSetting::SidFilter)); // filter mode before its knobs
    for(unsigned f=0;f<unsigned(ChipSetting::Count);++f)if(f!=unsigned(ChipSetting::SidFilter))add(f);
    update_chip_controls(props,0);
}
constexpr PanelSpec bass_panels[]={
    {"bass_character_controls","String character"},
    {"bass_envelope_controls","Amplitude envelope"},
    {"bass_dynamics_controls","Dynamics & drive"},
    {"bass_eq_controls","Tone EQ"}
};
void add_bass_controls(obs_properties_t* props){
    obs_properties_t* groups[std::size(bass_panels)];
    for(unsigned i=0;i<std::size(bass_panels);++i)groups[i]=section(props,bass_panels[i].key,bass_panels[i].title);
    // Tone/noise/humanization, attack/release, velocity/compression/drive, EQ.
    constexpr unsigned order[]={0,9,10,1,2,3,4,5,6,7,8};
    constexpr unsigned group[]={0,1,1,2,2,2,3,3,3,0,0};
    for(unsigned i:order){
        auto& f=bass_fields[i];
        auto* prop=obs_properties_add_float(groups[group[i]],f.key,f.label,-1,f.max,f.step);
        obs_property_set_long_description(prop,i>=6&&i<=8?"-1 = preset; 0 to 1 maps -12 to +12 dB, 0.5 is flat.":"-1 inherits the selected preset. Nonnegative edits override it.");
        obs_property_set_visible(prop,false);
    }
    show_property(props,"bass_edit_hint",false);
    for(auto& panel:bass_panels)show_property(props,panel.key,false);
}
obs_properties_t* root_properties(obs_properties_t* props){
    while(props){auto* parent=obs_properties_get_parent(props);if(!parent)break;props=parent;}return props;
}
std::string instrument_status(State* s){
    if(!s)return "Select an instrument";
    std::lock_guard lock(s->mutex);
    auto text=s->status;if(s->client>=0)text+=" | ALSA "+std::to_string(s->client)+":"+std::to_string(s->port);return text;
}
bool refresh_instrument_status(obs_properties_t* props,State* s){
    if(!s||!props)return false;
    if(auto* prop=obs_properties_get(root_properties(props),"status")){
        obs_property_set_description(prop,instrument_status(s).c_str());return true;
    }
    return false;
}
#ifdef __linux__
void populate_clap_instruments(obs_property_t* plugin,State* s){
    if(!plugin)return;
    obs_property_list_clear(plugin);
    obs_property_list_add_string(plugin,"Select a scanned instrument","");
    for(const auto& e:read_clap_catalog())if(e.inspected&&e.instrument&&(e.channels==1||e.channels==2))
        obs_property_list_add_string(plugin,e.name.c_str(),e.effect_id().c_str());
    if(!s)return;
    std::string id;{std::lock_guard lock(s->mutex);id=s->config.clap_id;}
    if(id.empty())return;
    for(size_t i=0;i<obs_property_list_item_count(plugin);++i){
        auto* value=obs_property_list_item_string(plugin,i);if(value&&id==value)return;
    }
    auto index=obs_property_list_add_string(plugin,"Missing CLAP instrument",id.c_str());
    obs_property_list_item_disable(plugin,index,true);
}
#endif
obs_properties_t* properties(void* p){
    auto* props=obs_properties_create();
    auto* instrument=section(props,"instrument_selection","Instrument");
    auto* engine=obs_properties_add_list(instrument,"engine","Engine",OBS_COMBO_TYPE_LIST,OBS_COMBO_FORMAT_INT);
    obs_property_list_add_int(engine,"Bass Finger (built-in electric bass)",bass_engine_id);
    for(unsigned i=0;i<chip_count;++i)obs_property_list_add_int(engine,chip_names[i],i+1);
    obs_property_list_add_int(engine,"Impulse exciter (resonator / percussion)",impulse_engine_id);
    obs_property_list_add_int(engine,"SoundFont (requires FluidSynth + instrument bank)",0);
#ifdef __linux__
    obs_property_list_add_int(engine,"CLAP synthesizer (requires scanned plug-in)",clap_engine_id);
    auto* plugin=obs_properties_add_list(instrument,"clap_id","CLAP instrument",OBS_COMBO_TYPE_LIST,OBS_COMBO_FORMAT_STRING);
    populate_clap_instruments(plugin,static_cast<State*>(p));
    obs_properties_add_button2(instrument,"scan_clap","Scan CLAP",[](obs_properties_t* props,obs_property_t*,void* raw){
        auto* s=static_cast<State*>(raw);
        auto msg=CatalogScan::start_clap(s?s->source:nullptr);
        if(auto* status=obs_properties_get(root_properties(props),"clap_scan_status"))obs_property_set_description(status,msg.c_str());
        return true;
    },p);
    obs_properties_add_text(instrument,"clap_scan_status",CatalogScan::status().c_str(),OBS_TEXT_INFO);
    obs_properties_add_button2(instrument,"reload_clap","Reload instruments",[](obs_properties_t* props,obs_property_t*,void* raw){
        auto* root=root_properties(props);
        auto msg=CatalogScan::status();
        populate_clap_instruments(obs_properties_get(root,"clap_id"),static_cast<State*>(raw));
        if(auto* status=obs_properties_get(root,"clap_scan_status"))obs_property_set_description(status,msg.c_str());
        return true;
    },p);
    for(auto key:{"clap_id","scan_clap","clap_scan_status","reload_clap"})show_property(props,key,false);
#endif

    auto* preset=obs_properties_add_list(instrument,"chip_preset","Preset",OBS_COMBO_TYPE_LIST,OBS_COMBO_FORMAT_INT);
    obs_property_set_long_description(preset,"Chip-specific instrument library. MIDI Program Change selects subsequent notes per channel. Manual register overrides take priority.");
    auto* bass_preset=obs_properties_add_list(instrument,"bass_preset","Preset",OBS_COMBO_TYPE_LIST,OBS_COMBO_FORMAT_INT);
    for(unsigned i=0;i<bass_presets.size();++i)obs_property_list_add_int(bass_preset,bass_presets[i].name,i);
    obs_property_set_long_description(bass_preset,"MIDI Program Change selects subsequent notes; overlapping notes use legato.");
    auto* overrides=obs_properties_add_bool(instrument,"show_register_overrides","Show advanced preset overrides");
    obs_property_set_long_description(overrides,"Presentation only. Hiding controls does not clear existing register overrides. Use Play / edit instrument for a visual editor with named Preset values.");
    obs_properties_add_text(instrument,"overrides_active","Saved register overrides remain active even when hidden.",OBS_TEXT_INFO);
    obs_properties_add_text(instrument,"chip_edit_hint","Use preset / -1 inherits the sound. Sound edits release held notes.",OBS_TEXT_INFO);
    obs_properties_add_text(instrument,"chip_opll_hint","Operator edits affect the shared user instrument only.",OBS_TEXT_INFO);
    obs_properties_add_text(instrument,"bass_edit_hint","-1 inherits the preset. Sound edits release held notes.",OBS_TEXT_INFO);
    auto* sf=section(props,"instrument_soundfont","SoundFont");
    obs_properties_add_path(sf,"soundfont","Instrument bank",OBS_PATH_FILE,"SoundFont (*.sf2 *.sf3);;All files (*.*)",nullptr);
    obs_runtime::add(sf,obs_runtime::fluid);
    auto* performance=section(props,"instrument_performance","Performance");
    auto* mono=obs_properties_add_bool(performance,"chip_mono","Monophonic (one note at a time)");
    obs_property_set_long_description(mono,"Last-note priority. Release the newest note to resume an older held note; notes retrigger the chip envelope. Includes percussion. Switching voice mode releases held notes but preserves a healthy ALSA input.");
    obs_properties_add_text(performance,"impulse_hint","MIDI note-on velocity sets an impulse, not pitch. Add lll.sound Neural Resonator as a filter. Multiple note-ons within one 10 ms render block sum.",OBS_TEXT_INFO);
    obs_properties_add_text(performance,"bass_voice_info","Monophonic · Last-note priority · Legato",OBS_TEXT_INFO);
    obs_properties_add_float_slider(performance,"gain","Synth gain",0,1,.01);
    obs_properties_add_button2(performance,"audition","Audition instrument",[](obs_properties_t*,obs_property_t*,void* p){if(p)static_cast<State*>(p)->action("audition");return false;},p);
#ifdef HYPERDSP_WITH_BUILDER
    if(p)obs_properties_add_button2(performance,"open_keyboard","Play / edit instrument",[](obs_properties_t*,obs_property_t*,void* p){
        if(p)show_instrument_keyboard(static_cast<State*>(p)->source);
        return false;
    },p);
#endif
    obs_properties_add_button2(performance,"panic","All sounds off",[](obs_properties_t*,obs_property_t*,void* p){if(p)static_cast<State*>(p)->action("panic");return false;},p);
    auto* connection=section(props,"instrument_midi","MIDI & engine status");
#ifdef HYPERDSP_WITH_ALSA_MIDI
    auto* alsa=obs_properties_add_bool(connection,"alsa_midi","Enable local ALSA MIDI input");
    obs_property_set_long_description(alsa,"Use either this port or the Aftermarket MIDI route for a controller, not both. Sound edits preserve an existing healthy subscription.");
#endif
    obs_properties_add_text(connection,"status",instrument_status(static_cast<State*>(p)).c_str(),OBS_TEXT_INFO);
    obs_properties_add_button2(connection,"retry_instrument","Retry instrument",[](obs_properties_t* props,obs_property_t*,void* raw){
        auto* s=static_cast<State*>(raw);if(!s||!s->action("retry"))return false;
        return refresh_instrument_status(props,s);
    },p);
    obs_properties_add_button2(connection,"refresh","Refresh status",[](obs_properties_t* props,obs_property_t*,void* raw){
        return refresh_instrument_status(props,static_cast<State*>(raw));
    },p);
    add_chip_controls(props);
    add_bass_controls(props);
    show_property(props,"chip_preset",false);
    show_property(props,"bass_preset",false);
    show_property(props,"chip_mono",false);
    show_property(props,"bass_voice_info",false);
    show_property(props,"impulse_hint",false);
    auto visibility=[](obs_properties_t* props,obs_property_t*,obs_data_t* settings){
        bool hasOverrides=false;
        while(auto* parent=obs_properties_get_parent(props))props=parent;
        const auto k=obs_data_get_int(settings,"engine");
        const bool bass=k==bass_engine_id,chip=k>0&&k<=chip_count,clap=k==clap_engine_id,impulse=k==impulse_engine_id;
        show_property(props,"impulse_hint",impulse);
        for(auto key:{"clap_id","scan_clap","clap_scan_status","reload_clap"})show_property(props,key,clap);
        if(bass)for(auto& f:bass_fields)hasOverrides|=obs_data_has_user_value(settings,f.key)&&obs_data_get_double(settings,f.key)>=0;
        if(chip)for(unsigned i=0;i<unsigned(ChipSetting::Count);++i){
            auto& f=chip_setting_specs[i];
            if(chip_setting_max(ChipKind(k-1),ChipSetting(i))>=0)
                hasOverrides|=obs_data_has_user_value(settings,f.key)&&obs_data_get_int(settings,f.key)>=0;
        }
        if(!obs_data_has_user_value(settings,"show_register_overrides"))
            obs_data_set_default_bool(settings,"show_register_overrides",hasOverrides);
        const bool expanded=obs_data_get_bool(settings,"show_register_overrides");
        show_property(props,"show_register_overrides",chip||bass);
        show_property(props,"overrides_active",hasOverrides&&!expanded);
        show_property(props,"bass_preset",bass);
        show_property(props,"bass_voice_info",bass);
        show_property(props,"bass_edit_hint",bass);
        for(auto& panel:bass_panels)show_property(props,panel.key,bass&&expanded);
        for(auto& f:bass_fields)show_property(props,f.key,bass&&expanded);
        show_property(props,"instrument_soundfont",!chip&&!bass&&!clap&&!impulse);
        for(auto key:{"runtime_location","runtime_download","runtime_folder","runtime_import","soundfont"})show_property(props,key,!chip&&!bass&&!clap&&!impulse);
        auto* preset=obs_properties_get(props,"chip_preset");
        obs_property_set_visible(preset,chip);
        show_property(props,"chip_mono",chip);
        obs_property_list_clear(preset);
        if(chip){
            auto bank=chip_presets(ChipKind(k-1));
            for(unsigned i=0;i<bank.size();++i)obs_property_list_add_int(preset,bank[i].name,i);
            if(obs_data_get_int(settings,"chip_preset")>=int64_t(bank.size()))obs_data_set_int(settings,"chip_preset",0);
        }
        update_chip_controls(props,k,expanded);
        if(bass){
            const auto index=std::clamp<int64_t>(obs_data_get_int(settings,"bass_preset"),0,bass_presets.size()-1);
            const auto& recipe=bass_presets[index].settings;
            for(auto& f:bass_fields){
                char value[32];std::snprintf(value,sizeof(value),"%.4g",double(recipe.*f.member));
                const auto label=std::string(f.label)+" (preset "+value+")";
                obs_property_set_description(obs_properties_get(props,f.key),label.c_str());
            }
        }
        if(chip){
            const auto kind=ChipKind(k-1);const auto bank=chip_presets(kind);
            const auto index=std::clamp<int64_t>(obs_data_get_int(settings,"chip_preset"),0,bank.size()-1);
            const auto& recipe=bank[index];
            for(unsigned i=0;i<unsigned(ChipSetting::Count);++i){
                const auto field=ChipSetting(i);const int max=chip_setting_max(kind,field);
                if(max<0)continue;
                const int value=recipe.registers.values[i];
                const std::string hint=value<0?"factory recipe":chip_choice(field)?choice_label(kind,field,std::min(value,max)):std::to_string(std::min(value,max));
                const auto label=std::string(chip_label(i))+" (preset: "+hint+")";
                obs_property_set_description(obs_properties_get(props,chip_setting_specs[i].key),label.c_str());
            }
        }
        return true;
    };
    obs_property_set_modified_callback(engine,visibility);
    obs_property_set_modified_callback(overrides,visibility);
    obs_property_set_modified_callback(preset,visibility);
    obs_property_set_modified_callback(bass_preset,visibility);
    return props;
}
}
extern "C" {
obs_source_info midi_instrument_source={
    .id="hyperdsp_midi_instrument",.type=OBS_SOURCE_TYPE_INPUT,.output_flags=OBS_SOURCE_AUDIO,
    .get_name=name,.create=create,.destroy=destroy,.get_defaults=defaults,.get_properties=properties,.update=update,.activate=activate,.deactivate=deactivate
};
}
