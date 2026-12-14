#include <obs.h>
#include <obs-module.h>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <thread>
using namespace std::chrono_literals;
struct Watch {
    std::thread::id caller=std::this_thread::get_id();
    std::atomic<unsigned> inline_count{0},total{0};
    static void signal(void* ptr,calldata_t*){
        auto& w=*static_cast<Watch*>(ptr);
        if(std::this_thread::get_id()==w.caller)++w.inline_count;
        ++w.total;
    }
};
int main(int argc,char** argv){
    if(argc!=3||!obs_startup("en-US",nullptr,nullptr))return 2;
    obs_audio_info ai{};ai.samples_per_sec=48000;ai.speakers=SPEAKERS_STEREO;
    if(!obs_reset_audio(&ai))return 3;
    obs_module_t* m=nullptr;if(obs_open_module(&m,argv[1],argv[2])!=MODULE_SUCCESS||!obs_init_module(m))return 4;
    struct Case{const char* id,*key,*value,*status;bool trusted;};
    const Case cases[]={
        {"hyperdsp_convolution_filter","ir_path","/nonexistent-hyperdsp-refresh.wav","ir_status",false},
        {"hyperdsp_csound_filter","path","/nonexistent-hyperdsp-refresh.csd","error",true},
        {"hyperdsp_faust_filter","path","/nonexistent-hyperdsp-refresh.dsp","error",true},
        {"hyperdsp_graph_filter","graph_json","invalid graph","graph_error",false}
    };
    bool all=true;
    for(const auto& c:cases){
        auto* f=obs_source_create_private(c.id,c.id,nullptr);
        if(!f){all=false;continue;}
        Watch w;auto* signals=obs_source_get_signal_handler(f);
        signal_handler_connect(signals,"update_properties",Watch::signal,&w);
        auto* s=obs_data_create();obs_data_set_string(s,c.key,c.value);
        if(c.trusted)obs_data_set_bool(s,"trusted",true);
        obs_source_update(f,s);obs_data_release(s);
        for(int i=0;i<200&&!w.total;++i)std::this_thread::sleep_for(10ms);
        auto* p=obs_source_properties(f);
        bool status=p&&obs_properties_get(p,c.status);
        if(p)obs_properties_destroy(p);
        signal_handler_disconnect(signals,"update_properties",Watch::signal,&w);
        bool pass=w.total>0&&w.inline_count==0&&status;
        std::printf("REFRESH %s inline=%u total=%u status=%d pass=%d\n",c.id,w.inline_count.load(),w.total.load(),status,pass);
        all&=pass;obs_source_release(f);
    }
    obs_wait_for_destroy_queue();obs_shutdown();return all?0:1;
}
