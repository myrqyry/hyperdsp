#include <clap/clap.h>
#include <algorithm>
#include <cstring>
#include <new>
struct Gain {
    clap_plugin_t plugin{};
    const clap_host_t* host;
    double gain=1;
    bool active=false, processing=false, callback_seen=false;
    const clap_host_thread_check_t* thread_check=nullptr;
};
static const char* features[]={CLAP_PLUGIN_FEATURE_AUDIO_EFFECT,CLAP_PLUGIN_FEATURE_STEREO,nullptr};
static const clap_plugin_descriptor_t desc{CLAP_VERSION,"org.hyperdsp.test.gain","Fixture gain","HyperDSP","","","","1","",features};
static Gain& self(const clap_plugin_t* p){return *static_cast<Gain*>(p->plugin_data);}
static const clap_plugin_audio_ports_t ports{
    [](const clap_plugin_t*,bool){return uint32_t(1);},
    [](const clap_plugin_t*,uint32_t i,bool,clap_audio_port_info_t* p){
        if(i)return false;
        *p={};p->id=0;p->channel_count=2;p->flags=CLAP_AUDIO_PORT_IS_MAIN;p->port_type=CLAP_PORT_STEREO;p->in_place_pair=CLAP_INVALID_ID;return true;
    }
};
static const clap_plugin_params_t params{
    [](const clap_plugin_t*){return uint32_t(2);},
    [](const clap_plugin_t*,uint32_t i,clap_param_info_t* p){
        if(i>1)return false;
        if(i==1){*p={};p->id=18;p->flags=CLAP_PARAM_IS_STEPPED;std::strcpy(p->name,"Request restart");p->min_value=0;p->max_value=1;return true;}
        *p={};p->id=17;p->flags=CLAP_PARAM_IS_AUTOMATABLE;std::strcpy(p->name,"Gain");p->min_value=0;p->max_value=2;p->default_value=1;return true;
    },
    [](const clap_plugin_t* p,clap_id id,double* v){if(id!=17)return false;*v=self(p).gain;return true;},
    [](const clap_plugin_t*,clap_id,double,char*,uint32_t){return false;},
    [](const clap_plugin_t*,clap_id,const char*,double*){return false;},
    [](const clap_plugin_t*,const clap_input_events_t*,const clap_output_events_t*){}
};
static bool init(const clap_plugin_t* p){
    auto& g=self(p);g.thread_check=static_cast<const clap_host_thread_check_t*>(g.host->get_extension(g.host,CLAP_EXT_THREAD_CHECK));
    if(!g.thread_check||!g.thread_check->is_main_thread(g.host)||g.thread_check->is_audio_thread(g.host))return false;
    g.host->request_callback(g.host);return true;
}
static void destroy(const clap_plugin_t* p){delete &self(p);}
static bool activate(const clap_plugin_t* p,double,uint32_t lo,uint32_t hi){if(lo!=1||hi<256||!self(p).callback_seen)return false;self(p).active=true;return true;}
static void deactivate(const clap_plugin_t* p){self(p).active=false;}
static bool start(const clap_plugin_t* p){auto& g=self(p);return g.processing=g.active&&g.thread_check->is_audio_thread(g.host);}
static void stop(const clap_plugin_t* p){self(p).processing=false;}
static void reset(const clap_plugin_t*){}
static clap_process_status process(const clap_plugin_t* p,const clap_process_t* data){
    auto& g=self(p);if(!g.processing||!g.thread_check->is_audio_thread(g.host)||data->audio_inputs_count!=1||data->audio_outputs_count!=1)return CLAP_PROCESS_ERROR;
    for(uint32_t i=0;i<data->in_events->size(data->in_events);++i){
        auto* h=data->in_events->get(data->in_events,i);
        if(h->space_id==CLAP_CORE_EVENT_SPACE_ID&&h->type==CLAP_EVENT_PARAM_VALUE&&h->size==sizeof(clap_event_param_value_t)){
            auto* e=reinterpret_cast<const clap_event_param_value_t*>(h);if(e->param_id==17)g.gain=e->value;
            if(e->param_id==18&&e->value==1)g.host->request_restart(g.host);
        }
    }
    for(unsigned ch=0;ch<2;++ch)for(unsigned i=0;i<data->frames_count;++i)data->audio_outputs[0].data32[ch][i]=float(data->audio_inputs[0].data32[ch][i]*g.gain);
    return CLAP_PROCESS_CONTINUE;
}
static const void* extension(const clap_plugin_t*,const char* id){
    if(!std::strcmp(id,CLAP_EXT_AUDIO_PORTS))return &ports;
    if(!std::strcmp(id,CLAP_EXT_PARAMS))return &params;
    return nullptr;
}
static void callback(const clap_plugin_t* p){auto& g=self(p);g.callback_seen=g.thread_check->is_main_thread(g.host)&&!g.thread_check->is_audio_thread(g.host);}
static const clap_plugin_factory_t factory{
    [](const clap_plugin_factory_t*){return uint32_t(1);},
    [](const clap_plugin_factory_t*,uint32_t i)->const clap_plugin_descriptor_t*{return i?nullptr:&desc;},
    [](const clap_plugin_factory_t*,const clap_host_t* h,const char* id)->const clap_plugin_t*{
        if(std::strcmp(id,desc.id))return nullptr;
        auto* g=new(std::nothrow) Gain{};if(!g)return nullptr;
        g->host=h;g->plugin={&desc,g,init,destroy,activate,deactivate,start,stop,reset,process,extension,callback};return &g->plugin;
    }
};
extern "C" CLAP_EXPORT const clap_plugin_entry_t clap_entry{CLAP_VERSION,[](const char*){return true;},[]{},[](const char* id)->const void*{return !std::strcmp(id,CLAP_PLUGIN_FACTORY_ID)?&factory:nullptr;}};
