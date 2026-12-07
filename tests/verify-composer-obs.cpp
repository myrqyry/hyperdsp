#include <obs-module.h>
#include <QApplication>
#include <QDialog>
#include <QPushButton>
#include <QSpinBox>
#include <QComboBox>
#include <QPointer>
#include <atomic>
#include <cmath>
#include <cstdio>
#include "widget-events.hpp"
#include "framework/dsp/song_composer.hpp"
using namespace hyperdsp;
struct Capture{
    std::atomic<unsigned> frames{0},invalid{0};
    std::atomic<double> energy{0};
    static void callback(void* p,obs_source_t*,const audio_data* a,bool){
        auto& c=*static_cast<Capture*>(p);double sum=0;
        if(auto* x=reinterpret_cast<const float*>(a->data[0]))for(unsigned i=0;i<a->frames;++i){
            if(!std::isfinite(x[i]))++c.invalid;else sum+=x[i]*x[i];
        }
        c.energy.fetch_add(sum);c.frames.fetch_add(a->frames);
    }
};
int main(int argc,char** argv){
    QApplication app(argc,argv);WidgetEvents events;
    if(argc!=3||!obs_startup("en-US",nullptr,nullptr))return 1;
    obs_audio_info ai{};ai.samples_per_sec=48000;ai.speakers=SPEAKERS_STEREO;
    if(!obs_reset_audio(&ai))return 2;
    obs_module_t* module=nullptr;if(obs_open_module(&module,argv[1],argv[2])!=MODULE_SUCCESS||!obs_init_module(module))return 3;
    auto* s=obs_data_create();
    auto* source=obs_source_create("hyperdsp_song_composer","Composer fixture",s,nullptr);if(!source)return 4;
    obs_set_output_source(1,source);obs_source_inc_active(source);obs_source_set_audio_active(source,true);obs_source_set_audio_mixers(source,1);
    auto* proc=obs_source_get_proc_handler(source);
    bool ok=true;
    auto status=[&](const char* key){
        calldata_t d;calldata_init(&d);bool called=proc_handler_call(proc,"hyperdsp_composer_status_v1",&d);
        int v=called?(std::string_view(key)=="ready"||std::string_view(key)=="playing"?int(calldata_bool(&d,key)):int(calldata_int(&d,key))):-1;
        calldata_free(&d);return v;
    };
    auto wait=[&](const char* key,int value){
        for(unsigned i=0;i<200;++i){if(status(key)==value)return true;events.qWait(10);}return false;
    };
    auto measure=[&](unsigned ms){Capture c;obs_source_add_audio_capture_callback(source,Capture::callback,&c);events.qWait(ms);obs_source_remove_audio_capture_callback(source,Capture::callback,&c);
        if(!c.frames||c.invalid)ok=false;return std::sqrt(c.energy.load()/std::max(1u,c.frames.load()));};
    auto read=[&](){Song data;auto* settings=obs_source_get_settings(source);ok=decode_song(obs_data_get_string(settings,"song"),data)&&ok;obs_data_release(settings);return data;};
    auto open=[&](){
        auto* props=obs_source_properties(source);auto* button=obs_properties_get(props,"open_composer");
        if(button){obs_property_button_clicked(button,nullptr);obs_property_button_clicked(button,nullptr);}obs_properties_destroy(props);
        events.qWait(100);QPointer<QDialog> dialog;unsigned count=0;
        for(auto* w:QApplication::topLevelWidgets())if(w->objectName()=="hyperdspSongComposer"){dialog=qobject_cast<QDialog*>(w);++count;}
        ok=ok&&count==1&&dialog;return dialog;
    };
    ok=wait("ready",1)&&ok;
    auto dialog=open();if(!dialog)return 5;
    auto btn=[&](const char* name){auto* b=dialog->findChild<QPushButton*>(name);if(!b)throw 5;return b;};
    auto spin=[&](const char* name){auto* b=dialog->findChild<QSpinBox*>(name);if(!b)throw 5;return b;};
    auto combo=[&](const char* name){auto* b=dialog->findChild<QComboBox*>(name);if(!b)throw 5;return b;};
    spin("songBpm")->setValue(240);spin("songBars")->setValue(2);
    // Pattern 1: multiple notes/lanes; pattern 2: a different note.
    spin("songNote")->setValue(60);btn("songStep0_0")->click();btn("songStep0_4")->click();btn("songStep0_8")->click();btn("songStep0_12")->click();
    spin("songNote")->setValue(48);btn("songStep2_0")->click();btn("songStep2_4")->click();btn("songStep2_8")->click();btn("songStep2_12")->click();
    btn("songCopyPattern")->click();combo("songPattern")->setCurrentIndex(2);btn("songPastePattern")->click();
    ok=ok&&btn("songStep0_0")->isChecked()&&btn("songStep2_4")->isChecked();
    btn("songClearPattern")->click();ok=ok&&!btn("songStep0_0")->isChecked();
    combo("songPattern")->setCurrentIndex(1);spin("songNote")->setValue(67);btn("songStep1_0")->click();btn("songStep1_4")->click();btn("songStep1_8")->click();btn("songStep1_12")->click();
    combo("songBar1")->setCurrentIndex(1);
    ok=ok&&read()==Song{};btn("songSave")->click();
    auto saved=read();ok=ok&&saved.bpm==240&&saved.bars==2&&saved.order[1]==1&&saved.patterns[0][0][0].note==60&&saved.patterns[0][2][4].note==48&&saved.patterns[1][1][8].note==67;
    combo("songPattern")->setCurrentIndex(0);btn("songPlayPattern")->click();ok=wait("playing",1)&&ok;
    double pattern=measure(600);ok=ok&&pattern>.002;
    btn("songStop")->click();ok=wait("playing",0)&&ok;events.qWait(200);double silence=measure(200);ok=ok&&silence<.00001;
    btn("songPlay")->click();ok=wait("playing",1)&&ok;
    double first=measure(600);ok=ok&&first>.002&&wait("bar",1);
    double second=measure(500);ok=ok&&second>.002&&wait("playing",0);
    events.qWait(150);double ended=measure(150);ok=ok&&ended<.00001;
    dialog->close();events.qWait(100);dialog=open();
    ok=ok&&dialog&&spin("songBpm")->value()==240&&btn("songStep0_0")->isChecked()&&combo("songBar1")->currentIndex()==1;
    // Refuse stale draft edits, even with a valid external composition.
    spin("songBpm")->setValue(180);auto external=saved;external.bpm=200;
    auto* patch=obs_data_create();auto encoded=encode_song(external);obs_data_set_string(patch,"song",encoded.c_str());obs_source_update(source,patch);obs_data_release(patch);
    btn("songSave")->click();ok=ok&&read()==external;btn("songReload")->click();ok=ok&&spin("songBpm")->value()==200;
    btn("songPlayPattern")->click();ok=wait("playing",1)&&ok;
    obs_source_dec_active(source);obs_set_output_source(1,nullptr);ok=wait("playing",0)&&ok;
    dialog->close();events.qWait(50);
    obs_source_release(source);obs_data_release(s);obs_shutdown();
    std::printf("COMPOSER_OBS pattern=%g stop=%g first=%g second=%g ended=%g pass=%d\n",pattern,silence,first,second,ended,ok);
    return ok?0:6;
}
