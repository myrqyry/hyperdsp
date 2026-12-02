#include <obs-module.h>
#include <util/platform.h>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
static unsigned channels,packets=0;static std::array<float,8> last{};
static const char* name(void*){return "Surround test";}
static void* create(obs_data_t*,obs_source_t*){return &packets;}
static void destroy(void*){}
static obs_audio_data* inspect(void*,obs_audio_data* a){
 if(a&&a->frames){for(unsigned i=0;i<channels;++i)last[i]=a->data[i]?reinterpret_cast<float*>(a->data[i])[a->frames-1]:0;++packets;}return a;
}
int main(int argc,char** argv){
 if(argc!=4||!obs_startup("en-US",nullptr,nullptr))return 2;
 channels=unsigned(std::atoi(argv[3]));
 obs_audio_info ai{};ai.samples_per_sec=48000;ai.speakers=channels==8?SPEAKERS_7POINT1:channels==6?SPEAKERS_5POINT1:SPEAKERS_STEREO;
 if(!obs_reset_audio(&ai))return 3;
 obs_module_t* module=nullptr;if(obs_open_module(&module,argv[1],argv[2])!=MODULE_SUCCESS||!obs_init_module(module))return 4;
 if(!obs_get_source_output_flags("hyperdsp_surround_filter")){obs_shutdown();return 5;}
 obs_source_info fixture{.id="surround_fixture",.type=OBS_SOURCE_TYPE_INPUT,.output_flags=OBS_SOURCE_AUDIO,.get_name=name,.create=create,.destroy=destroy};
 obs_source_info monitor{.id="surround_probe",.type=OBS_SOURCE_TYPE_FILTER,.output_flags=OBS_SOURCE_AUDIO,.get_name=name,.create=create,.destroy=destroy,.filter_audio=inspect};
 obs_register_source(&fixture);obs_register_source(&monitor);
 auto* source=obs_source_create("surround_fixture","Fixture",nullptr,nullptr);
 auto* watcher=obs_source_create_private("surround_probe","Probe",nullptr);obs_source_filter_add(source,watcher);
 auto* s=obs_data_create();obs_data_set_int(s,"mode",1);obs_data_set_double(s,"output_db",0);obs_data_set_double(s,"lfe",0);
 auto* filter=obs_source_create_private("hyperdsp_surround_filter","Surround",s);obs_source_filter_add(source,filter);obs_source_filter_set_order(source,filter,OBS_ORDER_MOVE_TOP);
 auto start=os_gettime_ns();uint64_t samples=0;
 auto stream=[&](std::array<float,8> v,speaker_layout layout){
  std::array<std::array<float,480>,8> p{};
  for(unsigned i=0;i<8;++i)p[i].fill(v[i]);
  for(unsigned j=0;j<20;++j){obs_source_audio a{};for(unsigned i=0;i<get_audio_channels(layout);++i)a.data[i]=(uint8_t*)p[i].data();a.frames=480;a.speakers=layout;a.format=AUDIO_FORMAT_FLOAT_PLANAR;a.samples_per_sec=48000;a.timestamp=start+samples*1000000000ULL/48000;obs_source_output_audio(source,&a);samples+=480;}
 };
 auto near=[](double a,double b){return std::abs(a-b)<2e-5;};
 auto fold=[&](){double k=1/std::sqrt(2.);return std::array<double,2>{last[0]+k*(last[2]+last[4]+(channels==8?last[6]:0)),last[1]+k*(last[2]+last[5]+(channels==8?last[7]:0))};};
 auto status=[&](){calldata_t d;calldata_init(&d);bool ok=proc_handler_call(obs_source_get_proc_handler(filter),"hyperdsp_surround_status_v1",&d)&&calldata_bool(&d,"available");if(ok)ok=calldata_int(&d,"channels")==channels&&near(calldata_float(&d,"peak_fl"),std::abs(last[0]));calldata_free(&d);return ok;};
 bool ok=true;
 stream({.4,-.2},ai.speakers);auto down=fold();
 if(channels==2)ok&=near(last[0],.4)&&near(last[1],-.2)&&!status();
 else ok&=near(down[0],.4)&&near(down[1],-.2)&&last[2]>.05&&last[4]>.05&&last[5]<-.05&&status();
 std::printf("SURROUND_OBS layout=%u FL=%g FR=%g C=%g RL=%g RR=%g SL=%g SR=%g fold=%g/%g\n",channels,last[0],last[1],last[2],last[4],last[5],last[6],last[7],down[0],down[1]);
 if(channels>2){
  obs_data_set_int(s,"mode",3);obs_source_update(filter,s);ok&=!status();
  stream({.1,.2,.3,.4,.5,.6,.7,.8},ai.speakers);for(unsigned i=0;i<channels;++i)ok&=near(last[i],.1*(i+1));
  obs_data_set_double(s,"gain_c",-6);obs_source_update(filter,s);stream({.1,.2,.3,.4,.5,.6,.7,.8},ai.speakers);ok&=near(last[2],.3*std::pow(10.,-.3));
  // Actual stereo source through OBS's conversion to the selected master layout.
  obs_data_set_int(s,"mode",0);obs_source_update(filter,s);stream({.4,-.2},SPEAKERS_STEREO);auto base=last;
  obs_data_set_int(s,"mode",1);obs_data_set_double(s,"gain_c",0);obs_source_update(filter,s);stream({.4,-.2},SPEAKERS_STEREO);down=fold();
  ok&=near(down[0],base[0])&&near(down[1],base[1])&&status();
  std::printf("SURROUND_STEREO_SOURCE layout=%u base=%g/%g fold=%g/%g\n",channels,base[0],base[1],down[0],down[1]);
  // Real changed settings, not just repeated publication: fold must
  // stay invariant during and after a ramped extraction/spread edit.
  obs_data_set_double(s,"center",.2);obs_data_set_double(s,"spread",.8);obs_source_update(filter,s);
  stream({.4,-.2},ai.speakers);down=fold();ok&=near(down[0],.4)&&near(down[1],-.2)&&near(last[2],.02)&&near(last[4],channels==8?.156:.24);
  obs_data_set_int(s,"mode",2);obs_data_set_double(s,"pan_x",-1);obs_data_set_double(s,"pan_y",-1);obs_source_update(filter,s);
  stream({.4,.4},ai.speakers);ok&=near(last[0],0)&&near(last[1],0)&&near(last[2],0)&&last[4]>.3&&near(last[5],0);
  std::printf("SURROUND_IMMERSIVE layout=%u rear_left=%g rear_right=%g front_left=%g\n",channels,last[4],last[5],last[0]);
  obs_source_set_enabled(filter,false);ok&=!status();obs_source_set_enabled(filter,true);
  stream({.4,-.2},ai.speakers);ok&=status();os_sleep_ms(550);ok&=!status();
 }
 obs_source_filter_remove(source,filter);obs_source_filter_remove(source,watcher);obs_source_release(filter);obs_source_release(watcher);obs_data_release(s);obs_source_release(source);obs_shutdown();
 std::printf("SURROUND_OBS_PASS=%d layout=%u packets=%u\n",ok,channels,packets);return ok?0:1;
}
