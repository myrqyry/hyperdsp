#include <QProcess>
#include <obs-module.h>
#include <QApplication>
#include <QDialog>
#include <QPushButton>
#include <QComboBox>
#include <QSpinBox>
#include <QDoubleSpinBox>
#include <QLineEdit>
#include <QLabel>
#include <QDir>
#include <QFile>
#include <QTabWidget>
#include <QCheckBox>
#include <QTemporaryDir>
#include <QPointer>
#include <atomic>
#include <cmath>
#include <cstdio>
#include "widget-events.hpp"
#include "framework/dsp/song_shape.hpp"
using namespace hyperdsp;
struct Capture {
    std::atomic<unsigned> frames{0};
    std::atomic<double> energy{0};
    static void callback(void* p,obs_source_t*,const audio_data* a,bool){
        auto& c=*static_cast<Capture*>(p);
        if(auto* l=reinterpret_cast<const float*>(a->data[0])){
            double e=0;for(unsigned i=0;i<a->frames;++i)e+=l[i]*l[i];
            c.energy.fetch_add(e);c.frames.fetch_add(a->frames);
        }
    }
};
int main(int argc,char** argv){
    QApplication app(argc,argv);WidgetEvents events;
    QTemporaryDir config;
    qputenv("HYPERDSP_CLAP_PRESET_ROOT",config.path().toUtf8()+"/clap-presets");
    if(argc!=3||!config.isValid()||!obs_startup("en-US",config.path().toUtf8().constData(),nullptr))return 1;
    obs_audio_info ai{};ai.samples_per_sec=48000;ai.speakers=SPEAKERS_STEREO;
    if(!obs_reset_audio(&ai))return 2;
    obs_module_t* module=nullptr;
    if(obs_open_module(&module,argv[1],argv[2])!=MODULE_SUCCESS||!obs_init_module(module))return 3;
    Song initial;
    initial.patterns[2][1][0]={48,90};
    for(unsigned t=1;t<song_tracks;++t)initial.tracks[t].volume=0;
    auto* settings=obs_data_create();
    obs_data_set_string(settings,"song",encode_song(initial).c_str());
    auto* source=obs_source_create("hyperdsp_sequencer","Shape fixture",settings,nullptr);
    obs_data_release(settings);if(!source)return 4;
    obs_set_output_source(1,source);obs_source_inc_active(source);obs_source_set_audio_active(source,true);obs_source_set_audio_mixers(source,1);
    auto read=[&]{Song song;auto* s=obs_source_get_settings(source);
        if(!decode_song(obs_data_get_string(s,"song"),song))std::abort();obs_data_release(s);return song;};
    auto* props=obs_source_properties(source);auto* open=obs_properties_get(props,"open_composer");
    if(open)obs_property_button_clicked(open,nullptr);obs_properties_destroy(props);events.qWait(120);
    QPointer<QDialog> dialog;
    for(auto* w:QApplication::topLevelWidgets())if(w->objectName()=="hyperdspSongComposer")dialog=qobject_cast<QDialog*>(w);
    bool ok=bool(dialog);
    if(dialog){
        auto* tabs=dialog->findChild<QTabWidget*>("songEditorTabs");
        auto* canvas=dialog->findChild<QWidget*>("songShapeCanvas");
        auto* track=dialog->findChild<QComboBox*>("songShapeTrack");
        auto* pattern=dialog->findChild<QComboBox*>("songShapePattern");
        auto* write=dialog->findChild<QPushButton*>("songShapeWrite");
        auto* clear=dialog->findChild<QPushButton*>("songShapeClear");
        auto* square=dialog->findChild<QPushButton*>("songShapeSquare");
        auto* reverse=dialog->findChild<QCheckBox*>("songShapeReverse");
        auto* pan=dialog->findChild<QCheckBox*>("songShapePan");
        auto* save=dialog->findChild<QPushButton*>("songSave");
        auto* play=dialog->findChild<QPushButton*>("songPlayPattern");
        auto* stop=dialog->findChild<QPushButton*>("songStop");
        ok=tabs&&canvas&&track&&pattern&&write&&clear&&square&&reverse&&pan&&save&&play&&stop;
        if(ok){
            auto* page=canvas->parentWidget();while(page&&tabs->indexOf(page)<0)page=page->parentWidget();
            ok=page!=nullptr;
            if(page)tabs->setCurrentWidget(page);
            events.qWait(40);pattern->setCurrentIndex(2);track->setCurrentIndex(0);
            canvas->setFocus();
            ok=ok&&canvas->focusPolicy()==Qt::StrongFocus;
            events.keyClick(canvas,Qt::Key_Insert);events.keyClick(canvas,Qt::Key_Left);
            events.keyClick(canvas,Qt::Key_Up);
            events.keyClick(canvas,Qt::Key_Insert);events.keyClick(canvas,Qt::Key_Right);
            events.keyClick(canvas,Qt::Key_Up);
            events.keyClick(canvas,Qt::Key_Insert);events.keyClick(canvas,Qt::Key_Down);
            ok=ok&&write->isEnabled();
            events.keyClick(canvas,Qt::Key_Delete);ok=ok&&!write->isEnabled();
            clear->click();
            square->click();ok=ok&&write->isEnabled()&&save->isEnabled();
            save->click();auto sketchOnly=read();
            ok=ok&&sketchOnly.patterns==initial.patterns&&sketchOnly.shapes[2][0].points.size()==4;
            auto* reload=dialog->findChild<QPushButton*>("songReload");
            clear->click();ok=ok&&!write->isEnabled();reload->click();ok=ok&&write->isEnabled();
            write->click();ok=ok&&read()==sketchOnly;
            auto* rack=dialog->findChild<QComboBox*>("songPattern");
            ok=ok&&rack&&rack->currentIndex()==2;
            save->click();auto generated=read();
            auto expected=shape_song_row({{.25,.25},{.75,.25},{.75,.75},{.25,.75}},{});
            ok=ok&&expected&&generated.patterns[2][0]==*expected&&generated.patterns[2][1]==initial.patterns[2][1];
            // Switch lanes and patterns; the canvas retains the sketch for each.
            track->setCurrentIndex(1);ok=ok&&!write->isEnabled();
            pattern->setCurrentIndex(3);track->setCurrentIndex(0);ok=ok&&!write->isEnabled();
            pattern->setCurrentIndex(2);ok=ok&&write->isEnabled();
            reverse->setChecked(true);write->click();
            save->click();auto reversed=read();
            ok=ok&&reversed.patterns[2][0][4].note==57&&reversed.shapes[2][0].settings.reverse;
            clear->click();ok=ok&&!write->isEnabled()&&read()==reversed;
            // Draw a fresh polygon using actual canvas mouse events.
            const auto size=canvas->size();const int side=std::min(size.width()-24,size.height()-58);
            const int x=(size.width()-side)/2,y=12;
            events.mouseClick(canvas,Qt::LeftButton,Qt::NoModifier,QPoint(x+side/4,y+side/4));
            events.mouseClick(canvas,Qt::LeftButton,Qt::NoModifier,QPoint(x+3*side/4,y+side/4));
            events.mouseClick(canvas,Qt::LeftButton,Qt::NoModifier,QPoint(x+side/2,y+3*side/4));
            ok=ok&&write->isEnabled();
            // Remove and re-add a vertex; the two-point sketch is not writable.
            events.mouseClick(canvas,Qt::RightButton,Qt::NoModifier,QPoint(x+side/2,y+3*side/4));
            ok=ok&&!write->isEnabled();
            events.mouseClick(canvas,Qt::LeftButton,Qt::NoModifier,QPoint(x+side/2,y+3*side/4));
            ok=ok&&write->isEnabled();
            // Move the polygon left by a quarter of its square, then map pan
            // explicitly. Pan remains draft-only until save/play.
            QPoint center(x+side/2,y+side/2);
            events.mousePress(canvas,Qt::LeftButton,Qt::ShiftModifier,center);
            events.mouseMove(canvas,center-QPoint(side/4,0));
            events.mouseRelease(canvas,Qt::LeftButton,Qt::ShiftModifier,center-QPoint(side/4,0));
            pan->setChecked(true);
            write->click();ok=ok&&read()==reversed;
            if(auto path=qgetenv("SHAPE_VISUAL_EVIDENCE");!path.isEmpty())dialog->grab().save(QString::fromLocal8Bit(path));
            play->click();
            Capture capture;obs_source_add_audio_capture_callback(source,Capture::callback,&capture);
            events.qWait(850);obs_source_remove_audio_capture_callback(source,Capture::callback,&capture);
            auto drawn=read();unsigned hits=0;for(auto step:drawn.patterns[2][0])hits+=step.note>=0;
            ok=ok&&hits==3&&drawn.shapes[2][0].points.size()==3&&drawn.shapes[2][0].pan&&drawn.tracks[0].pan==-50&&capture.frames>0&&capture.energy>0&&std::isfinite(capture.energy.load());
            stop->click();
#ifdef __linux__
            if(qEnvironmentVariableIsSet("HYPERDSP_CLAP_CATALOG")){
                auto* picker=dialog->findChild<QComboBox*>("songEngine0");
                auto* scan=dialog->findChild<QPushButton*>("songScanClap");
                auto* reloadClap=dialog->findChild<QPushButton*>("songReloadClap");
                const auto expectedName=qEnvironmentVariable("HYPERDSP_TEST_CLAP_NAME","Fixture synth")+" · CLAP";
                int index=picker?picker->findText(expectedName):-1;
                bool instrument=scan&&reloadClap&&index>=0;
                if(instrument){
                    picker->setCurrentIndex(index);
                    save->click();auto selected=read();
                    instrument=selected.tracks[0].engine==clap_engine_id&&selected.tracks[0].clap_id==picker->currentData(Qt::UserRole+1).toString().toStdString();
                    reload->click();
                    instrument=instrument&&picker->currentText()==expectedName;
                    auto* edit=dialog->findChild<QPushButton*>("songEditSample0");
                    if(expectedName.startsWith("Fixture")||qEnvironmentVariableIsSet("HYPERDSP_TEST_CLAP_PARAM")){
                        const unsigned paramId=qEnvironmentVariableIntValue("HYPERDSP_TEST_CLAP_PARAM")>0?unsigned(qEnvironmentVariableIntValue("HYPERDSP_TEST_CLAP_PARAM")):17;
                        const double target=qEnvironmentVariable("HYPERDSP_TEST_CLAP_VALUE","0.25").toDouble();
                        const QString control=QString("clapPatchParam%1").arg(paramId);
                        edit->click();events.qWait(60);
                        auto* patch=dialog->findChild<QDialog*>("songClapPatchEditor");
                        auto* gain=patch?patch->findChild<QDoubleSpinBox*>(control):nullptr;
                        auto* apply=patch?patch->findChild<QPushButton*>("clapPatchApply"):nullptr;
                        instrument=instrument&&gain&&apply;
                        if(gain&&apply){
                            gain->setValue(target);
                            auto* presetName=patch->findChild<QLineEdit*>("clapPresetName");
                            auto* presets=patch->findChild<QComboBox*>("clapPresetList");
                            auto* savePreset=patch->findChild<QPushButton*>("clapPresetSave");
                            auto* loadPreset=patch->findChild<QPushButton*>("clapPresetLoad");
                            instrument=instrument&&presetName&&presets&&savePreset&&loadPreset;
                            if(presetName&&presets&&savePreset&&loadPreset){
                                presetName->setText("Fixture patch");
                                savePreset->click();
                                instrument=instrument&&presets->count()==1&&read()==selected;
                                // Unrelated and malformed entries cannot appear in this picker.
                                QDir dir(config.path()+"/clap-presets");
                                auto files=dir.entryList({"*.json"},QDir::Files);
                                instrument=instrument&&files.size()==1;
                                QFile corrupt(dir.filePath("00000000000000000000000000000000.json"));
                                if(corrupt.open(QIODevice::WriteOnly)){corrupt.write("{\"version\":1,\"version\":1}");corrupt.close();}
                                else instrument=false;

                                gain->setValue(target==.5?.25:.5);
                                loadPreset->click();
                                instrument=instrument&&std::abs(gain->value()-target)<1e-8;
                            }
                            apply->click();events.qWait(60);
                            instrument=instrument&&read()==selected&&save->isEnabled();
                            save->click();selected=read();
                            instrument=instrument&&selected.tracks[0].clap_params==ClapPatch{{paramId,target}};
                            reload->click();
                            edit->click();events.qWait(60);
                            patch=dialog->findChild<QDialog*>("songClapPatchEditor");
                            gain=patch?patch->findChild<QDoubleSpinBox*>(control):nullptr;
                            instrument=instrument&&gain&&std::abs(gain->value()-target)<1e-8;
                            presets=patch?patch->findChild<QComboBox*>("clapPresetList"):nullptr;
                            instrument=instrument&&presets&&presets->count()==1;

                            if(patch){
                                auto* reset=patch->findChild<QPushButton*>("clapPatchReset");
                                instrument=instrument&&reset;
                                if(reset)reset->click();
                                patch->reject();
                            }
                            events.qWait(60);
                            instrument=instrument&&read()==selected;
                            // Freeze a fresh draft instance, not the running source.
                            edit->click();events.qWait(60);
                            patch=dialog->findChild<QDialog*>("songClapPatchEditor");
                            auto* freeze=patch?patch->findChild<QPushButton*>("clapStateCapture"):nullptr;
                            auto* stateStatus=patch?patch->findChild<QLabel*>("clapPatchStatus"):nullptr;
                            instrument=instrument&&freeze&&stateStatus;
                            if(freeze&&stateStatus){
                                auto* native=patch->findChild<QPushButton*>("clapNativeInstrumentEditor");
                                instrument=instrument&&native;
                                if(native&&qEnvironmentVariableIsSet("HYPERDSP_TEST_NATIVE_GUI")){
                                    native->click();
                                    int clicked=QProcess::execute("python3",{QString::fromUtf8(argv[2])+"/tests/click-clap-editor.py"});
                                    for(int i=0;i<250&&!patch->isEnabled();++i)events.qWait(20);
                                    bool gui=clicked==0&&patch->isEnabled()&&stateStatus->text().contains("Captured from native editor")&&read()==selected;
                                    patch->findChild<QPushButton*>("clapPatchApply")->click();events.qWait(60);
                                    gui=gui&&read()==selected;
                                    save->click();auto nativeSaved=read();
                                    double edited=0;
                                    auto state=nativeSaved.tracks[0].clap_state;
                                    if(state&&state->size()==sizeof(edited))std::memcpy(&edited,state->data(),sizeof(edited));
                                    gui=gui&&edited==.75&&nativeSaved.tracks[0].clap_params.empty();
                                    std::printf("INSTRUMENT_NATIVE_EDITOR_PASS=%d gain=%g\n",gui,edited);
                                    instrument=instrument&&gui;
                                    // Restore the prior numeric patch before exercising the
                                    // existing snapshot/preset tests.
                                    reload->click();edit->click();events.qWait(60);
                                    patch=dialog->findChild<QDialog*>("songClapPatchEditor");
                                    patch->findChild<QPushButton*>("clapPatchReset")->click();
                                    patch->findChild<QDoubleSpinBox*>(control)->setValue(target);
                                    patch->findChild<QPushButton*>("clapPatchApply")->click();events.qWait(60);save->click();selected=read();
                                    reload->click();edit->click();events.qWait(60);
                                    patch=dialog->findChild<QDialog*>("songClapPatchEditor");
                                    freeze=patch->findChild<QPushButton*>("clapStateCapture");
                                    stateStatus=patch->findChild<QLabel*>("clapPatchStatus");
                                }
                                freeze->click();
                                for(int i=0;i<150&&!patch->isEnabled();++i)events.qWait(20);
                                instrument=instrument&&patch->isEnabled()&&stateStatus->text().contains("Native snapshot");
                                auto* name=patch->findChild<QLineEdit*>("clapPresetName");
                                auto* saveNative=patch->findChild<QPushButton*>("clapPresetSave");
                                name->setText("Native snapshot fixture");saveNative->click();
                                auto* list=patch->findChild<QComboBox*>("clapPresetList");
                                instrument=instrument&&list->count()==2&&read()==selected;
                                auto* reset=patch->findChild<QPushButton*>("clapPatchReset");
                                reset->click();
                                patch->findChild<QPushButton*>("clapPresetLoad")->click();
                                instrument=instrument&&stateStatus->text().contains("Native snapshot");
                                patch->findChild<QPushButton*>("clapPatchApply")->click();events.qWait(60);
                                instrument=instrument&&read()==selected&&save->isEnabled();
                                save->click();selected=read();
                                instrument=instrument&&selected.tracks[0].clap_state.has_value()&&selected.tracks[0].clap_params.empty();
                                reload->click();edit->click();events.qWait(60);
                                patch=dialog->findChild<QDialog*>("songClapPatchEditor");
                                stateStatus=patch?patch->findChild<QLabel*>("clapPatchStatus"):nullptr;
                                instrument=instrument&&stateStatus&&stateStatus->text().contains("Native snapshot");
                                if(patch)patch->reject();events.qWait(60);
                            }else if(patch){patch->reject();events.qWait(60);}
                        }
                    }
                    events.qWait(200);
                    play->click();
                    Capture synth;obs_source_add_audio_capture_callback(source,Capture::callback,&synth);
                    events.qWait(850);obs_source_remove_audio_capture_callback(source,Capture::callback,&synth);
                    stop->click();
                    instrument=instrument&&synth.frames>0&&synth.energy>0&&std::isfinite(synth.energy.load());
                    std::printf("CLAP_SHAPE_OBS frames=%u energy=%g pass=%d\n",synth.frames.load(),synth.energy.load(),instrument);
                }
                ok=ok&&instrument;
            }
#endif
            std::printf("SHAPE_OBS generated=%d mouse_vertices=%u pan=%d audio_frames=%u energy=%g\n",ok,hits,drawn.tracks[0].pan,capture.frames.load(),capture.energy.load());
        }
        dialog->close();events.qWait(120);
    }
    obs_source_dec_active(source);obs_set_output_source(1,nullptr);obs_source_release(source);
    events.qWait(100);obs_shutdown();
    std::printf("SHAPE_OBS_PASS=%d\n",ok);return ok?0:5;
}
