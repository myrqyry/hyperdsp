#include <obs-module.h>
#include <obs-frontend-api.h>
#include <util/platform.h>
#include <QApplication>
#include <QMainWindow>
#include <QTest>
#include <QTimer>
#include <QTemporaryFile>
#include <QComboBox>
#include <atomic>
#include <array>
#include <cmath>
#include <thread>
#include "interop/music-intent-v1.h"

OBS_DECLARE_MODULE()
namespace {
int failures=0;
void check(const char *name,bool ok){
    blog(ok?LOG_INFO:LOG_ERROR,"DSPMUSIC %s=%d",name,ok);
    if(!ok)++failures;
}
struct Capture {
    std::atomic<unsigned> count{0};
    std::atomic<double> energy{0};
    static void receive(void *p,obs_source_t*,const audio_data *data,bool muted){
        auto &c=*static_cast<Capture*>(p);
        if(muted||!data->data[0])return;
        auto *x=reinterpret_cast<const float*>(data->data[0]);
        double e=0;
        for(unsigned i=0;i<data->frames;++i)e+=x[i]*x[i];
        c.energy.fetch_add(e);c.count.fetch_add(data->frames);
    }
};
static obs_source_info tone_info{};
void stream(obs_source_t *s,int rounds,bool gui=true){
    std::array<float,480> l{},r{};
    for(int i=0;i<480;++i){l[i]=.4f*std::sin(6.283185307179586*i/48.);r[i]=l[i]*.4f;}
    for(int k=0;k<rounds;++k){
        obs_source_audio packet{};
        packet.data[0]=reinterpret_cast<uint8_t*>(l.data());
        packet.data[1]=reinterpret_cast<uint8_t*>(r.data());
        packet.frames=480;packet.speakers=SPEAKERS_STEREO;
        packet.format=AUDIO_FORMAT_FLOAT_PLANAR;packet.samples_per_sec=48000;
        packet.timestamp=os_gettime_ns();
        obs_source_output_audio(s,&packet);
        if(gui)QTest::qWait(10);else os_sleep_ms(10);
    }
}
double measure(obs_source_t *s,bool gui=true){
    stream(s,60,gui);
    Capture c;obs_source_add_audio_capture_callback(s,Capture::receive,&c);
    stream(s,35,gui);
    obs_source_remove_audio_capture_callback(s,Capture::receive,&c);
    return c.count?std::sqrt(c.energy.load()/c.count.load()):-1.;
}

void probe(){
    auto *main=static_cast<QMainWindow*>(obs_frontend_get_main_window());
    QWidget *dock=nullptr;
    for(auto *w:main->findChildren<QWidget*>())
        if(QString(w->metaObject()->className())=="TimelineDock"){dock=w;break;}
    QObject *scheduler=nullptr;
    if(dock)for(auto *o:dock->findChildren<QObject*>())
        if(QString(o->metaObject()->className())=="TimelineScheduler"){scheduler=o;break;}
    QTemporaryFile cues;
    bool imported=false;
    if(dock&&cues.open()){
        cues.write(R"([{"id":"chorus","type":"chorus_power_moment","timeMs":0,"durationMs":60000,"strength":1},{"id":"breakdown","type":"breakdown_relief","timeMs":0,"durationMs":60000,"strength":0.5}])");
        cues.flush();
        QMetaObject::invokeMethod(dock,"importMusicIntentFile",Qt::DirectConnection,Q_RETURN_ARG(bool,imported),Q_ARG(QString,cues.fileName()));
    }
    check("real_provider",dock&&scheduler&&imported&&obs_get_module("hyperdsp"));
    if(!dock||!scheduler||!imported){main->close();return;}
    auto control=[&](const char *action){return QMetaObject::invokeMethod(scheduler,action,Qt::DirectConnection);};
    auto seek=[&](double ms){return QMetaObject::invokeMethod(scheduler,"seek",Qt::DirectConnection,Q_ARG(double,ms));};
    control("pause");seek(0);
    tone_info.id="music_audio_fixture";tone_info.type=OBS_SOURCE_TYPE_INPUT;tone_info.output_flags=OBS_SOURCE_AUDIO;
    tone_info.get_name=[](void*){return "Music audio fixture";};
    tone_info.create=[](obs_data_t*,obs_source_t*s)->void*{return s;};tone_info.destroy=[](void*){};
    obs_register_source(&tone_info);
    auto *tone=obs_source_create(tone_info.id,"Music test tone",nullptr,nullptr);
    const char *graph=R"({"schema":1,"nodes":[{"effect":"gain","inputs":[{"source":-1,"weight":1}]}],"output":0,"controls":[{"id":"level","name":"Level","default":0,"bindings":[{"node":0,"parameter":"gain_db","low":-12,"high":0}]}],"routes":[{"control":"level","source":17,"amount":1,"attack":10,"release":100}]})";
    auto *settings=obs_data_create();obs_data_set_string(settings,"graph_json",graph);
    auto *filter=obs_source_create("hyperdsp_graph_filter","Music macro graph",settings,nullptr);obs_data_release(settings);
    check("real_graph",tone&&filter);
    auto *native=obs_source_create_private("hyperdsp_space_filter","Music native choices",nullptr);
    auto *props=native?obs_source_properties(native):nullptr;
    auto *choice=props?obs_properties_get(props,"route1_source"):nullptr;
    bool choices=choice!=nullptr;
    for(int id=13;id<=20;++id){
        bool found=false;if(choice)for(size_t i=0;i<obs_property_list_item_count(choice);++i)found|=obs_property_list_item_int(choice,i)==id;
        choices&=found;
    }
    check("native_eight_choices",choices);
    if(props)obs_properties_destroy(props);if(native)obs_source_release(native);
    if(tone&&filter){
        obs_source_filter_add(tone,filter);obs_source_inc_active(tone);obs_source_set_audio_active(tone,true);
        obs_source_set_audio_mixers(tone,1);obs_set_output_source(1,tone);
        double idle=measure(tone);
        check("paused_base_gain",idle>.065&&idle<.08);
        control("start");double chorus=measure(tone);
        check("chorus_macro_audio",chorus>.24&&chorus<.30);
        os_sleep_ms(180);double stale=measure(tone,false);
        check("stale_base_gain",std::abs(stale-idle)<.008);
        QTest::qWait(200);double recover=measure(tone);
        check("heartbeat_recovery",recover>.22);
        control("pause");double paused=measure(tone);
        check("pause_base_gain",std::abs(paused-idle)<.008);
        seek(0);control("start");
        auto *s=obs_source_get_settings(filter);
        std::string changed=graph;auto offset=changed.find("\"source\":17");changed.replace(offset,11,"\"source\":18");
        obs_data_set_string(s,"graph_json",changed.c_str());obs_source_update(filter,s);obs_data_release(s);
        double breakdown=measure(tone);
        check("breakdown_macro_audio",breakdown>.12&&breakdown<.16);
        QMetaObject::invokeMethod(dock,"clearMusicIntent",Qt::DirectConnection);
        double cleared=measure(tone);
        check("clear_base_gain",std::abs(cleared-idle)<.008);
        s=obs_source_get_settings(filter);
        check("saved_graph_preserved",changed==obs_data_get_string(s,"graph_json"));
        obs_data_release(s);
        blog(LOG_INFO,"DSPMUSIC_RMS idle=%f chorus=%f stale=%f recovery=%f paused=%f breakdown=%f cleared=%f",idle,chorus,stale,recover,paused,breakdown,cleared);
        control("pause");obs_set_output_source(1,nullptr);obs_source_dec_active(tone);obs_source_filter_remove(tone,filter);
    }else for(const char*key:{"paused_base_gain","chorus_macro_audio","stale_base_gain","heartbeat_recovery","pause_base_gain","breakdown_macro_audio","clear_base_gain","saved_graph_preserved"})check(key,false);
    if(filter)obs_source_release(filter);if(tone)obs_source_release(tone);
    blog(LOG_INFO,"DSPMUSIC failures=%d",failures);main->close();
}
void frontend(enum obs_frontend_event e,void*){if(e==OBS_FRONTEND_EVENT_FINISHED_LOADING)QTimer::singleShot(1500,qApp,probe);}
}
bool obs_module_load(){obs_frontend_add_event_callback(frontend,nullptr);return true;}
void obs_module_unload(){obs_frontend_remove_event_callback(frontend,nullptr);}
