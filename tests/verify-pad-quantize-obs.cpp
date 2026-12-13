#include <obs-module.h>
#include <obs-frontend-api.h>
#include <util/platform.h>
#include "../src/interop/musical-transport-v1.h"
#include <QApplication>
#include <QMainWindow>
#include <QDockWidget>
#include <QComboBox>
#include <QPushButton>
#include <QTimer>
#include <QTest>
#include <QFile>
#include <QMessageBox>
#include <QMenu>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QSpinBox>
#include <atomic>
#include <chrono>
#include <thread>
OBS_DECLARE_MODULE()
namespace {
int failures=0;
void check(const char* n,bool v){blog(v?LOG_INFO:LOG_ERROR,"PAD_GRID %s=%d",n,v);if(!v)++failures;}
struct Capture {
    std::atomic<uint64_t> onset{0};
    std::atomic<unsigned> frames{0};
    static void read(void* p,obs_source_t*,const audio_data* a,bool){
        auto& c=*static_cast<Capture*>(p);auto* l=reinterpret_cast<const float*>(a->data[0]);if(!l)return;
        for(unsigned i=0;i<a->frames;++i)if(std::abs(l[i])>.05f){uint64_t zero=0;c.onset.compare_exchange_strong(zero,os_gettime_ns());++c.frames;}
    }
};
void run(){
    auto* main=static_cast<QMainWindow*>(obs_frontend_get_main_window());
    const QString root=QString::fromLocal8Bit(qgetenv("SOURCE_PANEL_EVIDENCE"));
    auto finish=[&]{QFile file(root+"/receipt");if(file.open(QIODevice::WriteOnly))file.write(failures?"FAIL\n":"PASS\n");main->close();};
    QWidget* timeline=nullptr;
    for(auto* w:main->findChildren<QWidget*>())if(QString(w->metaObject()->className())=="TimelineDock"){timeline=w;break;}
    auto* m=obs_get_module("timeline");auto reader=m?reinterpret_cast<mqr_musical_transport_v1_fn>(os_dlsym(obs_get_module_lib(m),"timeline_musical_transport_v1")):nullptr;
    check("provider",timeline&&reader);if(!timeline||!reader){finish();return;}
    auto* settings=obs_data_create();obs_data_set_string(settings,"pad_0",(root+"/fixture.wav").toUtf8().constData());obs_data_set_int(settings,"pad_quantize",2);
    auto* source=obs_source_create("hyperdsp_sound_pad","Grid fixture",settings,nullptr);obs_data_release(settings);
    auto* scene=obs_frontend_get_current_scene();check("source",source&&scene);if(!source||!scene){if(source)obs_source_release(source);if(scene)obs_source_release(scene);finish();return;}
    obs_scene_add(obs_scene_from_source(scene),source);obs_source_release(scene);
    auto* proc=obs_source_get_proc_handler(source);Capture c;obs_source_add_audio_capture_callback(source,Capture::read,&c);
    auto set=[&](const char* key,int value){auto* d=obs_data_create();obs_data_set_int(d,key,value);obs_source_update(source,d);obs_data_release(d);};
    auto invoke=[&](const char* name){return QMetaObject::invokeMethod(timeline,name,Qt::DirectConnection);};
    auto status=[&](int& mask){calldata_t d;calldata_init(&d);bool ok=proc_handler_call(proc,"hyperdsp_pad_quantize_status_v1",&d)&&calldata_bool(&d,"clock_ready");mask=int(calldata_int(&d,"queued"));calldata_free(&d);return ok;};
    auto event=[&](int velocity){calldata_t d;calldata_init(&d);calldata_set_int(&d,"slot",0);calldata_set_int(&d,"velocity",velocity);bool ok=proc_handler_call(proc,"hyperdsp_pad_event_v1",&d)&&calldata_bool(&d,"accepted");calldata_free(&d);return ok;};
    auto panic=[&]{calldata_t d;calldata_init(&d);proc_handler_call(proc,"hyperdsp_pad_stop_v1",&d);calldata_free(&d);};
    auto start=[&]{invoke("onStopClicked");QTest::qWait(150);invoke("onPlayClicked");QTest::qWait(65);};
    auto clear=[&]{panic();QTest::qWait(130);c.onset=0;c.frames=0;};
    auto read=[&](mqr_musical_transport_v1& s){return reader(&s,sizeof(s))&&s.playing&&!s.frozen;};
    int queued=0;QTest::qWait(350);
    bool dock=false;calldata_t action;calldata_init(&action);calldata_set_string(&action,"id","open_panel");dock=proc_handler_call(proc,"mqr_source_action_v1",&action)&&calldata_bool(&action,"accepted");calldata_free(&action);
    QTest::qWait(100);
    auto* panel=main->findChild<QDockWidget*>(QString("hyperdsp.sound_pad.")+obs_source_get_uuid(source));
    auto* selector=panel?panel->findChild<QComboBox*>("hyperdspPadQuantize"):nullptr;
    check("native_selector",dock&&selector&&selector->count()==4);
    invoke("onStopClicked");QTest::qWait(150);
    check("stopped_rejects",!status(queued)&&!event(127));
    QMetaObject::invokeMethod(timeline,"onBpmChanged",Qt::DirectConnection,Q_ARG(double,120.0));
    QMetaObject::invokeMethod(timeline,"onEndTimeChanged",Qt::DirectConnection,Q_ARG(double,20.0));
    const double grids[]={0,125,500,2000};
    for(int division=1;division<=3;++division){
        clear();if(selector)selector->setCurrentIndex(division);else set("pad_quantize",division);start();
        mqr_musical_transport_v1 s{};
        bool running=read(s)&&status(queued);
        const auto now=os_gettime_ns();
        const double pos=s.position_ms+double(now-s.timestamp_ns)/1e6;
        const double grid=grids[division];
        const double target=(std::floor(pos/grid)+1)*grid;
        const auto expected=now+uint64_t(std::max(0.,target-pos)*1e6);
        bool accepted=event(127);status(queued);
        bool wasQueued=queued&1;
        for(int i=0;i<500&&!c.onset.load();++i)QTest::qWait(5);
        const auto onset=c.onset.load();
        double error=onset?(double(onset)-double(expected))/1e6:1e9;
        blog(LOG_INFO,"PAD_GRID_METRIC division=%d target=%.3f error_ms=%.3f",division,target,error);
        check(division==1?"sixteenth":division==2?"beat":"bar",running&&accepted&&wasQueued&&onset&&error>=-5&&error<60);
        QTest::qWait(150);check(division==1?"sixteenth_pcm":division==2?"beat_pcm":"bar_pcm",c.frames.load()>1000);
    }
    set("pad_quantize",3);
    clear();start();bool accepted=event(127);invoke("onStopClicked");QTest::qWait(2200);status(queued);
    check("stop_cancels",accepted&&!queued&&!c.frames.load());
    clear();start();accepted=event(127);std::this_thread::sleep_for(std::chrono::milliseconds(250));QTest::qWait(2100);status(queued);
    check("stale_cancels",accepted&&!queued&&!c.frames.load());
    clear();start();accepted=event(127);panic();QTest::qWait(2100);status(queued);
    check("panic_cancels",accepted&&!queued&&!c.frames.load());
    clear();set("pad_mode_0",1);start();accepted=event(127);bool released=event(0);QTest::qWait(2100);status(queued);
    check("gate_release_cancels",accepted&&released&&!queued&&!c.frames.load());
    clear();set("pad_mode_0",0);start();accepted=event(127);
    QMetaObject::invokeMethod(timeline,"onBpmChanged",Qt::DirectConnection,Q_ARG(double,150.0));
    QTest::qWait(2100);status(queued);check("tempo_edit_cancels",accepted&&!queued&&!c.frames.load());
    QMetaObject::invokeMethod(timeline,"onBpmChanged",Qt::DirectConnection,Q_ARG(double,120.0));
    clear();start();accepted=event(127);set("pad_bank",1);
    status(queued);bool bankHidden=!queued;set("pad_bank",0);status(queued);bool bankRetained=queued&1;
    QTest::qWait(2200);check("bank_preserves_queue",accepted&&bankHidden&&bankRetained&&c.frames.load()>1000);
    clear();start();accepted=event(127);set("pad_quantize",0);QTest::qWait(2100);status(queued);
    check("timing_change_cancels",accepted&&!queued&&!c.frames.load());set("pad_quantize",3);
    clear();start();accepted=event(127);
    QObject* scheduler=nullptr;for(auto* child:timeline->findChildren<QObject*>())if(QString(child->metaObject()->className())=="TimelineScheduler"){scheduler=child;break;}
    bool sought=scheduler&&QMetaObject::invokeMethod(scheduler,"seek",Qt::DirectConnection,Q_ARG(double,1100.0));
    QTest::qWait(1250);status(queued);check("large_seek_cancels",accepted&&sought&&!queued&&!c.frames.load());
    clear();set("pad_mode_0",3);start();accepted=event(127)&&event(127);QTest::qWait(2200);status(queued);
    check("queued_toggle_parity",accepted&&!queued&&!c.frames.load());
    invoke("onStopClicked");panic();set("pad_quantize",0);set("pad_mode_0",0);
    auto* loopSample=obs_data_create();
    obs_data_set_string(loopSample,"pad_0",(root+"/seam.wav").toUtf8().constData());
    obs_source_update(source,loopSample);obs_data_release(loopSample);
    auto readLoop=[&]{
        calldata_t d;calldata_init(&d);calldata_set_int(&d,"slot",0);
        proc_handler_call(proc,"hyperdsp_pad_loop_preview_v1",&d);
        const auto frames=calldata_int(&d,"frames");calldata_free(&d);return frames;
    };
    for(int i=0;i<100&&!readLoop();++i)QTest::qWait(20);
    const auto loopFrames=readLoop();
    auto* hit=panel?panel->findChild<QPushButton*>("hyperdspPad0"):nullptr;
    auto enabled=[&]{auto* s=obs_source_get_settings(source);bool v=obs_data_get_bool(s,"pad_loop_seam_0");obs_data_release(s);return v;};
    auto choose=[&](const QString& name,bool confirm){
        if(!hit)return false;
        bool visited=false;
        QTimer::singleShot(100,qApp,[&]{
            auto* menu=qobject_cast<QMenu*>(QApplication::activePopupWidget());
            if(!menu)return;
            for(auto* item:menu->actions())if(item->text().contains(name)){
                QTimer::singleShot(100,qApp,[&]{
                    auto* box=qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                    if(!box)return;
                    visited=name.contains("Restore")?box->text().contains("original sample"):
                        box->text().contains("Repeating duration:")&&box->text().contains(QString::number(loopFrames)+" frames");
                    if(visited&&!name.contains("Restore"))box->grab().save(root+"/loop-preview.png");
                    auto* button=box->button(confirm&&visited?QMessageBox::Yes:QMessageBox::Cancel);
                    if(button)button->click();else box->reject();
                });
                menu->setActiveAction(item);QTest::keyClick(menu,Qt::Key_Return);return;
            }
            menu->close();
        });
        QMetaObject::invokeMethod(hit,"customContextMenuRequested",Qt::DirectConnection,Q_ARG(QPoint,QPoint(5,5)));
        return visited;
    };
    check("loop_preview_cancel",loopFrames>0&&choose("Prepare crossfade loop",false)&&!enabled());
    check("loop_preview_confirm",choose("Prepare crossfade loop",true)&&enabled());
    for(int i=0;i<100&&!readLoop();++i)QTest::qWait(20);
    auto* loopSettings=obs_source_get_settings(source);
    check("loop_mode_saved",obs_data_get_int(loopSettings,"pad_mode_0")==3&&readLoop()==loopFrames);
    obs_data_release(loopSettings);
    check("loop_restore_cancel",choose("Restore original loop",false)&&enabled());
    check("loop_restore_confirm",choose("Restore original loop",true)&&!enabled());
    auto chooseRegion=[&](bool apply,bool exact=false){
        if(!hit)return false;
        bool edited=false,previewed=false;
        QTimer watcher;watcher.setInterval(25);
        int attempts=0;
        QObject::connect(&watcher,&QTimer::timeout,qApp,[&]{
            auto* modal=QApplication::activeModalWidget();
            if(auto* box=qobject_cast<QMessageBox*>(modal)){
                previewed=box->windowTitle()=="Apply loop region"&&
                    (exact?(box->text().contains("2 beats at 120.00 BPM")&&box->text().contains("48000 frames")):
                    (box->text().contains("25.0%")&&box->text().contains("75.0%")&&box->text().contains("35446 frames")));
                if(previewed)box->grab().save(root+(exact?"/beat-preview.png":"/region-preview.png"));
                watcher.stop();
                auto* button=box->button(apply&&previewed?QMessageBox::Yes:QMessageBox::Cancel);
                if(button)button->click();else box->reject();
            }else if(auto* editor=qobject_cast<QDialog*>(modal)){
                auto* a=editor->findChild<QDoubleSpinBox*>("padLoopRegionStart");
                auto* b=editor->findChild<QDoubleSpinBox*>("padLoopRegionEnd");
                auto* duration=editor->findChild<QSpinBox*>("padLoopRegionDuration");
                if(a&&b&&duration&&!edited){
                    if(exact){
                        auto* beats=editor->findChild<QSpinBox*>("padLoopRegionBeats");
                        auto* bpm=editor->findChild<QDoubleSpinBox*>("padLoopRegionBpm");
                        auto* clock=editor->findChild<QPushButton*>("padLoopRegionTimeline");
                        if(!beats||!bpm||!clock){editor->reject();return;}
                        beats->setValue(2);
                        if(!clock->isEnabled())return;
                        a->setValue(0);b->setValue(100);bpm->setValue(90);clock->click();
                        if(std::abs(bpm->value()-120)>.01||duration->isEnabled()){editor->reject();return;}
                    }else{a->setValue(25);b->setValue(75);duration->setValue(150);}
                    edited=true;editor->accept();
                }
            }
            if(++attempts>200){watcher.stop();if(auto* dialog=qobject_cast<QDialog*>(modal))dialog->reject();}
        });
        QTimer::singleShot(100,qApp,[&]{
            auto* menu=qobject_cast<QMenu*>(QApplication::activePopupWidget());if(!menu)return;
            for(auto* item:menu->actions())if(item->text().contains("Prepare loop region")){
                watcher.start();menu->setActiveAction(item);QTest::keyClick(menu,Qt::Key_Return);return;
            }
            menu->close();
        });
        QMetaObject::invokeMethod(hit,"customContextMenuRequested",Qt::DirectConnection,Q_ARG(QPoint,QPoint(5,5)));
        watcher.stop();return edited&&previewed;
    };
    auto regionSettings=[&](int start,int end,int duration){
        auto* d=obs_source_get_settings(source);
        bool ok=obs_data_get_int(d,"pad_start_0")==start&&obs_data_get_int(d,"pad_end_0")==end&&obs_data_get_int(d,"pad_stretch_0")==duration;
        obs_data_release(d);return ok;
    };
    check("region_preview_cancel",chooseRegion(false)&&!enabled()&&regionSettings(0,1000,100));
    check("region_preview_confirm",chooseRegion(true)&&enabled()&&regionSettings(250,750,150));
    for(int i=0;i<100&&!readLoop();++i)QTest::qWait(20);
    check("region_preview_period_matches",readLoop()==35446);
    check("region_restore_keeps_trim_and_duration",choose("Restore original loop",true)&&!enabled()&&regionSettings(250,750,150));
    auto beatSettings=[&](int beats){
        auto* d=obs_source_get_settings(source);
        bool ok=obs_data_get_int(d,"pad_loop_beats_0")==beats&&obs_data_get_int(d,"pad_loop_bpm100_0")==12000;
        obs_data_release(d);return ok;
    };
    check("beat_preview_cancel",chooseRegion(false,true)&&!enabled()&&beatSettings(0)&&regionSettings(250,750,150));
    check("beat_preview_confirm",chooseRegion(true,true)&&enabled()&&beatSettings(2));
    for(int i=0;i<100&&!readLoop();++i)QTest::qWait(20);
    check("beat_preview_period_matches",readLoop()==48000);
    check("beat_restore",choose("Restore original loop",true)&&!enabled()&&beatSettings(0));
    invoke("onStopClicked");panic();obs_source_remove_audio_capture_callback(source,Capture::read,&c);obs_source_remove(source);obs_source_release(source);QTest::qWait(200);finish();
}
void event(obs_frontend_event e,void*){if(e==OBS_FRONTEND_EVENT_FINISHED_LOADING)QTimer::singleShot(1800,qApp,run);}
}
bool obs_module_load(){obs_frontend_add_event_callback(event,nullptr);return true;}
void obs_module_unload(){obs_frontend_remove_event_callback(event,nullptr);}
