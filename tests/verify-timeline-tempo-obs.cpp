#include <obs-module.h>
#include <obs-frontend-api.h>
#include <util/platform.h>
#include <QApplication>
#include <QMainWindow>
#include <QWidget>
#include <QTimer>
#include <QTest>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <atomic>
#include <array>
#include <cmath>
#include <chrono>
#include <thread>
OBS_DECLARE_MODULE()
static void check(const char *name,bool pass){blog(pass?LOG_INFO:LOG_ERROR,"TEMPOCHECK %s=%d",name,pass);}
static const char* fixtureName(void*){return "Tempo impulse fixture";}
static void *fixtureCreate(obs_data_t*,obs_source_t*){return reinterpret_cast<void*>(1);}
static void fixtureDestroy(void*){}
struct Capture {
 std::atomic<unsigned> count{0};
 std::atomic<int> peak{-1};
};
static void capture(void *ptr,obs_source_t*,const audio_data *a,bool){
 auto& c=*static_cast<Capture*>(ptr);
 auto *l=reinterpret_cast<const float*>(a->data[0]);if(!l)return;
 auto base=c.count.fetch_add(a->frames);
 for(unsigned i=0;i<a->frames;++i)if(std::abs(l[i])>.8f){int expected=-1;c.peak.compare_exchange_strong(expected,int(base+i));}
}
static int measure(obs_source_t* source,bool events,unsigned rate){
 // Prime the ramp and clear any old impulse from the ring before capture.
 using namespace std::chrono;
 const unsigned frames=rate/100;
 std::array<float,1920> l{},r{};
 const auto wall=steady_clock::now();
 const auto start=os_gettime_ns();
 Capture result;
 for(unsigned k=0;k<220;++k){
  if(k==110){obs_source_add_audio_capture_callback(source,capture,&result);l[0]=1;}
  obs_source_audio a{};a.data[0]=reinterpret_cast<uint8_t*>(l.data());a.data[1]=reinterpret_cast<uint8_t*>(r.data());
  a.frames=frames;a.speakers=SPEAKERS_STEREO;a.format=AUDIO_FORMAT_FLOAT_PLANAR;a.samples_per_sec=rate;a.timestamp=start+uint64_t(k)*10000000;
  obs_source_output_audio(source,&a);l[0]=0;
  if(events)QApplication::processEvents();
  std::this_thread::sleep_until(wall+milliseconds(10*(k+1)));
 }
 obs_source_remove_audio_capture_callback(source,capture,&result);
 return result.peak.load();
}
static void run(){
 auto* main=static_cast<QMainWindow*>(obs_frontend_get_main_window());
 QWidget *dock=nullptr;
 for(auto*w:main->findChildren<QWidget*>())if(QString(w->metaObject()->className())=="TimelineDock"){dock=w;break;}
 obs_audio_info ai{};
 const bool ready=obs_get_audio_info(&ai)&&ai.speakers==SPEAKERS_STEREO&&ai.samples_per_sec>=8000&&ai.samples_per_sec<=192000;
 check("timeline_and_audio",dock&&ready);
 if(!dock||!ready){main->close();return;}
 obs_source_info info{};info.id="hyperdsp_tempo_impulse_fixture";info.type=OBS_SOURCE_TYPE_INPUT;info.output_flags=OBS_SOURCE_AUDIO;info.get_name=fixtureName;info.create=fixtureCreate;info.destroy=fixtureDestroy;obs_register_source(&info);
 auto* source=obs_source_create(info.id,"Tempo impulse",nullptr,nullptr);
 auto* settings=obs_data_create();obs_data_set_int(settings,"mode",1);obs_data_set_double(settings,"delay_ms",10);obs_data_set_double(settings,"feedback",0);obs_data_set_double(settings,"mix",1);
 const bool graph=qEnvironmentVariableIsSet("HYPERDSP_TEST_GRAPH_TEMPO");
 auto graph_json=[](int division){
  QJsonObject node{{"effect","native:hyperdsp_time_filter:1"},
    {"params",QJsonObject{{"delay_ms",10},{"feedback",0},{"mix",1},{"tempo_division",division}}},
    {"inputs",QJsonArray{QJsonObject{{"source",-1},{"weight",1}}}}};
  return QJsonDocument(QJsonObject{{"schema",1},{"output",0},{"nodes",QJsonArray{node}}}).toJson(QJsonDocument::Compact);
 };
 auto setDivision=[&](int division){
  if(graph)obs_data_set_string(settings,"graph_json",graph_json(division).constData());
  else obs_data_set_int(settings,"tempo_division",division);
 };
 setDivision(0);
 auto* filter=obs_source_create_private(graph?"hyperdsp_graph_filter":"hyperdsp_time_filter","Tempo delay",settings);
 check("real_filter",source&&filter);
 if(!source||!filter){obs_data_release(settings);if(source)obs_source_release(source);if(filter)obs_source_release(filter);main->close();return;}
 obs_source_filter_add(source,filter);
 obs_set_output_source(4,source);obs_source_set_audio_mixers(source,0);obs_source_inc_active(source);obs_source_set_audio_active(source,true);
 auto* props=obs_source_properties(filter);
 auto* timing=props?obs_properties_get(props,"tempo_division"):nullptr;
 check("native_timing_control",graph?bool(props&&obs_properties_get(props,"graph_json")):bool(timing&&obs_property_list_item_count(timing)==7));
 if(props)obs_properties_destroy(props);
 const auto rate=ai.samples_per_sec;
 auto expect=[&](const char* name,double ms,bool events){
  int n=measure(source,events,rate);int expected=int(std::round(rate*ms/1000));
  blog(LOG_INFO,"TEMPOFRAMES %s=%d expected=%d",name,n,expected);
  check(name,std::abs(n-expected)<=1);
 };
 QMetaObject::invokeMethod(dock,"onBpmChanged",Qt::DirectConnection,Q_ARG(double,120.0));
 expect("manual_default",10,true);
 setDivision(1);obs_source_update(filter,settings);
 expect("quarter_120",500,true);
 setDivision(2);obs_source_update(filter,settings);
 expect("eighth_120",250,true);
 QMetaObject::invokeMethod(dock,"onBpmChanged",Qt::DirectConnection,Q_ARG(double,150.0));
 expect("eighth_150",200,true);
 expect("stale_manual_fallback",10,false);
 expect("fresh_clock_recovers",200,true);
 setDivision(0);obs_source_update(filter,settings);
 expect("manual_restored",10,true);
 auto* saved=obs_source_get_settings(filter);
 check("manual_value_preserved",graph?QByteArray(obs_data_get_string(saved,"graph_json"))==graph_json(0):obs_data_get_double(saved,"delay_ms")==10);
 obs_data_release(saved);obs_data_release(settings);
 obs_set_output_source(4,nullptr);obs_source_dec_active(source);obs_source_filter_remove(source,filter);obs_source_release(filter);obs_source_release(source);
 QTest::qWait(250);main->close();
}
static void event(obs_frontend_event e,void*){if(e==OBS_FRONTEND_EVENT_FINISHED_LOADING)QTimer::singleShot(2300,qApp,run);}
bool obs_module_load(){obs_frontend_add_event_callback(event,nullptr);return true;}
void obs_module_unload(){obs_frontend_remove_event_callback(event,nullptr);}
