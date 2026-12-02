#include <obs.h>
#include <obs-module.h>
#include <util/platform.h>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <thread>
#include <chrono>
#include <cstring>
#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"FAIL %d: %s\n",__LINE__,#x);return 1;}}while(0)
static const char* label(void*){return "Opus fixture";}
static void* create(obs_data_t*,obs_source_t*){return reinterpret_cast<void*>(1);}
static void destroy(void*){}
struct Stats{std::atomic<unsigned> samples{0};std::atomic<double> energy{0};};
static void capture(void* p,obs_source_t*,const audio_data* a,bool){
    auto& s=*static_cast<Stats*>(p);auto* samples=reinterpret_cast<const float*>(a->data[0]);
    double e=0;for(unsigned i=0;i<a->frames;++i)e+=samples[i]*samples[i];s.energy.fetch_add(e);s.samples+=a->frames;
}
int main(int argc,char**argv){
    CHECK((argc==3||argc==4)&&obs_startup("en-US",nullptr,nullptr));
    obs_audio_info ai{};ai.samples_per_sec=48000;ai.speakers=SPEAKERS_MONO;CHECK(obs_reset_audio(&ai));
    obs_module_t* m=nullptr;CHECK(obs_open_module(&m,argv[1],argv[2])==MODULE_SUCCESS&&obs_init_module(m));
    CHECK(obs_get_source_output_flags("hyperdsp_opus_lab_filter")&OBS_SOURCE_AUDIO);
    obs_source_info i{};i.id="opus_lab_fixture";i.type=OBS_SOURCE_TYPE_INPUT;i.output_flags=OBS_SOURCE_AUDIO;i.get_name=label;i.create=create;i.destroy=destroy;obs_register_source(&i);
    auto* src=obs_source_create(i.id,"Source",nullptr,nullptr);CHECK(src);
    const bool async=argc==4;
    const bool dred=async&&std::strcmp(argv[3],"dred")==0;
    auto* cfg=obs_data_create();obs_data_set_bool(cfg,"async_codec",async);obs_data_set_bool(cfg,"voice",true);obs_data_set_int(cfg,"bandwidth",2);obs_data_set_int(cfg,"bitrate",24);
    obs_data_set_int(cfg,"drop_period",5);obs_data_set_int(cfg,"drop_burst",2);obs_data_set_bool(cfg,"fec",true);
    if(dred){obs_data_set_bool(cfg,"dred",true);obs_data_set_int(cfg,"bitrate",48);obs_data_set_int(cfg,"drop_period",10);obs_data_set_int(cfg,"drop_burst",3);obs_data_set_bool(cfg,"fec",false);}
    auto* f=obs_source_create("hyperdsp_opus_lab_filter","Opus Lab",cfg,nullptr);CHECK(f);
    auto* props=obs_source_properties(f);CHECK(props&&obs_properties_get(props,"neural")&&obs_properties_get(props,"bwe")&&obs_properties_get(props,"mix")&&obs_properties_get(props,"async_codec"));obs_properties_destroy(props);
    obs_source_filter_add(src,f);obs_set_output_source(1,src);obs_source_inc_active(src);obs_source_set_audio_active(src,true);
    Stats s;obs_source_add_audio_capture_callback(src,capture,&s);
    auto start=os_gettime_ns();auto steady=std::chrono::steady_clock::now();
    for(unsigned k=0;k<160;++k){
        std::array<float,480> samples;
        for(unsigned j=0;j<480;++j){double t=(k*480+j)/48000.;samples[j]=dred?float((.18+.08*std::sin(t*8.))*std::sin(t*850.+4*std::sin(t*6.))+.09*std::sin(t*2300.)+.04*std::sin(t*3700.)):.2f*std::sin(860.8*t)+.12f*std::sin(2450.4*t);}
        obs_source_audio a{};a.data[0]=reinterpret_cast<uint8_t*>(samples.data());a.frames=480;a.speakers=SPEAKERS_MONO;
        a.format=AUDIO_FORMAT_FLOAT_PLANAR;a.samples_per_sec=48000;a.timestamp=start+k*10000000ULL;
        obs_source_output_audio(src,&a);std::this_thread::sleep_until(steady+std::chrono::milliseconds(10*(k+1)));
    }
    obs_source_remove_audio_capture_callback(src,capture,&s);
    calldata_t c{};calldata_init(&c);CHECK(proc_handler_call(obs_source_get_proc_handler(f),"hyperdsp_opus_lab_stats_v1",&c));
    auto encoded=calldata_int(&c,"encoded"),lost=calldata_int(&c,"lost"),plc=calldata_int(&c,"plc"),fec=calldata_int(&c,"fec"),errors=calldata_int(&c,"errors"),latency=calldata_int(&c,"latency_samples");
    calldata_free(&c);
    calldata_init(&c);CHECK(proc_handler_call(obs_source_get_proc_handler(f),"hyperdsp_opus_lab_recovery_v1",&c));
    auto recovered=calldata_int(&c,"dred");calldata_free(&c);
    CHECK(encoded>=75&&lost>15&&errors==0&&latency==(dred?6072:async?4152:2232)&&s.samples>60000&&s.energy>1);
    if(dred){std::fprintf(stderr,"DRED_NATIVE lost=%lld dred=%lld plc=%lld fec=%lld\n",(long long)lost,(long long)recovered,(long long)plc,(long long)fec);CHECK(recovered>0&&recovered+plc+fec==lost);}
    else CHECK(recovered==0&&plc>0&&fec>0);
    std::printf("OPUS_DRED_RECOVERY recovered=%lld\n",(long long)recovered);
    calldata_init(&c);CHECK(proc_handler_call(obs_source_get_proc_handler(f),"hyperdsp_opus_lab_timing_v1",&c));
    const auto count=calldata_int(&c,"callback_count"),maxns=calldata_int(&c,"callback_max_ns"),
        misses=calldata_int(&c,"missed"),drops=calldata_int(&c,"dropped"),worker=calldata_int(&c,"worker_frames"),
        workmax=calldata_int(&c,"worker_max_ns"),overruns=calldata_int(&c,"callback_overruns");
    CHECK(calldata_bool(&c,"async_active")==async&&count>=150&&maxns>0&&overruns==0);
    if(async)CHECK(worker>=75&&misses==0&&drops==0&&workmax>0);
    else CHECK(worker==0);
    calldata_free(&c);
    std::printf("OPUS_TIMING async=%d callbacks=%lld max_us=%.3f worker_max_us=%.3f misses=%lld drops=%lld overruns=%lld\n",async,(long long)count,maxns/1000.,workmax/1000.,(long long)misses,(long long)drops,(long long)overruns);
    std::printf("OPUS_OBS_PASS encoded=%lld lost=%lld plc=%lld fec=%lld latency=%lld samples=%u energy=%g\n",(long long)encoded,(long long)lost,(long long)plc,(long long)fec,(long long)latency,s.samples.load(),s.energy.load());
    obs_set_output_source(1,nullptr);obs_source_dec_active(src);obs_source_filter_remove(src,f);obs_source_release(f);obs_source_release(src);obs_data_release(cfg);obs_queue_task(OBS_TASK_DESTROY,+[](void*){},nullptr,true);obs_shutdown();return 0;
}
