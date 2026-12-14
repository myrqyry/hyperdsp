#include <obs-module.h>
#include <callback/calldata.h>
#include <graphics/graphics.h>
#include <graphics/vec4.h>
#include <QApplication>
#include <QDialog>
#include <QPushButton>
#include <QSpinBox>
#include <QComboBox>
#include <QLineEdit>
#include <QTemporaryDir>
#include <QFile>
#include <QListWidget>
#include <QCheckBox>
#include "ui/controls/curve_canvas.hpp"
#include "ui/controls/signal_diagram.hpp"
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
    QTemporaryDir patchLibraryRoot;
    if(!patchLibraryRoot.isValid())return 14;
    qputenv("HYPERDSP_CHIP_LIBRARY_ROOT",patchLibraryRoot.path().toUtf8());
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
    auto graphics=qgetenv("HYPERDSP_TEST_KEYBOARD_GRAPHICS");
    if(!graphics.isEmpty()){
        obs_video_info vi{};vi.graphics_module=graphics.constData();vi.fps_num=30;vi.fps_den=1;
        vi.base_width=vi.output_width=840;vi.base_height=vi.output_height=160;
        vi.output_format=VIDEO_FORMAT_RGBA;vi.colorspace=VIDEO_CS_SRGB;vi.range=VIDEO_RANGE_FULL;vi.scale_type=OBS_SCALE_BILINEAR;
        if(obs_reset_video(&vi)!=OBS_VIDEO_SUCCESS){obs_shutdown();return 15;}
    }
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
    {
        auto* config=obs_data_create();
        obs_data_set_string(config,"target_uuid",obs_source_get_uuid(source));
        obs_data_set_int(config,"octave",4);obs_data_set_int(config,"octaves",2);
        auto* visual=obs_source_create("hyperdsp_midi_keyboard","Visual keyboard fixture",config,nullptr);
        obs_data_release(config);
        bool keyboard=visual!=nullptr;
        if(visual){
            keyboard=keyboard&&obs_source_get_width(visual)==840&&obs_source_get_height(visual)==160;
            obs_source_inc_active(visual);
            if(!graphics.isEmpty())obs_set_output_source(0,visual);
            auto pixels=[&](){
                std::array<uint32_t,3> values{};obs_enter_graphics();
                auto* tex=gs_texrender_create(GS_RGBA,GS_ZS_NONE);
                auto* stage=gs_stagesurface_create(840,160,GS_RGBA);
                if(tex&&stage&&gs_texrender_begin(tex,840,160)){
                    vec4 clear{};gs_clear(GS_CLEAR_COLOR,&clear,0,0);gs_ortho(0,840,0,160,-100,100);
                    obs_source_video_render(visual);gs_texrender_end(tex);
                    gs_stage_texture(stage,gs_texrender_get_texture(tex));
                    uint8_t* data=nullptr;uint32_t stride=0;
                    if(gs_stagesurface_map(stage,&data,&stride)){
                        const int xs[]={20,60,80},ys[]={140,20,140};
                        for(int i=0;i<3;++i){const auto* p=data+ys[i]*stride+xs[i]*4;values[i]=uint32_t(p[0])|(uint32_t(p[1])<<8)|(uint32_t(p[2])<<16)|(uint32_t(p[3])<<24);}
                        gs_stagesurface_unmap(stage);
                    }
                }
                if(stage)gs_stagesurface_destroy(stage);if(tex)gs_texrender_destroy(tex);obs_leave_graphics();return values;
            };
            std::array<uint32_t,3> idle{};
            if(!graphics.isEmpty()){events.qWait(150);idle=pixels();keyboard=keyboard&&idle[0]==0xfff4f4f4&&idle[1]==0xff292929&&idle[2]==idle[0];}
            obs_mouse_event mouse{};mouse.x=20;mouse.y=140;
            obs_source_send_mouse_click(visual,&mouse,MOUSE_LEFT,false,1);
            auto sound=measure(300);
            calldata_t d;calldata_init(&d);
            bool found=proc_handler_call(obs_source_get_proc_handler(source),"hyperdsp_instrument_notes_v1",&d);
            auto notes=std::string(calldata_string(&d,"velocities")?calldata_string(&d,"velocities"):"");
            calldata_free(&d);
            keyboard=keyboard&&found&&notes.size()==256&&notes.substr(120,2)!="00"&&sound>.002;
            if(!graphics.isEmpty()){
                auto active=pixels();
                bool rendered=active[0]==0xffc58548&&active[1]==idle[1]&&active[2]==idle[2];
                std::printf("MIDI_KEYBOARD_PIXELS idle=%08x,%08x,%08x active=%08x,%08x,%08x pass=%d\n",idle[0],idle[1],idle[2],active[0],active[1],active[2],rendered);
                keyboard=keyboard&&rendered;
            }
            obs_source_send_focus(visual,false);events.qWait(150);
            auto quiet=measure(220);
            keyboard=keyboard&&quiet<.001;
            if(!graphics.isEmpty()){keyboard=keyboard&&pixels()==idle;obs_set_output_source(0,nullptr);}
            obs_source_dec_active(visual);obs_source_release(visual);
            std::printf("MIDI_KEYBOARD_SOURCE audio=%g release=%g pass=%d\n",sound,quiet,keyboard);
        }
        ok=ok&&keyboard;
    }
    if(dialog){
        auto* algorithm=dialog->findChild<QComboBox*>("visualFmAlgorithm");
        auto* apply=dialog->findChild<QPushButton*>("visualApply");
        auto* reload=dialog->findChild<QPushButton*>("visualReload");
        auto read=[&](const char* key){
            auto* data=obs_source_get_settings(source);auto v=obs_data_get_int(data,key);obs_data_release(data);return v;
        };
        ok=ok&&algorithm&&apply&&reload&&algorithm->isVisible()&&read("chip_fmalgorithm")==-1;
        if(algorithm&&apply&&reload){
            auto* diagram=dynamic_cast<hyperdsp::ui::SignalDiagram*>(dialog->findChild<QWidget*>("visualFmDiagram"));
            algorithm->setCurrentIndex(algorithm->findData(4));ok=ok&&read("chip_fmalgorithm")==-1;
            ok=ok&&diagram&&diagram->edges().size()==4;
            if(diagram){auto e=diagram->edges();ok=ok&&e[0].from==0&&e[0].to==1&&e[1].from==2&&e[1].to==3&&e[2].to==4&&e[3].to==4;}
            apply->click();ok=ok&&read("chip_fmalgorithm")==4;
            // An intervening native property edit must not be overwritten.
            algorithm->setCurrentIndex(algorithm->findData(6));
            auto* patch=obs_data_create();obs_data_set_int(patch,"chip_fmalgorithm",2);obs_source_update(source,patch);obs_data_release(patch);
            apply->click();ok=ok&&read("chip_fmalgorithm")==2;
            reload->click();ok=ok&&algorithm->currentData().toInt()==2;
        }
        auto* op=dialog->findChild<QComboBox*>("visualFmOperator");
        auto* level=dialog->findChild<QSpinBox*>("visualFmLevel");
        auto* ar=dialog->findChild<QSpinBox*>("visualFmAttack");
        auto* fb=dialog->findChild<QSpinBox*>("visualFmFeedback");
        auto* env=dynamic_cast<hyperdsp::ui::CurveCanvas*>(dialog->findChild<QWidget*>("visualFmEnvelope"));
        auto* routing=dynamic_cast<hyperdsp::ui::SignalDiagram*>(dialog->findChild<QWidget*>("visualFmDiagram"));
        ok=ok&&op&&level&&ar&&fb&&env&&routing;
        if(op&&level&&ar&&fb&&env&&routing&&apply&&reload){
            ok=ok&&op->count()==4&&ar->maximum()==31&&level->maximum()==127;
            // OPN/OPM logical node 2 maps to physical register slot 3.
            events.mouseClick(routing,Qt::LeftButton,Qt::NoModifier,routing->nodeCenter(1).toPoint());
            ok=ok&&op->currentData().toInt()==2&&routing->focusPolicy()==Qt::StrongFocus;
            events.keyClick(routing,Qt::Key_Right);ok=ok&&op->currentIndex()==2;
            events.keyClick(routing,Qt::Key_Left);ok=ok&&op->currentData().toInt()==2;
            level->setValue(23);fb->setValue(4);
            ok=ok&&read("chip_op3level")==-1&&read("chip_fmfeedback")==-1;
            auto pos=env->mapPoint(env->points().at(1)).toPoint();
            events.mousePress(env,Qt::LeftButton,Qt::NoModifier,pos);
            events.mouseMove(env,env->mapPoint(QPointF(.25,1)).toPoint());
            events.mouseRelease(env,Qt::LeftButton,Qt::NoModifier,env->mapPoint(QPointF(.25,1)).toPoint());
            ok=ok&&ar->value()<=2&&read("chip_op3attack")==-1&&env->focusPolicy()==Qt::StrongFocus;
            events.keyClick(env,Qt::Key_Left);ok=ok&&ar->value()>2&&read("chip_op3attack")==-1;
            events.keyClick(env,Qt::Key_Right);ok=ok&&ar->value()<=2;
            apply->click();ok=ok&&read("chip_op3level")==23&&read("chip_op2level")==-1&&read("chip_op3attack")<=2&&read("chip_fmfeedback")==4;
            level->setValue(41);auto* external=obs_data_create();obs_data_set_int(external,"chip_op3level",17);
            obs_source_update(source,external);obs_data_release(external);
            apply->click();ok=ok&&read("chip_op3level")==17;reload->click();ok=ok&&level->value()==17;
            auto* opl=obs_data_create();obs_data_set_int(opl,"engine",3);obs_source_update(source,opl);obs_data_release(opl);
            events.qWait(200);
            ok=ok&&op->count()==2&&level->maximum()==63&&ar->maximum()==15;
            op->setCurrentIndex(1);events.keyClick(routing,Qt::Key_Right);ok=ok&&op->currentIndex()==0;events.keyClick(routing,Qt::Key_Left);ok=ok&&op->currentIndex()==1;level->setValue(63);apply->click();ok=ok&&read("chip_op2level")==63;
            // Restore default overrides before the existing playback checks.
            auto* clear=obs_data_create();for(auto k:{"chip_op2level","chip_op3level","chip_op3attack","chip_fmfeedback"})obs_data_set_int(clear,k,-1);
            obs_source_update(source,clear);obs_data_release(clear);
            reload->click();
        }
        std::printf("FM_OPERATOR_EDITOR mapping/drag/conflict=%d\n",ok);
        auto* patch=obs_data_create();obs_data_set_int(patch,"engine",21);obs_data_set_int(patch,"chip_preset",7);obs_source_update(source,patch);obs_data_release(patch);
        events.qWait(200);
        auto* attack=dialog->findChild<QSpinBox*>("visualSidAttack");
        auto* curve=dynamic_cast<hyperdsp::ui::CurveCanvas*>(dialog->findChild<QWidget*>("visualEnvelope"));
        // CurveCanvas deliberately has no Q_OBJECT; find it by name via QWidget instead.
        ok=ok&&attack&&attack->isVisible()&&attack->value()==-1&&curve;
        if(attack&&apply&&reload&&curve){
            auto points=curve->points();ok=ok&&points.size()==5;
            attack->setValue(12);ok=ok&&read("chip_sidattack")==-1;
            apply->click();ok=ok&&read("chip_sidattack")==12;
            attack->setValue(-1);apply->click();ok=ok&&read("chip_sidattack")==-1;
            // Drag the attack point towards the right edge of its lane.
            auto pos=curve->mapPoint(curve->points().at(1)).toPoint();
            events.mousePress(curve,Qt::LeftButton,Qt::NoModifier,pos);
            events.mouseMove(curve,curve->mapPoint(QPointF(.25,1)).toPoint());
            events.mouseRelease(curve,Qt::LeftButton,Qt::NoModifier,curve->mapPoint(QPointF(.25,1)).toPoint());
            ok=ok&&attack->value()>=13&&read("chip_sidattack")==-1;
            apply->click();ok=ok&&read("chip_sidattack")>=13;
        }
        auto* wave=dialog->findChild<QComboBox*>("visualSidWave");
        auto* pulse=dialog->findChild<QSpinBox*>("visualSidPulse");
        auto* preview=dynamic_cast<hyperdsp::ui::CurveCanvas*>(dialog->findChild<QWidget*>("visualWaveform"));
        ok=ok&&wave&&pulse&&preview;
        if(wave&&pulse&&preview&&apply){
            wave->setCurrentIndex(wave->findData(4));pulse->setValue(1024);
            ok=ok&&preview->points().size()==4&&std::abs(preview->points()[1].x()-.25)<.00001&&read("chip_sidwave")==-1;
            apply->click();ok=ok&&read("chip_sidwave")==4&&read("chip_sidpulse")==1024;
            wave->setCurrentIndex(wave->findData(8));ok=ok&&preview->points().isEmpty()&&!pulse->isEnabled();
            reload->click();
        }
        // Draw actual writable wave RAM through the visual editor.
        patch=obs_data_create();obs_data_set_int(patch,"engine",19);obs_data_set_int(patch,"chip_preset",0);
        obs_data_set_bool(patch,"chip_mono",true);obs_source_update(source,patch);obs_data_release(patch);
        events.qWait(250);
        auto* waveCanvas=dialog->findChild<QWidget*>("visualWaveMemory");
        auto* flat=dialog->findChild<QPushButton*>("visualWaveFlat");
        auto* factory=dialog->findChild<QPushButton*>("visualWaveFactory");
        auto* sample=dialog->findChild<QSpinBox*>("visualWaveSample");
        auto readWave=[&](const char* key){auto* s=obs_source_get_settings(source);std::string v=obs_data_get_string(s,key);obs_data_release(s);return v;};
        ok=ok&&waveCanvas&&waveCanvas->isVisible()&&flat&&factory&&sample&&sample->maximum()==15;
        if(waveCanvas&&flat&&factory&&sample&&apply&&reload){
            flat->click();ok=ok&&readWave("chip_custom_gb").empty()&&waveCanvas->focusPolicy()==Qt::StrongFocus;
            events.keyClick(waveCanvas,Qt::Key_Up);ok=ok&&sample->value()==8&&readWave("chip_custom_gb").empty();
            events.keyClick(waveCanvas,Qt::Key_Down);ok=ok&&sample->value()==7;
            apply->click();ok=ok&&readWave("chip_custom_gb")==[](){std::string out;for(int i=0;i<32;++i)out+="07";return out;}();
            events.qWait(250);auto* key=dialog->findChild<QPushButton*>("pianoKey0");
            events.mousePress(key,Qt::LeftButton);events.qWait(250);double silent=measure(350);events.mouseRelease(key,Qt::LeftButton);
            events.mousePress(waveCanvas,Qt::LeftButton,Qt::NoModifier,QPoint(18,14));
            events.mouseMove(waveCanvas,QPoint(waveCanvas->width()/2,14));
            events.mouseRelease(waveCanvas,Qt::LeftButton,Qt::NoModifier,QPoint(waveCanvas->width()/2,14));
            auto prior=readWave("chip_custom_gb");apply->click();auto drawn=readWave("chip_custom_gb");
            ok=ok&&drawn!=prior&&drawn.size()==64;
            unsigned changedSamples=0;for(unsigned i=0;i+1<drawn.size();i+=2)if(drawn.substr(i,2)!=prior.substr(i,2))++changedSamples;
            ok=ok&&changedSamples>=10;
            std::printf("WAVE_EDITOR_DRAW changed=%u\n",changedSamples);
            events.qWait(250);events.mousePress(key,Qt::LeftButton);events.qWait(250);double audible=measure(350);events.mouseRelease(key,Qt::LeftButton);
            std::printf("WAVE_EDITOR_AUDIO flat=%g drawn=%g\n",silent,audible);
            ok=ok&&silent<.001&&audible>.003;
            sample->setValue(3);
            patch=obs_data_create();obs_data_set_string(patch,"chip_custom_gb",prior.c_str());obs_source_update(source,patch);obs_data_release(patch);
            apply->click();ok=ok&&readWave("chip_custom_gb")==prior;
            reload->click();factory->click();apply->click();ok=ok&&readWave("chip_custom_gb").empty();
            patch=obs_data_create();obs_data_set_int(patch,"chip_mono",false);obs_source_update(source,patch);obs_data_release(patch);
        }
        // Named wave recipes are shown without materializing an override.
        patch=obs_data_create();obs_data_set_int(patch,"engine",19);obs_data_set_int(patch,"chip_preset",10);
        obs_data_set_int(patch,"chip_wave",-1);obs_source_update(source,patch);obs_data_release(patch);
        events.qWait(250);
        auto* sampleIndex=dialog->findChild<QSpinBox*>("visualWaveIndex");
        if(sampleIndex&&sample&&apply&&factory){
            sampleIndex->setValue(0);
            bool waveOk=sample->value()==8&&readWave("chip_custom_gb").empty();
            sampleIndex->setValue(8);
            waveOk=waveOk&&sample->value()!=0&&sample->value()!=15&&readWave("chip_custom_gb").empty();
            factory->click();apply->click();
            waveOk=waveOk&&readWave("chip_custom_gb").empty();
            std::printf("FACTORY_WAVE_EDITOR pass=%d\n",waveOk);
            ok=ok&&waveOk;
        }else ok=false;
        // Restore fast FM for the established keyboard/audio checks.
        patch=obs_data_create();obs_data_set_int(patch,"engine",1);obs_data_set_int(patch,"chip_preset",0);obs_data_set_int(patch,"chip_fmalgorithm",-1);obs_source_update(source,patch);obs_data_release(patch);
        events.qWait(250);
        std::printf("VISUAL_EDITOR settings/drag/conflict=%d\n",ok);
        auto* key=dialog->findChild<QPushButton*>("pianoKey0");
        auto* octave=dialog->findChild<QSpinBox*>("keyboardOctave");
        ok=ok&&key&&octave&&key->isEnabled();
        if(key&&octave){
            events.mousePress(key,Qt::LeftButton);double held=measure(350);
            // Changing octave must release notes at their original pitch.
            octave->setValue(5);events.qWait(350);double quiet=measure(200);
            events.mouseRelease(key,Qt::LeftButton);
            events.mousePress(key,Qt::LeftButton);double higher=measure(350);
            events.mouseRelease(key,Qt::LeftButton);events.qWait(350);
            // Change the audible carrier of the sine preset via the UI,
            // then verify actual source audio (not only settings readback).
            if(op&&level&&apply){
                op->setCurrentIndex(3);level->setValue(127);apply->click();events.qWait(250);
                events.mousePress(key,Qt::LeftButton);double muted=measure(350);
                events.mouseRelease(key,Qt::LeftButton);
                level->setValue(-1);apply->click();events.qWait(250);
                events.mousePress(key,Qt::LeftButton);double restored=measure(350);events.mouseRelease(key,Qt::LeftButton);
                std::printf("FM_OPERATOR_AUDIO normal=%g attenuated=%g restored=%g\n",higher,muted,restored);
                ok=ok&&muted<higher*.05&&restored>higher*.8;
            }
            // Import via the real keyboard controls: filter, stage, apply,
            // and verify the resulting source settings and captured audio.
            QTemporaryDir bankDir;
            QFile bank(bankDir.filePath("original-test.opm"));
            const QByteArray row="LFO: 0 0 0 0 0\nCH: 64 0 7 0 0 120 0\nM1: 31 0 0 8 0 127 0 1 0 0 0\nC1: 31 0 0 8 0 127 0 2 0 0 0\nM2: 31 0 0 8 0 127 0 3 0 0 0\nC2: 31 0 3 8 0 8 1 1 2 0 0\n";
            bool imported=bankDir.isValid()&&bank.open(QIODevice::WriteOnly);
            if(imported){bank.write("@:0 First\n"+row+"@:1 Second\n"+row);bank.close();}
            auto* path=dialog->findChild<QLineEdit*>("visualImportPath");
            auto* filter=dialog->findChild<QLineEdit*>("visualImportFilter");
            auto* choices=dialog->findChild<QComboBox*>("visualImportChoices");
            auto* load=dialog->findChild<QPushButton*>("visualImportLoad");
            auto* stage=dialog->findChild<QPushButton*>("visualImportStage");
            imported=imported&&path&&filter&&choices&&load&&stage&&apply;
            if(imported){
                path->setText(bank.fileName());load->click();
                imported=choices->count()==2;filter->setText("second");
                imported=imported&&choices->count()==1;
                auto oldAlgorithm=read("chip_fmalgorithm");
                stage->click();imported=imported&&read("chip_fmalgorithm")==oldAlgorithm&&apply->isEnabled();
                apply->click();events.qWait(250);
                auto* saved=obs_source_get_settings(source);
                imported=imported&&read("chip_fmalgorithm")==7&&read("chip_op4detune")==2&&read("chip_op4ratescale")==1&&read("chip_op4decay2")==3&&
                    std::string(obs_data_get_string(saved,"chip_import_origin")).find("Second")!=std::string::npos;
                obs_data_release(saved);
                events.mousePress(key,Qt::LeftButton);double sound=measure(350);events.mouseRelease(key,Qt::LeftButton);
                imported=imported&&sound>.002;
                // A malformed file cannot change the live patch.
                QFile bad(bankDir.filePath("broken.tfi"));
                if(bad.open(QIODevice::WriteOnly)){bad.write("bad");bad.close();}
                path->setText(bad.fileName());filter->clear();load->click();
                imported=imported&&choices->count()==0&&!stage->isEnabled()&&read("chip_fmalgorithm")==7;
                auto* reset=dialog->findChild<QPushButton*>("visualImportReset");
                imported=imported&&reset;
                if(reset){
                    reset->click();imported=imported&&read("chip_fmalgorithm")==7&&apply->isEnabled();
                    apply->click();events.qWait(250);
                    auto* restoredSettings=obs_source_get_settings(source);
                    imported=imported&&read("chip_fmalgorithm")==-1&&read("chip_op4detune")==-1&&
                        std::string(obs_data_get_string(restoredSettings,"chip_import_origin")).empty();
                    obs_data_release(restoredSettings);
                }
                // Exercise VGM through the actual local file picker/load path.
                QByteArray log(64,0);log.replace(0,4,"Vgm ");
                auto put=[&](int pos,unsigned v){for(int j=0;j<4;++j)log[pos+j]=char(v>>(8*j));};
                put(8,0x150);put(0x2c,7670454);
                auto wr=[&](unsigned r,unsigned v){log.append(char(0x52));log.append(char(r));log.append(char(v));};
                for(unsigned slot=0;slot<4;++slot){
                    unsigned i=slot*4;wr(0x30+i,slot+1);wr(0x40+i,slot==3?8:127);
                    wr(0x50+i,31);wr(0x60+i,8);wr(0x70+i,3);wr(0x80+i,7);
                }
                wr(0xb0,7);wr(0xb4,0xc0);wr(0x28,0xf0);log.append(char(0x66));put(4,log.size()-4);
                QFile vgm(bankDir.filePath("synthetic-track.vgm"));
                bool vgmOk=vgm.open(QIODevice::WriteOnly);
                if(vgmOk){vgmOk=vgm.write(log)==log.size();vgm.close();}
                path->setText(vgm.fileName());filter->clear();load->click();
                vgmOk=vgmOk&&choices->count()==1&&stage->isEnabled();
                if(vgmOk){
                    stage->click();vgmOk=read("chip_fmalgorithm")==-1&&apply->isEnabled();
                    apply->click();events.qWait(200);
                    auto* vgmSettings=obs_source_get_settings(source);
                    vgmOk=vgmOk&&read("chip_fmalgorithm")==7&&
                        std::string(obs_data_get_string(vgmSettings,"chip_import_origin")).find("synthetic-track")!=std::string::npos;
                    obs_data_release(vgmSettings);
                    events.mousePress(key,Qt::LeftButton);auto vgmSound=measure(250);events.mouseRelease(key,Qt::LeftButton);
                    vgmOk=vgmOk&&vgmSound>.001;
                    std::printf("VGM_IMPORT_UI audio=%g pass=%d\n",vgmSound,vgmOk);
                    if(reset){reset->click();apply->click();events.qWait(200);}
                }
                imported=imported&&vgmOk;
                // Keep the existing duplicate-bank fixture isolated.
                if(!vgm.remove())imported=false;
                // Persist two equivalent recipes under separate origin labels.
                QFile second(bankDir.filePath("other-game.opm"));
                if(second.open(QIODevice::WriteOnly)){second.write("@:0 Third\n"+row);second.close();}
                auto* library=dialog->findChild<QPushButton*>("visualChipLibrary");
                bool lib=library!=nullptr;
                if(library){
                    library->click();events.qWait(30);
                    QPointer<QDialog> browser=dialog->findChild<QDialog*>("chipPatchLibrary");
                    lib=browser!=nullptr;
                    if(browser){
                        auto* libraryPath=browser->findChild<QLineEdit*>("chipLibraryPath");
                        auto* import=browser->findChild<QPushButton*>("chipLibraryImport");
                        auto* search=browser->findChild<QLineEdit*>("chipLibrarySearch");
                        auto* list=browser->findChild<QListWidget*>("chipLibraryList");
                        auto* favorite=browser->findChild<QPushButton*>("chipLibraryFavorite");
                        auto* select=browser->findChild<QPushButton*>("chipLibraryStage");
                        auto* only=browser->findChild<QCheckBox*>("chipLibraryFavoritesOnly");
                        lib=lib&&libraryPath&&import&&search&&list&&favorite&&select&&only;
                        if(lib){
                            auto* game=browser->findChild<QLineEdit*>("chipLibraryGame");
                            auto* category=browser->findChild<QLineEdit*>("chipLibraryCategory");
                            lib=lib&&game&&category;
                            if(game&&category){game->setText("Synthetic game");category->setText("Bass");}
                            libraryPath->setText(bankDir.path());import->click();
                            lib=lib&&list->count()==1;
                            search->setText("Third Bass");lib=lib&&list->count()==1;
                            list->setCurrentRow(0);favorite->click();only->setChecked(true);
                            lib=lib&&list->count()==1;
                            select->click();events.qWait(50);
                            lib=lib&&read("chip_fmalgorithm")==-1&&apply->isEnabled();
                            apply->click();events.qWait(250);
                            auto* persisted=obs_source_get_settings(source);
                            lib=lib&&read("chip_fmalgorithm")==7&&std::string(obs_data_get_string(persisted,"chip_import_origin")).find("Third")!=std::string::npos;
                            obs_data_release(persisted);
                        }
                        if(browser)browser->close();events.qWait(30);
                    }
                    library->click();events.qWait(30);
                    auto* reopened=dialog->findChild<QDialog*>("chipPatchLibrary");
                    if(reopened){
                        auto* list=reopened->findChild<QListWidget*>("chipLibraryList");
                        auto* only=reopened->findChild<QCheckBox*>("chipLibraryFavoritesOnly");
                        lib=lib&&list&&only;
                        if(list&&only){
                            only->setChecked(true);lib=lib&&list->count()==1;
                            auto* pathAgain=reopened->findChild<QLineEdit*>("chipLibraryPath");
                            auto* importAgain=reopened->findChild<QPushButton*>("chipLibraryImport");
                            auto* gameAgain=reopened->findChild<QLineEdit*>("chipLibraryGame");
                            auto* categoryAgain=reopened->findChild<QLineEdit*>("chipLibraryCategory");
                            lib=lib&&pathAgain&&importAgain&&gameAgain&&categoryAgain;
                            if(pathAgain&&importAgain&&gameAgain&&categoryAgain){
                                pathAgain->setText(bankDir.path());gameAgain->setText("Synthetic game");categoryAgain->setText("Bass");
                                importAgain->click();lib=lib&&list->count()==1;
                                // Import the VGM into the persistent library as well.
                                if(vgm.open(QIODevice::WriteOnly)){lib=lib&&vgm.write(log)==log.size();vgm.close();}else lib=false;
                                only->setChecked(false);
                                pathAgain->setText(vgm.fileName());importAgain->click();
                                auto* searchAgain=reopened->findChild<QLineEdit*>("chipLibrarySearch");
                                lib=lib&&list->count()==2&&searchAgain;
                                if(searchAgain){searchAgain->setText("synthetic-track");lib=lib&&list->count()==1;}
                                QFile index(patchLibraryRoot.filePath("patches-v1.json"));
                                if(index.open(QIODevice::ReadOnly)){
                                    auto before=index.readAll();index.close();
                                    lib=lib&&before.contains("other-game.opm")&&before.contains("original-test.opm")&&before.contains("Synthetic game")&&before.contains("synthetic-track.vgm");
                                    if(index.open(QIODevice::WriteOnly)){index.write("{broken");index.close();}else lib=false;
                                    importAgain->click();
                                    if(index.open(QIODevice::ReadOnly)){lib=lib&&index.readAll()=="{broken";index.close();}else lib=false;
                                }else lib=false;
                            }
                        }
                        reopened->close();events.qWait(30);
                    }else lib=false;
                }
                std::printf("CHIP_LIBRARY_UI pass=%d\n",lib);
                imported=imported&&lib;
                std::printf("CHIP_IMPORT_UI audio=%g pass=%d\n",sound,imported);
            }
            ok=ok&&imported;
            dialog->close();events.qWait(350);double closed=measure(200);
            std::printf("KEYBOARD held=%g octave_release=%g higher=%g close_release=%g\n",held,quiet,higher,closed);
            ok=ok&&held>.005&&higher>.005&&quiet<.001&&closed<.001;
        }else dialog->close();
    }
    events.qWait(20);obs_set_output_source(1,nullptr);obs_source_dec_active(source);obs_source_release(source);obs_data_release(settings);obs_shutdown();
    return ok?0:5;
}
