#include <clap/clap.h>
#include <algorithm>
#include <cstring>
#include <new>
#include <atomic>
#include <cstdlib>
#include <thread>
#include <chrono>
#include <limits>
struct Gain {
    clap_plugin_t plugin{};
    bool synth=false,mono=false,restart_once=false;
    bool held[128]{};
    const clap_host_t* host;
    double gain=1;bool fault=false;
    bool active=false, processing=false, callback_seen=false;
    clap_id timer=CLAP_INVALID_ID;bool gui_created=false;std::atomic<bool> gui_change{false};
    const clap_host_thread_check_t* thread_check=nullptr;
};
static const char* features[]={CLAP_PLUGIN_FEATURE_AUDIO_EFFECT,CLAP_PLUGIN_FEATURE_STEREO,nullptr};
static const clap_plugin_descriptor_t desc{CLAP_VERSION,"org.hyperdsp.test.gain","Fixture gain","HyperDSP","","","","1","",features};
static const char* synthFeatures[]={CLAP_PLUGIN_FEATURE_INSTRUMENT,CLAP_PLUGIN_FEATURE_STEREO,nullptr};
static const clap_plugin_descriptor_t synthDesc{CLAP_VERSION,"org.hyperdsp.test.synth","Fixture synth","HyperDSP","","","","1","",synthFeatures};
static const char* monoFeatures[]={CLAP_PLUGIN_FEATURE_INSTRUMENT,CLAP_PLUGIN_FEATURE_MONO,nullptr};
static const clap_plugin_descriptor_t monoDesc{CLAP_VERSION,"org.hyperdsp.test.mono","Fixture mono MIDI synth","HyperDSP","","","","1","",monoFeatures};
static Gain& self(const clap_plugin_t* p){return *static_cast<Gain*>(p->plugin_data);}
static const clap_plugin_audio_ports_t ports{
    [](const clap_plugin_t* p,bool input){return uint32_t(!(self(p).synth&&input));},
    [](const clap_plugin_t* plugin,uint32_t i,bool,clap_audio_port_info_t* p){
        if(i)return false;
        *p={};p->id=0;p->channel_count=self(plugin).mono?1:2;p->flags=CLAP_AUDIO_PORT_IS_MAIN;p->port_type=self(plugin).mono?CLAP_PORT_MONO:CLAP_PORT_STEREO;p->in_place_pair=CLAP_INVALID_ID;return true;
    }
};
static const clap_plugin_params_t params{
    [](const clap_plugin_t*){return uint32_t(3);},
    [](const clap_plugin_t*,uint32_t i,clap_param_info_t* p){
        if(i>2)return false;
        if(i==2){*p={};p->id=19;p->flags=32;std::strcpy(p->name,"Fault");p->min_value=0;p->max_value=1;return true;}
        if(i==1){*p={};p->id=18;p->flags=CLAP_PARAM_IS_STEPPED;std::strcpy(p->name,"Request restart");p->min_value=0;p->max_value=1;return true;}
        *p={};p->id=17;p->flags=CLAP_PARAM_IS_AUTOMATABLE;std::strcpy(p->name,"Gain");p->min_value=0;p->max_value=2;p->default_value=1;return true;
    },
    [](const clap_plugin_t* p,clap_id id,double* v){if(id!=17)return false;*v=self(p).gain;return true;},
    [](const clap_plugin_t*,clap_id,double,char*,uint32_t){return false;},
    [](const clap_plugin_t*,clap_id,const char*,double*){return false;},
    [](const clap_plugin_t* p,const clap_input_events_t* in,const clap_output_events_t*){
        auto& g=self(p);if(g.active||!g.thread_check->is_main_thread(g.host))return;
        for(uint32_t i=0;i<in->size(in);++i){
            auto* h=in->get(in,i);if(h->type==CLAP_EVENT_PARAM_VALUE&&h->size==sizeof(clap_event_param_value_t)){
                auto* e=reinterpret_cast<const clap_event_param_value_t*>(h);if(e->param_id==17)g.gain=e->value;if(e->param_id==19)g.fault=e->value==1;
            }
        }
    }
};
static std::atomic<bool> restart_sent{false};
static std::thread::id lifecycle_thread;
static std::atomic<uint32_t> callback_count{0},deinit_count{0};
extern "C" CLAP_EXPORT bool CLAP_ABI clap_fixture_lifecycle_thread(){return lifecycle_thread==std::this_thread::get_id();}
extern "C" CLAP_EXPORT uint32_t CLAP_ABI clap_fixture_callback_count(){return callback_count.load();}
extern "C" CLAP_EXPORT uint32_t CLAP_ABI clap_fixture_deinit_count(){return deinit_count.load();}
static bool init(const clap_plugin_t* p){
    if(const char* hang=std::getenv("HYPERDSP_TEST_CLAP_HANG_MS")){
        int ms=std::atoi(hang);if(ms>0)std::this_thread::sleep_for(std::chrono::milliseconds(ms));
    }
    auto& g=self(p);g.restart_once=std::getenv("HYPERDSP_TEST_CLAP_RESTART_ONCE")!=nullptr;g.thread_check=static_cast<const clap_host_thread_check_t*>(g.host->get_extension(g.host,CLAP_EXT_THREAD_CHECK));
    if(!g.thread_check||!g.thread_check->is_main_thread(g.host)||g.thread_check->is_audio_thread(g.host))return false;
    g.host->request_callback(g.host);return true;
}
static void destroy(const clap_plugin_t* p){delete &self(p);}
static bool activate(const clap_plugin_t* p,double,uint32_t lo,uint32_t hi){if(lo!=1||hi<256||!self(p).callback_seen)return false;self(p).active=true;return true;}
static void deactivate(const clap_plugin_t* p){self(p).active=false;}
static bool start(const clap_plugin_t* p){auto& g=self(p);return g.processing=g.active&&g.thread_check->is_audio_thread(g.host);}
static void stop(const clap_plugin_t* p){self(p).processing=false;}
// The mono MIDI fixture deliberately leaves voices held on reset to
// exercise explicit host note-off recovery for nonconforming plugins.
static void reset(const clap_plugin_t* p){if(!self(p).mono)std::fill_n(self(p).held,128,false);}
static clap_process_status process(const clap_plugin_t* p,const clap_process_t* data){
    auto& g=self(p);if(!g.processing||!g.thread_check->is_audio_thread(g.host)||data->audio_inputs_count!=(g.synth?0u:1u)||data->audio_outputs_count!=1)return CLAP_PROCESS_ERROR;
    if(g.gui_change.exchange(false)&&g.gain==.25)g.gain=.75;
    for(uint32_t i=0;i<data->in_events->size(data->in_events);++i){
        auto* h=data->in_events->get(data->in_events,i);
        if(g.mono&&h->space_id==CLAP_CORE_EVENT_SPACE_ID&&h->type==CLAP_EVENT_MIDI&&h->size==sizeof(clap_event_midi_t)){
            auto* e=reinterpret_cast<const clap_event_midi_t*>(h);
            if(e->data[1]<128){
                if((e->data[0]&0xf0)==0x90)g.held[e->data[1]]=e->data[2]>0;
                if((e->data[0]&0xf0)==0x80)g.held[e->data[1]]=false;
                if((e->data[0]&0xf0)==0xb0&&e->data[1]==7)g.gain=e->data[2]/127.;
            }
        }
        if(g.synth&&h->space_id==CLAP_CORE_EVENT_SPACE_ID&&h->size==sizeof(clap_event_note_t)){
            auto* e=reinterpret_cast<const clap_event_note_t*>(h);
            if(e->key>=0&&e->key<128){
                if(h->type==CLAP_EVENT_NOTE_ON)g.held[e->key]=true;
                if(h->type==CLAP_EVENT_NOTE_OFF)g.held[e->key]=false;
            }
        }
        if(h->space_id==CLAP_CORE_EVENT_SPACE_ID&&h->type==CLAP_EVENT_PARAM_VALUE&&h->size==sizeof(clap_event_param_value_t)){
            auto* e=reinterpret_cast<const clap_event_param_value_t*>(h);if(e->param_id==17){g.gain=e->value;g.host->request_callback(g.host);}if(e->param_id==19)g.fault=e->value==1;
            if(e->param_id==18&&e->value==1&&(!g.restart_once||!restart_sent.exchange(true)))g.host->request_restart(g.host);
        }
    }
    for(unsigned ch=0;ch<(g.mono?1u:2u);++ch){
        const bool constant=!g.synth&&((data->audio_inputs[0].constant_mask>>ch)&1);
        if(constant)data->audio_outputs[0].constant_mask|=uint64_t(1)<<ch;
        else data->audio_outputs[0].constant_mask&=~(uint64_t(1)<<ch);
        for(unsigned i=0;i<data->frames_count;++i){
            if(constant&&i){data->audio_outputs[0].data32[ch][i]=999.f;continue;}
            data->audio_outputs[0].data32[ch][i]=g.fault?std::numeric_limits<float>::quiet_NaN():
                g.synth?float(.05*g.gain*std::count(g.held,g.held+128,true)):float(data->audio_inputs[0].data32[ch][i]*g.gain);
        }
    }
    return CLAP_PROCESS_CONTINUE;
}
static const clap_plugin_note_ports_t notes{
    [](const clap_plugin_t*,bool input){return uint32_t(input);},
    [](const clap_plugin_t* p,uint32_t index,bool input,clap_note_port_info_t* info){
        if(index||!input)return false;*info={};info->id=0;info->supported_dialects=self(p).mono?CLAP_NOTE_DIALECT_MIDI:CLAP_NOTE_DIALECT_CLAP;info->preferred_dialect=info->supported_dialects;return true;
    }
};
static const clap_plugin_state_t state{
    [](const clap_plugin_t* p,const clap_ostream_t* stream){
        auto& g=self(p);
        if(!g.thread_check->is_main_thread(g.host)||g.thread_check->is_audio_thread(g.host))return false;
        const double value=g.gain;
        const char* data=reinterpret_cast<const char*>(&value);
        for(size_t i=0;i<sizeof(value);++i)if(stream->write(stream,data+i,1)!=1)return false;
        return true;
    },
    [](const clap_plugin_t* p,const clap_istream_t* stream){
        auto& g=self(p);double value=0;
        if(g.active||!g.thread_check->is_main_thread(g.host)||g.thread_check->is_audio_thread(g.host))return false;
        char* data=reinterpret_cast<char*>(&value);
        for(size_t i=0;i<sizeof(value);++i)if(stream->read(stream,data+i,1)!=1)return false;
        if(!(value>=0&&value<=2))return false;
        g.gain=value;return true;
    }
};
static const clap_plugin_timer_support_t guiTimer{[](const clap_plugin_t* p,clap_id id){
    auto& g=self(p);if(id==g.timer&&g.thread_check->is_main_thread(g.host))g.gui_change=true;
}};
static const clap_plugin_gui_t gui{
    .is_api_supported=[](const clap_plugin_t*,const char* api,bool floating){return api&&!std::strcmp(api,CLAP_WINDOW_API_X11)&&!floating;},
    .create=[](const clap_plugin_t* p,const char*,bool){
        auto& g=self(p);auto* timers=static_cast<const clap_host_timer_support_t*>(g.host->get_extension(g.host,CLAP_EXT_TIMER_SUPPORT));
        return g.gui_created=!g.active&&g.thread_check->is_main_thread(g.host)&&timers&&timers->register_timer(g.host,10,&g.timer);
    },
    .destroy=[](const clap_plugin_t* p){auto& g=self(p);auto* timers=static_cast<const clap_host_timer_support_t*>(g.host->get_extension(g.host,CLAP_EXT_TIMER_SUPPORT));timers->unregister_timer(g.host,g.timer);g.gui_created=false;},
    .get_size=[](const clap_plugin_t*,uint32_t* w,uint32_t* h){*w=320;*h=200;return true;},
    .set_parent=[](const clap_plugin_t* p,const clap_window_t* w){return self(p).gui_created&&w&&w->x11;},
    .show=[](const clap_plugin_t* p){return self(p).gui_created;},
    .hide=[](const clap_plugin_t* p){return self(p).gui_created;}
};
static const void* extension(const clap_plugin_t* p,const char* id){
    if(!std::strcmp(id,CLAP_EXT_GUI))return &gui;
    if(!std::strcmp(id,CLAP_EXT_TIMER_SUPPORT))return &guiTimer;
    if(!std::strcmp(id,CLAP_EXT_STATE))return &state;
    if(self(p).synth&&!std::strcmp(id,CLAP_EXT_NOTE_PORTS))return &notes;
    if(!std::strcmp(id,CLAP_EXT_AUDIO_PORTS))return &ports;
    if(!std::strcmp(id,CLAP_EXT_PARAMS))return &params;
    return nullptr;
}
static void callback(const clap_plugin_t* p){auto& g=self(p);g.callback_seen=g.thread_check->is_main_thread(g.host)&&!g.thread_check->is_audio_thread(g.host);if(g.callback_seen&&lifecycle_thread==std::this_thread::get_id())++callback_count;}
static const clap_plugin_factory_t factory{
    [](const clap_plugin_factory_t*){return uint32_t(3);},
    [](const clap_plugin_factory_t*,uint32_t i)->const clap_plugin_descriptor_t*{return i==0?&desc:i==1?&synthDesc:i==2?&monoDesc:nullptr;},
    [](const clap_plugin_factory_t*,const clap_host_t* h,const char* id)->const clap_plugin_t*{
        bool mono=!std::strcmp(id,monoDesc.id);bool synth=mono||!std::strcmp(id,synthDesc.id);if(!synth&&std::strcmp(id,desc.id))return nullptr;
        auto* g=new(std::nothrow) Gain{};if(!g)return nullptr;
        g->synth=synth;g->mono=mono;g->host=h;g->plugin={mono?&monoDesc:synth?&synthDesc:&desc,g,init,destroy,activate,deactivate,start,stop,reset,process,extension,callback};return &g->plugin;
    }
};
extern "C" CLAP_EXPORT const clap_plugin_entry_t clap_entry{CLAP_VERSION,[](const char*){lifecycle_thread=std::this_thread::get_id();return true;},[]{if(lifecycle_thread==std::this_thread::get_id())++deinit_count;},[](const char* id)->const void*{return !std::strcmp(id,CLAP_PLUGIN_FACTORY_ID)?&factory:nullptr;}};
