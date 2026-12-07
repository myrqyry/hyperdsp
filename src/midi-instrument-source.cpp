#include <obs-module.h>
#include "framework/obs/runtime_properties.hpp"
#include <util/platform.h>
#include <callback/calldata.h>
#include "framework/dsp/fluidsynth_instrument.hpp"
#include "framework/dsp/chip_instrument.hpp"
#include "framework/dsp/bass_instrument.hpp"
#ifdef HYPERDSP_WITH_ALSA_MIDI
#include <alsa/asoundlib.h>
#endif
#include <atomic>
#include <condition_variable>
#include <chrono>
#include <mutex>
#include <thread>
#include <string_view>
namespace {
using namespace hyperdsp;
using Clock=std::chrono::steady_clock;
struct Config{
    std::string path;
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
    bool closing=false,ready=false,audition=false;
    int client=-1,port=-1;
    std::string status="Select a SoundFont";
    MidiQueue queue;
    std::thread worker;
    explicit State(obs_source_t* s):source(s){}
    ~State(){{std::lock_guard lock(mutex);closing=true;cv.notify_all();}if(worker.joinable())worker.join();}
    void update(Config c){
        std::lock_guard lock(mutex);
        if(revision&&config==c)return;
        config=std::move(c);++revision;queue.panic();audition=false;ready=false;client=port=-1;
        status=config.engine==bass_engine_id?"Preparing Bass Finger":config.engine?"Preparing chip":config.path.empty()?"Select a SoundFont":"Loading SoundFont";cv.notify_all();
    }
    bool is_active() const {return obs_source_active(source)&&obs_source_enabled(source)&&!obs_source_removed(source);}
    void activate(bool on){
        std::lock_guard lock(mutex);if(!on){queue.panic();audition=false;}cv.notify_all();
    }
    bool midi(MidiMessage message){
        std::lock_guard lock(mutex);
        return ready&&is_active()&&!closing&&queue.push(message);
    }
    bool action(std::string_view id){
        std::lock_guard lock(mutex);
        if(id=="panic"){queue.panic();audition=false;return true;}
        if(id!="audition"||!ready||!is_active()||closing)return false;
        audition=true;return true;
    }
    void run(){
        uint64_t applied=0;
        std::unique_ptr<Instrument> engine;
        std::unique_ptr<MidiPort> input;
        MidiQueue events;
        Config cfg;
        unsigned audition_remaining=0;
        bool was_active=false;
        std::array<float,960> l{},r{};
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
                        if(was_active&&engine){engine->panic();queue.panic();audition=false;}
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
                engine.reset();audition_remaining=0;was_active=false;
                // Keep a successfully opened ALSA endpoint across sound
                // edits: replacing the synth must not drop subscriptions.
                if(!change.alsa)input.reset();
                if(input){MidiQueue ignored;input->drain(ignored);}
                std::string result="Select a SoundFont";
                try{
                    if(change.engine==bass_engine_id){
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
                std::lock_guard lock(mutex);
                if(revision==generation){ready=bool(engine);status=std::move(result);client=input?input->client():-1;port=input?input->port():-1;}
                continue;
            }
            if(!engine||!playing)continue;
            const unsigned frames=cfg.rate/100;
            const auto interval=std::chrono::nanoseconds(uint64_t(frames)*1000000000/cfg.rate);
            if(!was_active||Clock::now()>next+interval*2){
                next=Clock::now();timestamp=os_gettime_ns();remainder=0;
                if(was_active){events.panic();audition_remaining=0;}
            }
            was_active=true;
            if(input)input->drain(events);
            if(events.take_panic()){engine->panic();audition_remaining=0;}
            MidiMessage event;while(events.pop(event))engine->midi(event);
            if(start_note){engine->midi({0x80,60,0});engine->midi({0x90,60,100});audition_remaining=40;}
            if(audition_remaining&&!--audition_remaining)engine->midi({0x80,60,0});
            if(!engine->render(l.data(),r.data(),frames)){l.fill(0);r.fill(0);}
            for(unsigned i=0;i<frames;++i){l[i]=std::isfinite(l[i])?std::clamp(l[i],-1.f,1.f):0;r[i]=std::isfinite(r[i])?std::clamp(r[i],-1.f,1.f):0;}
            obs_source_audio audio{};audio.data[0]=reinterpret_cast<uint8_t*>(l.data());audio.data[1]=reinterpret_cast<uint8_t*>(r.data());
            audio.frames=frames;audio.speakers=SPEAKERS_STEREO;audio.format=AUDIO_FORMAT_FLOAT_PLANAR;audio.samples_per_sec=cfg.rate;audio.timestamp=timestamp;
            bool emit=false;{std::lock_guard lock(mutex);emit=is_active()&&!closing&&revision==applied;}
            if(emit)obs_source_output_audio(source,&audio);
            const auto numer=uint64_t(frames)*1000000000+remainder;timestamp+=numer/cfg.rate;remainder=numer%cfg.rate;next+=interval;
        }
    }
};
void defaults(obs_data_t* s){obs_data_set_default_int(s,"engine",0);obs_data_set_default_int(s,"chip_preset",0);obs_data_set_default_bool(s,"chip_mono",false);obs_data_set_default_double(s,"gain",.3);obs_data_set_default_bool(s,"alsa_midi",false);for(const auto& spec:chip_setting_specs)obs_data_set_default_int(s,spec.key,-1);obs_data_set_default_int(s,"bass_preset",0);for(auto& f:bass_fields)obs_data_set_default_double(s,f.key,-1);}
void update(void* p,obs_data_t* s){
    Config c;c.path=obs_data_get_string(s,"soundfont");double gain=obs_data_get_double(s,"gain");c.gain=float(std::isfinite(gain)?std::clamp(gain,0.,1.):.3);
    auto selected=obs_data_get_int(s,"engine");
    c.engine=selected==bass_engine_id?bass_engine_id:unsigned(std::clamp<int64_t>(selected,0,chip_count));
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
    c.alsa=obs_data_get_bool(s,"alsa_midi");obs_audio_info ai{};if(obs_get_audio_info(&ai))c.rate=ai.samples_per_sec;
    static_cast<State*>(p)->update(std::move(c));
}
void status(void* p,calldata_t* d){
    auto& s=*static_cast<State*>(p);std::lock_guard lock(s.mutex);
    calldata_set_bool(d,"ready",s.ready);calldata_set_string(d,"status",s.status.c_str());calldata_set_int(d,"midi_client",s.client);calldata_set_int(d,"midi_port",s.port);
}
void midi(void* p,calldata_t* d){
    const auto a=calldata_int(d,"status"),b=calldata_int(d,"data1"),c=calldata_int(d,"data2");
    bool ok=a>=0x80&&a<0xf0&&b>=0&&b<128&&c>=0&&c<128;
    calldata_set_bool(d,"accepted",ok&&static_cast<State*>(p)->midi({unsigned(a),unsigned(b),unsigned(c)}));
}
void discover(void*,calldata_t* d){calldata_set_string(d,"json",R"([{"id":"audition","label":"Audition instrument"},{"id":"panic","label":"All sounds off"}])");}
void action(void* p,calldata_t* d){const auto* id=calldata_string(d,"id");calldata_set_bool(d,"accepted",id&&static_cast<State*>(p)->action(id));}
void* create(obs_data_t* s,obs_source_t* source){
    try{
        auto state=std::make_unique<State>(source);update(state.get(),s);
        auto* proc=obs_source_get_proc_handler(source);
        proc_handler_add(proc,"void hyperdsp_instrument_status_v1(out bool ready, out string status, out int midi_client, out int midi_port)",status,state.get());
        proc_handler_add(proc,"void hyperdsp_instrument_midi_v1(int status, int data1, int data2, out bool accepted)",midi,state.get());
        proc_handler_add(proc,"void mqr_source_actions_v1(out string json)",discover,state.get());
        proc_handler_add(proc,"void mqr_source_action_v1(string id, out bool accepted)",action,state.get());
        state->worker=std::thread([p=state.get()]{try{p->run();}catch(const std::exception& e){std::lock_guard lock(p->mutex);p->ready=false;p->status=e.what();}});
        return state.release();
    }catch(...){return nullptr;}
}
void destroy(void* p){delete static_cast<State*>(p);}
void activate(void* p){static_cast<State*>(p)->activate(true);}
void deactivate(void* p){static_cast<State*>(p)->activate(false);}
const char* name(void*){return "HyperDSP MIDI Instrument / Chip Lab";}
constexpr const char* control_groups[]={"chip_fm_controls","chip_op1_controls","chip_op2_controls","chip_op3_controls","chip_op4_controls","chip_hardware_controls"};
unsigned control_group(unsigned f){
    if(f<=unsigned(ChipSetting::FmFeedback))return 0;
    if(f>=unsigned(ChipSetting::Op1Multiple))return 1+(f-unsigned(ChipSetting::Op1Multiple))/6;
    return 5;
}
void update_chip_controls(obs_properties_t* props,int64_t engine){
    bool any[6]{};
    for(unsigned f=0;f<unsigned(ChipSetting::Count);++f){
        const auto& spec=chip_setting_specs[f];
        int max=engine>0&&engine<=chip_count?chip_setting_max(ChipKind(engine-1),ChipSetting(f)):-1;
        auto* prop=obs_properties_get(props,spec.key);
        if(!prop)continue;
        obs_property_set_visible(prop,max>=0);
        if(max>=0){obs_property_int_set_limits(prop,-1,max,1);any[control_group(f)]=true;}
    }
    for(unsigned i=0;i<6;++i)if(auto* group=obs_properties_get(props,control_groups[i]))obs_property_set_visible(group,any[i]);
}
void add_chip_controls(obs_properties_t* props){
    constexpr const char* labels[]={"FM routing","Operator slot 1","Operator slot 2","Operator slot 3","Operator slot 4","Chip hardware"};
    obs_properties_t* groups[6];
    for(unsigned i=0;i<6;++i){
        groups[i]=obs_properties_create();
        auto* p=obs_properties_add_group(props,control_groups[i],labels[i],OBS_GROUP_NORMAL,groups[i]);
        if(i<5)obs_property_set_long_description(p,"Hardware register overrides. OPLL edits affect the shared user patch only; factory instruments are unchanged.");
    }
    for(unsigned f=0;f<unsigned(ChipSetting::Count);++f){
        const auto& spec=chip_setting_specs[f];
        auto* p=obs_properties_add_int_slider(groups[control_group(f)],spec.key,spec.label,-1,spec.max,1);
        const char* hint="−1 = inherit the selected preset. Other values are native register units. Changes reload the synth and release held notes.";
        if(f==unsigned(ChipSetting::SidFilter))hint="−1 / 0 = bypass. 1 low-pass, 2 band-pass, 4 high-pass; add modes to combine. All voices share this hardware filter.";
        else if(f==unsigned(ChipSetting::SidCutoff)||f==unsigned(ChipSetting::SidResonance))hint="−1 = default. Enable SID filter mode to route voices through the shared analog filter model.";
        else if(f==unsigned(ChipSetting::SidWave))hint="−1 = preset; bitmask 1 triangle, 2 saw, 4 pulse, 8 noise. Some combinations can be silent or lock the noise generator, as on hardware.";
        else if(f==unsigned(ChipSetting::Wave))hint="−1 = preset. 0 square, 1 narrow pulse, 2 triangle, 3 ramp. Standard SCC voices D/E retain their fixed shared square wave.";
        else if(f==unsigned(ChipSetting::Duty))hint="−1 = preset. Native duty register, not percentage; NES/GB pulse voices 0–3, VRC6 0–7.";
        else if(f==unsigned(ChipSetting::TiaMode))hint="−1 = automatic preset. Raw AUDC 0–15; modes 0 and 11 can be DC/silent. Noise modes do not promise chromatic pitch.";
        else if(f>=unsigned(ChipSetting::Op1Multiple)&&(f-unsigned(ChipSetting::Op1Multiple))%6==1)hint="−1 = preset. Base hardware attenuation (higher is quieter), with MIDI volume/velocity attenuation added on FM chips. OPLL uses a shared modulator level.";
        obs_property_set_long_description(p,hint);
    }
    update_chip_controls(props,0);
}
obs_properties_t* properties(void* p){
    auto* props=obs_properties_create();
    auto* engine=obs_properties_add_list(props,"engine","Synthesis engine",OBS_COMBO_TYPE_LIST,OBS_COMBO_FORMAT_INT);
    obs_property_list_add_int(engine,"SoundFont (FluidSynth)",0);
    for(unsigned i=0;i<chip_count;++i)obs_property_list_add_int(engine,chip_names[i],i+1);
    obs_property_list_add_int(engine,"Bass Finger (procedural electric bass)",bass_engine_id);
    obs_runtime::add(props,obs_runtime::fluid);
    obs_properties_add_path(props,"soundfont","Local SoundFont",OBS_PATH_FILE,"SoundFont (*.sf2 *.sf3);;All files (*.*)",nullptr);
    auto* preset=obs_properties_add_list(props,"chip_preset","Chip instrument preset",OBS_COMBO_TYPE_LIST,OBS_COMBO_FORMAT_INT);
    const char* labels[]={"Sine","FM Bass","FM Bell","FM Lead"};
    for(unsigned i=0;i<4;++i)obs_property_list_add_int(preset,labels[i],i);
    obs_property_set_long_description(preset,"MIDI program changes select the chip-specific instrument library.");
    auto* mono=obs_properties_add_bool(props,"chip_mono","Monophonic (one note at a time)");
    obs_property_set_long_description(mono,"Last-note priority. Release the newest note to resume an older held note; notes retrigger the chip envelope. Includes percussion. Switching voice mode releases held notes but preserves a healthy ALSA input.");
    obs_property_set_visible(mono,false);
    obs_property_set_modified_callback(engine,[](obs_properties_t* props,obs_property_t*,obs_data_t* settings){
        const auto k=obs_data_get_int(settings,"engine");
        const bool bass=k==bass_engine_id,chip=k>0&&k<=chip_count;
        for(auto key:{"bass_preset","bass_controls"})if(auto* prop=obs_properties_get(props,key))obs_property_set_visible(prop,bass);
        for(auto& f:bass_fields)if(auto* prop=obs_properties_get(props,f.key))obs_property_set_visible(prop,bass);
        for(auto key:{"runtime_location","runtime_download","runtime_folder","runtime_import","soundfont"})
            if(auto* prop=obs_properties_get(props,key))obs_property_set_visible(prop,!chip&&!bass);
        auto* preset=obs_properties_get(props,"chip_preset");
        obs_property_set_visible(preset,chip);
        obs_property_set_visible(obs_properties_get(props,"chip_mono"),chip);
        obs_property_list_clear(preset);
        if(chip){
            auto bank=chip_presets(ChipKind(k-1));
            for(unsigned i=0;i<bank.size();++i)obs_property_list_add_int(preset,bank[i].name,i);
            if(obs_data_get_int(settings,"chip_preset")>=int64_t(bank.size()))obs_data_set_int(settings,"chip_preset",0);
        }
        obs_property_set_long_description(preset,"Hardware-specific instrument library. MIDI Program Change selects a program per channel (modulo bank size). Manual register overrides take priority. OPLL factory instruments cannot be edited through the shared user patch.");
        update_chip_controls(props,k);
        return true;
    });
    add_chip_controls(props);
    auto* bass_preset=obs_properties_add_list(props,"bass_preset","Bass instrument preset",OBS_COMBO_TYPE_LIST,OBS_COMBO_FORMAT_INT);
    for(unsigned i=0;i<bass_presets.size();++i)obs_property_list_add_int(bass_preset,bass_presets[i].name,i);
    obs_property_set_long_description(bass_preset,"Monophonic, last-note priority. MIDI Program Change selects subsequent notes; overlapping notes use legato.");
    auto* bass_group=obs_properties_create();
    obs_property_set_visible(obs_properties_add_group(props,"bass_controls","Bass voice",OBS_GROUP_NORMAL,bass_group),false);
    for(auto& f:bass_fields){
        // Use a number field rather than a slider spanning the inherit
        // sentinel and the much larger millisecond range.
        auto* prop=obs_properties_add_float(bass_group,f.key,f.label,-1,f.max,f.step);
        obs_property_set_long_description(prop,"-1 inherits the preset. Nonnegative edits override the preset; changes release held notes but preserve a healthy MIDI port.");
        obs_property_set_visible(prop,false);
    }
    obs_property_set_visible(bass_preset,false);
    obs_properties_add_float_slider(props,"gain","Synth gain",0,1,.01);
#ifdef HYPERDSP_WITH_ALSA_MIDI
    obs_properties_add_bool(props,"alsa_midi","Enable local ALSA MIDI input");
#endif
    if(p){
        auto& s=*static_cast<State*>(p);std::lock_guard lock(s.mutex);
        std::string status=s.status;if(s.client>=0)status+=" | ALSA "+std::to_string(s.client)+":"+std::to_string(s.port);
        obs_properties_add_text(props,"status",status.c_str(),OBS_TEXT_INFO);
    }
    obs_properties_add_button2(props,"audition","Audition",[](obs_properties_t*,obs_property_t*,void* p){if(p)static_cast<State*>(p)->action("audition");return false;},p);
    obs_properties_add_button2(props,"panic","All sounds off",[](obs_properties_t*,obs_property_t*,void* p){if(p)static_cast<State*>(p)->action("panic");return false;},p);
    obs_properties_add_button2(props,"refresh","Refresh status",[](obs_properties_t*,obs_property_t*,void*){return true;},p);
    return props;
}
}
extern "C" {
obs_source_info midi_instrument_source={
    .id="hyperdsp_midi_instrument",.type=OBS_SOURCE_TYPE_INPUT,.output_flags=OBS_SOURCE_AUDIO,
    .get_name=name,.create=create,.destroy=destroy,.get_defaults=defaults,.get_properties=properties,.update=update,.activate=activate,.deactivate=deactivate
};
}
