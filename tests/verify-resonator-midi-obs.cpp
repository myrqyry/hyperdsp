#include <obs.h>
#include <obs-module.h>
#include <callback/proc.h>
#include <atomic>
#include <cmath>
#include <thread>
#include <chrono>
#include <cstdio>
using namespace std::chrono_literals;
struct Receipt{
 std::atomic<unsigned> frames{0},nonzero{0},bad{0};
 std::atomic<double> energy{0};
 static void receive(void* ptr,obs_source_t*,const audio_data* a,bool){
  auto& s=*static_cast<Receipt*>(ptr);double power=0;unsigned nz=0;
  for(unsigned c=0;c<2;++c){if(!a->data[c])continue;auto* x=reinterpret_cast<const float*>(a->data[c]);for(unsigned i=0;i<a->frames;++i){if(!std::isfinite(x[i]))++s.bad;else{power+=x[i]*x[i];if(std::abs(x[i])>1e-6)++nz;}}}
  s.frames+=a->frames;s.nonzero+=nz;s.energy.fetch_add(power);
 }
};
int main(int argc,char**argv){
 if(argc!=7||!obs_startup("en-US",nullptr,nullptr))return 2;
 obs_audio_info ai{};ai.samples_per_sec=48000;ai.speakers=SPEAKERS_STEREO;if(!obs_reset_audio(&ai))return 3;
 for(unsigned i:{1u,3u}){obs_module_t* m=nullptr;if(obs_open_module(&m,argv[i],argv[i+1])!=MODULE_SUCCESS||!obs_init_module(m))return 4;}
 auto* cfg=obs_data_create();obs_data_set_int(cfg,"engine",1003);obs_data_set_double(cfg,"gain",.5);
 auto* src=obs_source_create("hyperdsp_midi_instrument","Resonator exciter",cfg,nullptr);obs_data_release(cfg);if(!src)return 5;
 auto* settings=obs_data_create();obs_data_set_string(settings,"helper",argv[5]);obs_data_set_string(settings,"models",argv[6]);
 auto* f=obs_source_create("lll.sound.neural_resonator","Neural body",settings,nullptr);if(!f)return 6;
 obs_source_filter_add(src,f);obs_set_output_source(1,src);obs_source_inc_active(src);obs_source_set_audio_active(src,true);obs_source_set_audio_mixers(src,1);
 auto ready=[&](obs_source_t* source,const char* proc){
  for(int i=0;i<500;++i){calldata_t d{};proc_handler_call(obs_source_get_proc_handler(source),proc,&d);bool ok=calldata_bool(&d,"ready");calldata_free(&d);if(ok)return true;std::this_thread::sleep_for(20ms);}return false;};
 bool ok=ready(src,"hyperdsp_instrument_status_v1")&&ready(f,"sound_resonator_read_v1");
 std::this_thread::sleep_for(200ms);
 auto note=[&](int vel){calldata_t d{};calldata_set_int(&d,"status",0x90);calldata_set_int(&d,"data1",60);calldata_set_int(&d,"data2",vel);auto accepted=proc_handler_call(obs_source_get_proc_handler(src),"hyperdsp_instrument_midi_v1",&d)&&calldata_bool(&d,"accepted");calldata_free(&d);return accepted;};
 auto measure=[&](int vel,unsigned minimum,unsigned maximum){
  Receipt r;obs_source_add_audio_capture_callback(src,Receipt::receive,&r);bool admitted=note(vel);std::this_thread::sleep_for(500ms);obs_source_remove_audio_capture_callback(src,Receipt::receive,&r);
  printf("MIDI_RESONATOR velocity=%d energy=%g nonzero=%u frames=%u\n",vel,r.energy.load(),r.nonzero.load(),r.frames.load());
  ok=ok&&admitted&&!r.bad&&r.frames>12000&&r.nonzero>=minimum&&r.nonzero<=maximum;return r.energy.load();
 };
 double wet=measure(127,100,50000);
 std::this_thread::sleep_for(300ms);
 double soft=measure(64,100,50000);
 ok=ok&&wet>1e-7&&soft<wet*.35&&soft>wet*.15;
 obs_data_set_double(settings,"mix",0);obs_source_update(f,settings);std::this_thread::sleep_for(100ms);
 double dry=measure(127,2,2);ok=ok&&std::abs(dry-.5)<1e-6;
 obs_set_output_source(1,nullptr);obs_source_dec_active(src);obs_source_filter_remove(src,f);obs_source_release(f);obs_source_release(src);obs_data_release(settings);obs_wait_for_destroy_queue();obs_shutdown();
 printf("MIDI_RESONATOR_PASS=%d\n",ok);return ok?0:1;
}
