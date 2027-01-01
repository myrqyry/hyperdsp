#include <obs.h>
#include "../src/framework/dsp/lv2_state.hpp"
#include "../src/framework/dsp/clap_state.hpp"
#include <obs-module.h>
#include <util/platform.h>
#include <array>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <string>
#include <thread>
#include <cstdlib>

struct Stats {
    std::atomic<unsigned> frames{0};
    std::atomic<double> left{0},right{0};
};
static void capture(void* opaque,obs_source_t*,const audio_data* data,bool){
    auto& s=*static_cast<Stats*>(opaque);
    auto* l=reinterpret_cast<const float*>(data->data[0]);
    auto* r=reinterpret_cast<const float*>(data->data[1]);
    if(!l||!r)return;
    double a=0,b=0;
    for(unsigned i=0;i<data->frames;++i){a+=l[i]*l[i];b+=r[i]*r[i];}
    s.left.fetch_add(a);s.right.fetch_add(b);s.frames.fetch_add(data->frames);
}
static const char* name(void*){return "LV2 test tone";}
static void* create(obs_data_t*,obs_source_t*){return reinterpret_cast<void*>(1);}
static void destroy(void*){}
static obs_source_info generator={
    .id="hyperdsp_lv2_test_tone",.type=OBS_SOURCE_TYPE_INPUT,.output_flags=OBS_SOURCE_AUDIO,
    .get_name=name,.create=create,.destroy=destroy
};
static void stream(obs_source_t* source,unsigned rounds,bool dc=false){
    std::array<float,480> left{},right{};
    auto start=std::chrono::steady_clock::now();
    const auto ns=os_gettime_ns();
    for(unsigned k=0;k<rounds;++k){
        for(unsigned i=0;i<left.size();++i){left[i]=dc?.4f:.4f*std::sin((k*480+i)*6.283185307179586*1000/48000);right[i]=left[i]*.4f;}
        obs_source_audio a{};
        a.data[0]=reinterpret_cast<uint8_t*>(left.data());a.data[1]=reinterpret_cast<uint8_t*>(right.data());
        a.frames=480;a.speakers=SPEAKERS_STEREO;a.format=AUDIO_FORMAT_FLOAT_PLANAR;a.samples_per_sec=48000;
        a.timestamp=ns+uint64_t(k)*10000000;
        obs_source_output_audio(source,&a);
        std::this_thread::sleep_until(start+std::chrono::milliseconds(10*(k+1)));
    }
}
static std::string graph(const std::string& id,double value,const char* param="gain",const char* state=nullptr){
    auto* root=obs_data_create();auto* nodes=obs_data_array_create();auto* node=obs_data_create();
    auto* params=obs_data_create();auto* edges=obs_data_array_create();auto* edge=obs_data_create();
    obs_data_set_int(root,"schema",1);obs_data_set_int(root,"output",0);
    obs_data_set_string(node,"effect",id.c_str());if(state)obs_data_set_string(node,"lv2_state",state);obs_data_set_double(params,param,value);obs_data_set_obj(node,"params",params);
    obs_data_set_int(edge,"source",-1);obs_data_set_double(edge,"weight",1);obs_data_array_push_back(edges,edge);
    obs_data_set_array(node,"inputs",edges);obs_data_array_push_back(nodes,node);obs_data_set_array(root,"nodes",nodes);
    std::string out=obs_data_get_json(root);
    obs_data_release(edge);obs_data_array_release(edges);obs_data_release(params);obs_data_release(node);
    obs_data_array_release(nodes);obs_data_release(root);return out;
}
int main(int argc,char** argv){
    if((argc!=4&&argc!=7)||!obs_startup("en-US",nullptr,nullptr))return 2;
    obs_audio_info ai{};ai.samples_per_sec=48000;ai.speakers=SPEAKERS_STEREO;
    if(!obs_reset_audio(&ai))return 3;
    obs_module_t* module=nullptr;
    if(obs_open_module(&module,argv[1],argv[2])!=MODULE_SUCCESS||!obs_init_module(module))return 4;
    obs_register_source(&generator);
    auto* source=obs_source_create(generator.id,"LV2 tone",nullptr,nullptr);
    auto* settings=obs_data_create();
    const bool fixture=argc==4;
    std::string id=std::string("lv2:")+argv[3]+"\t"+(fixture?"urn:hyperdsp:lv2:gain":argv[4]);
    const char* parameter=fixture?"gain":argv[5];
    const double first=fixture?.5:std::stod(argv[6]);
    obs_data_set_string(settings,"graph_json",graph(id,first,parameter).c_str());
    auto* filter=obs_source_create("hyperdsp_graph_filter","LV2 graph",settings,nullptr);
    if(!source||!filter)return 5;
    obs_source_filter_add(source,filter);obs_set_output_source(1,source);
    obs_source_set_audio_mixers(source,1);obs_source_inc_active(source);obs_source_set_audio_active(source,true);
    auto measure=[&]{
        stream(source,20);Stats stats;obs_source_add_audio_capture_callback(source,capture,&stats);
        stream(source,30);obs_source_remove_audio_capture_callback(source,capture,&stats);
        return std::array<double,2>{std::sqrt(stats.left.load()/std::max(1u,stats.frames.load())),std::sqrt(stats.right.load()/std::max(1u,stats.frames.load()))};
    };
    auto half=measure();
    if(!fixture){
        bool ok=std::abs(half[0]-.141757)<.003&&std::abs(half[1]/half[0]-.4)<.01;
        std::printf("LV2_THIRD_PARTY_OBS half=%g right=%g pass=%d\n",half[0],half[1],ok);
        obs_source_dec_active(source);obs_set_output_source(1,nullptr);obs_source_filter_remove(source,filter);
        obs_source_release(filter);obs_source_release(source);obs_data_release(settings);obs_shutdown();
        return ok?0:1;
    }
    obs_data_set_string(settings,"graph_json",graph(id,1.5).c_str());obs_source_update(filter,settings);
    auto gain=measure();
    obs_data_set_string(settings,"graph_json",graph(id,9).c_str());obs_source_update(filter,settings);
    auto retained=measure();
    bool ok=std::abs(half[0]-.141421)<.003&&std::abs(gain[0]-.424264)<.003&&std::abs(retained[0]-gain[0])<.003&&
        std::abs(half[1]/half[0]-.4)<.01;
    obs_data_set_string(settings,"graph_json",graph(id,1,"fault").c_str());obs_source_update(filter,settings);
    auto stopped=measure();
    calldata_t data{};calldata_init(&data);
    bool reported=proc_handler_call(obs_source_get_proc_handler(filter),"hyperdsp_graph_status_v1",&data)&&
        std::string(calldata_string(&data,"last_error")).find("processing stopped")==std::string::npos;
    calldata_free(&data);
    obs_data_set_string(settings,"graph_json",graph(id,.5).c_str());obs_source_update(filter,settings);
    auto recovered=measure();
    ok=ok&&stopped[0]<.0001&&reported&&std::abs(recovered[0]-.141421)<.003;

    auto status=[&](const std::string& expected,const char* reason){
        calldata_t d{};calldata_init(&d);
        bool yes=proc_handler_call(obs_source_get_proc_handler(filter),"hyperdsp_graph_status_v1",&d)&&
            !calldata_bool(&d,"latency_known")&&expected==calldata_string(&d,"accepted_graph")&&
            std::string(calldata_string(&d,"last_error")).find(reason)!=std::string::npos;
        calldata_free(&d);return yes;
    };
    auto accepted=graph(id,.5);
    // Neither a URI missing from the local catalog nor a fixed latency
    // budget is permitted to replace the last accepted graph.
    auto unapproved=graph(std::string("lv2:")+argv[3]+"\turn:hyperdsp:lv2:unsupported",1);
    obs_data_set_string(settings,"graph_json",unapproved.c_str());obs_source_update(filter,settings);
    auto unauthorized=measure();
    ok=ok&&status(accepted,"local qualified catalog")&&std::abs(unauthorized[0]-recovered[0])<.003;
    obs_data_set_int(settings,"graph_latency_samples",256);
    obs_data_set_string(settings,"graph_json",graph(id,1).c_str());obs_source_update(filter,settings);
    auto budget=measure();
    ok=ok&&status(accepted,"Fixed latency budget")&&std::abs(budget[0]-recovered[0])<.003;
    obs_data_set_int(settings,"graph_latency_samples",0);
    obs_data_set_string(settings,"graph_json",graph(id,1).c_str());obs_source_update(filter,settings);
    auto restored=measure();
    ok=ok&&std::abs(restored[0]-.282843)<.003;
    hyperdsp::lv2_state::Property property;
    property.key="urn:fixture:hidden";property.type=std::string(hyperdsp::lv2_state::atom)+"Float";property.size=4;
    float hidden=.5f;std::memcpy(property.bytes.data(),&hidden,4);
    auto encoded=hyperdsp::encode_clap_state(hyperdsp::lv2_state::encode("urn:hyperdsp:lv2:gain",{property}));
    obs_data_set_string(settings,"graph_json",graph(id,.5,"gain",encoded.c_str()).c_str());obs_source_update(filter,settings);
    auto restoredState=measure();
    obs_data_set_string(settings,"graph_json",graph(id,1,"gain","00").c_str());obs_source_update(filter,settings);
    auto badState=measure();
    obs_data_set_string(settings,"graph_json",graph(id,.5).c_str());obs_source_update(filter,settings);
    auto cleared=measure();
    ok=ok&&std::abs(restoredState[0]-.0707107)<.003&&std::abs(badState[0]-restoredState[0])<.003&&std::abs(cleared[0]-.141421)<.003;
    std::printf("LV2_STATE_OBS restored=%g retained=%g cleared=%g pass=%d\n",restoredState[0],badState[0],cleared[0],ok);
    const std::string delayId=std::string("lv2:")+argv[3]+"\turn:hyperdsp:lv2:delay";
    auto checkLatency=[&](int expected,const char* reason){
        calldata_t d{};calldata_init(&d);
        bool yes=proc_handler_call(obs_source_get_proc_handler(filter),"hyperdsp_graph_status_v1",&d)&&
            calldata_bool(&d,"latency_known")&&calldata_int(&d,"latency_samples")==expected&&
            std::string(calldata_string(&d,"last_error")).find(reason)!=std::string::npos;
        calldata_free(&d);return yes;
    };
    obs_data_set_int(settings,"graph_latency_samples",256);
    obs_data_set_string(settings,"graph_json",graph(delayId,23,"delay").c_str());obs_source_update(filter,settings);
    auto delayed=measure();
    ok=ok&&checkLatency(256,"")&&std::abs(delayed[0]-.282843)<.003;
    obs_data_set_int(settings,"graph_latency_samples",0);
    obs_data_set_string(settings,"graph_json",graph(delayId,1,"drift").c_str());obs_source_update(filter,settings);
    auto drift=measure();
    ok=ok&&std::abs(drift[0]-.282843)<.003&&checkLatency(17,"changed latency"); // degraded, not silenced
    obs_data_set_string(settings,"graph_json",graph(delayId,23,"delay").c_str());obs_source_update(filter,settings);
    auto recoveredDelay=measure();
    ok=ok&&checkLatency(23,"")&&std::abs(recoveredDelay[0]-.282843)<.003;
    // Real macro edits use the live LV2 instance instead of replacing it.
    auto macro=graph(id,.5);
    macro.pop_back();
    macro+=R"(,"controls":[{"id":"level","name":"Level","default":0.5,"bindings":[{"node":0,"parameter":"gain","low":0,"high":1}]}]})";
    obs_data_set_string(settings,"graph_json",macro.c_str());
    obs_data_set_double(settings,"graph_control_level",.5);
    obs_data_set_int(settings,"graph_transition_ms",0);
    obs_source_update(filter,settings);stream(source,30,true);
    struct RampCapture {
        std::array<float,4800> l{},r{};unsigned count=0;
        static void receive(void* ptr,obs_source_t*,const audio_data* data,bool){
            auto& c=*static_cast<RampCapture*>(ptr);auto* l=reinterpret_cast<const float*>(data->data[0]);auto* r=reinterpret_cast<const float*>(data->data[1]);
            if(l&&r)for(unsigned i=0;i<data->frames&&c.count<c.l.size();++i){c.l[c.count]=l[i];c.r[c.count++]=r[i];}
        }
    } ramp;
    obs_data_set_double(settings,"graph_control_level",1);obs_source_update(filter,settings);
    obs_source_add_audio_capture_callback(source,RampCapture::receive,&ramp);
    stream(source,10,true);
    obs_source_remove_audio_capture_callback(source,RampCapture::receive,&ramp);
    double ramp_error=0;
    for(unsigned i=0;i<ramp.count;++i){
        const float gain=.5f+.5f*std::min(1.f,float(i/16*16+8)/480);
        ramp_error=std::max({ramp_error,double(std::abs(ramp.l[i]-.4f*gain)),double(std::abs(ramp.r[i]-.16f*gain))});
    }
    const bool ramp_ok=ramp.count==ramp.l.size()&&ramp_error<1e-5;
    std::printf("LV2_OBS_PORT_RAMP samples=%u error=%g pass=%d\n",ramp.count,ramp_error,ramp_ok);
    ok=ok&&ramp_ok;
    std::printf("LV2_LATENCY_OBS budget=%g drift=%g recovered=%g pass=%d\n",delayed[0],drift[0],recoveredDelay[0],ok);
    std::printf("LV2_OBS half=%g gain=%g retained=%g fault=%g recovered=%g budget=%g restored=%g pass=%d\n",
        half[0],gain[0],retained[0],stopped[0],recovered[0],budget[0],restored[0],ok);
    obs_source_dec_active(source);obs_set_output_source(1,nullptr);obs_source_filter_remove(source,filter);
    obs_source_release(filter);obs_source_release(source);obs_data_release(settings);obs_shutdown();
    return ok?0:1;
}
