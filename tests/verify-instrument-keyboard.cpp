#include <obs-module.h>
#include <callback/calldata.h>
#include <QApplication>
#include <QDialog>
#include <QPushButton>
#include <QSpinBox>
#include <QPointer>
#include <atomic>
#include <vector>
#include <cmath>
#include <cstdio>
#include "widget-events.hpp"
#include "ui/controls/piano_keys.hpp"
struct Capture{
    std::atomic<unsigned> frames{0};
    std::atomic<double> energy{0};
    static void callback(void* p,obs_source_t*,const audio_data* a,bool){
        auto& c=*static_cast<Capture*>(p);double sum=0;
        if(auto* x=reinterpret_cast<const float*>(a->data[0]))for(unsigned i=0;i<a->frames;++i)sum+=x[i]*x[i];
        c.energy.fetch_add(sum);c.frames.fetch_add(a->frames);
    }
};
int main(int argc,char** argv){
    QApplication app(argc,argv);WidgetEvents events;
    // Reusable controls are independent of OBS source ownership.
    using hyperdsp::ui::PianoKeys;
    std::vector<int> actions;
    {
        PianoKeys keys(PianoKeys::Mode::Momentary,12);
        keys.setAction([&](unsigned n,bool on){actions.push_back(on?int(n)+1:-int(n)-1);return true;});
        keys.show();events.qWait(20);
        events.mousePress(keys.button(0),Qt::LeftButton);
        keys.releaseAll();events.mouseRelease(keys.button(0),Qt::LeftButton);
        if(actions!=std::vector<int>{1,-1})return 10;
        events.mousePress(keys.button(4),Qt::LeftButton);keys.hide();
        if(actions!=std::vector<int>{1,-1,5,-5})return 11;
    }
    {
        PianoKeys keys(PianoKeys::Mode::Toggle,12);
        keys.setAction([&](unsigned n,bool on){actions.push_back(on?int(n)+1:-int(n)-1);return true;});
        keys.show();events.mouseClick(keys.button(2),Qt::LeftButton);
        if(!keys.button(2)->isChecked()||actions.back()!=3)return 12;
        keys.releaseAll();if(!keys.button(2)->isChecked())return 13;
    }
    if(argc!=3||!obs_startup("en-US",nullptr,nullptr))return 1;
    obs_audio_info ai{};ai.samples_per_sec=48000;ai.speakers=SPEAKERS_STEREO;
    if(!obs_reset_audio(&ai))return 2;
    obs_module_t* module=nullptr;if(obs_open_module(&module,argv[1],argv[2])!=MODULE_SUCCESS||!obs_init_module(module))return 3;
    auto* settings=obs_data_create();obs_data_set_int(settings,"engine",1);obs_data_set_double(settings,"gain",.6);
    auto* source=obs_source_create("hyperdsp_midi_instrument","Keyboard fixture",settings,nullptr);
    if(!source)return 4;
    obs_set_output_source(1,source);obs_source_inc_active(source);obs_source_set_audio_active(source,true);obs_source_set_audio_mixers(source,1);
    bool ready=false;
    for(int i=0;i<200&&!ready;++i){calldata_t d;calldata_init(&d);proc_handler_call(obs_source_get_proc_handler(source),"hyperdsp_instrument_status_v1",&d);ready=calldata_bool(&d,"ready");calldata_free(&d);events.qWait(10);}
    bool ok=ready;
    auto* props=obs_source_properties(source);auto* open=obs_properties_get(props,"open_keyboard");
    ok=ok&&open;if(open){obs_property_button_clicked(open,nullptr);obs_property_button_clicked(open,nullptr);}
    obs_properties_destroy(props);events.qWait(160);
    QPointer<QDialog> dialog;int count=0;
    for(auto* w:QApplication::topLevelWidgets())if(w->objectName()=="hyperdspInstrumentKeyboard"){dialog=qobject_cast<QDialog*>(w);++count;}
    ok=ok&&dialog&&count==1;
    auto measure=[&](int ms){Capture c;obs_source_add_audio_capture_callback(source,Capture::callback,&c);events.qWait(ms);obs_source_remove_audio_capture_callback(source,Capture::callback,&c);if(!c.frames)ok=false;return std::sqrt(c.energy.load()/std::max(1u,c.frames.load()));};
    if(dialog){
        auto* key=dialog->findChild<QPushButton*>("pianoKey0");
        auto* octave=dialog->findChild<QSpinBox*>("keyboardOctave");
        ok=ok&&key&&octave&&key->isEnabled();
        if(key&&octave){
            events.mousePress(key,Qt::LeftButton);double held=measure(350);
            // Changing octave must release notes at their original pitch.
            octave->setValue(5);events.qWait(350);double quiet=measure(200);
            events.mouseRelease(key,Qt::LeftButton);
            events.mousePress(key,Qt::LeftButton);double higher=measure(350);
            dialog->close();events.qWait(350);double closed=measure(200);
            std::printf("KEYBOARD held=%g octave_release=%g higher=%g close_release=%g\n",held,quiet,higher,closed);
            ok=ok&&held>.005&&higher>.005&&quiet<.001&&closed<.001;
        }else dialog->close();
    }
    events.qWait(20);obs_set_output_source(1,nullptr);obs_source_dec_active(source);obs_source_release(source);obs_data_release(settings);obs_shutdown();
    return ok?0:5;
}
