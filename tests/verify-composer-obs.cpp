#include <obs-module.h>
#include <QApplication>
#include <QDialog>
#include <QPushButton>
#include <QSpinBox>
#include <QDoubleSpinBox>
#include <QComboBox>
#include <QPointer>
#include <QTemporaryDir>
#include <QMimeData>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QUrl>
#include <QFile>
#include <QFileDialog>
#include <QMessageBox>
#include <QTimer>
#include <QDir>
#include <QLabel>
#include <QCheckBox>
#include <QTabWidget>
#include <QTableWidget>
#include <QSlider>
#include <QProgressBar>
#include <QImage>
#include "framework/dsp/song_midi_export.hpp"
#include "framework/dsp/song_wav_export.hpp"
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
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication app(argc,argv);WidgetEvents events;
    QTemporaryDir config;
    if(argc!=3||!config.isValid()||!obs_startup("en-US",config.path().toUtf8().constData(),nullptr))return 1;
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
    // Native piano roll edits the very same cells as the channel rack.
    auto* tabs=dialog->findChild<QTabWidget*>("songEditorTabs");
    auto* roll=dialog->findChild<QWidget*>("songPianoRoll");
    ok=tabs&&roll&&ok;
    if(tabs&&roll){
        tabs->setCurrentIndex(1);combo("songRollTrack")->setCurrentIndex(2);
        // The roll expands to the viewport width.
        int width=(roll->width()-54)/16;
        auto point=[width](int step,int pitch){return QPoint(54+width*step+10,(127-pitch)*18+9);};
        events.mouseClick(roll,Qt::LeftButton,Qt::NoModifier,point(1,64));
        spin("songRollLength")->setValue(12);spin("songRollVelocity")->setValue(91);
        events.mousePress(roll,Qt::LeftButton,Qt::NoModifier,point(1,64));
        events.mouseMove(roll,point(3,67));events.mouseRelease(roll,Qt::LeftButton,Qt::NoModifier,point(3,67));
        // Resize the right edge from three steps to four.
        QPoint edge(54+width*6-3,(127-67)*18+9);
        events.mousePress(roll,Qt::LeftButton,Qt::NoModifier,edge);
        events.mouseMove(roll,edge+QPoint(width,0));events.mouseRelease(roll,Qt::LeftButton,Qt::NoModifier,edge+QPoint(width,0));
        tabs->setCurrentIndex(0);
        ok=ok&&btn("songStep2_3")->isChecked()&&!btn("songStep2_1")->isChecked()&&read()==Song{};
        btn("songSave")->click();auto edited=read();
        ok=ok&&edited.patterns[0][2][3]==SongStep{67,91,16};
        tabs->setCurrentIndex(1);
        events.mouseClick(roll,Qt::RightButton,Qt::NoModifier,point(3,67));
        tabs->setCurrentIndex(0);btn("songSave")->click();
        ok=ok&&read().patterns[0][2][3].note==-1;
        std::printf("COMPOSER_ROLL draw/move/resize/delete/save=%d\n",ok);
        tabs->setCurrentIndex(1);
        combo("songRollTrack")->setCurrentIndex(2);
        events.mouseClick(roll,Qt::LeftButton,Qt::NoModifier,point(1,60));
        combo("songRollChord")->setCurrentIndex(int(SongChord::Major));
        spin("songSwing")->setValue(100);
        btn("songSave")->click();auto harmony=read();
        ok=harmony.swing==100&&harmony.patterns[0][2][1].chord==SongChord::Major&&ok;
        btn("songPlayPattern")->click();ok=wait("playing",1)&&ok;
        double chordAudio=measure(1200);
        btn("songStop")->click();ok=wait("playing",0)&&chordAudio>.001&&ok;
        std::printf("COMPOSER_CHORD_UI swing/chord/playback=%d rms=%g\n",ok,chordAudio);
        tabs->setCurrentIndex(0);

        // Restore the original empty state expected by the existing fixture.
        auto* reset=obs_data_create();auto empty=encode_song(Song{});
        obs_data_set_string(reset,"song",empty.c_str());obs_source_update(source,reset);obs_data_release(reset);
        btn("songReload")->click();spin("songBpm")->setValue(240);spin("songBars")->setValue(2);
        spin("songVelocity")->setValue(100);
    }
    // Pattern 1: multiple notes/lanes; pattern 2: a different note.
    spin("songNote")->setValue(60);btn("songStep0_0")->click();btn("songStep0_4")->click();btn("songStep0_8")->click();btn("songStep0_12")->click();
    spin("songNote")->setValue(48);btn("songStep2_0")->click();btn("songStep2_4")->click();btn("songStep2_8")->click();btn("songStep2_12")->click();
    btn("songCopyPattern")->click();combo("songPattern")->setCurrentIndex(2);btn("songPastePattern")->click();
    ok=ok&&btn("songStep0_0")->isChecked()&&btn("songStep2_4")->isChecked();
    btn("songClearPattern")->click();ok=ok&&!btn("songStep0_0")->isChecked();
    // Generate into only the selected draft lane, then clear the temporary pattern.
    btn("songStep2_0")->click();
    combo("songRhythmTrack")->setCurrentIndex(1);
    spin("songRhythmHits")->setValue(5);spin("songRhythmRotation")->setValue(2);
    spin("songNote")->setValue(64);spin("songVelocity")->setValue(91);
    btn("songGenerateRhythm")->click();
    for(unsigned i=0;i<song_steps;++i){
        bool hit=i==2||i==6||i==9||i==12||i==15;
        ok=ok&&btn(qPrintable(QString("songStep1_%1").arg(i)))->isChecked()==hit;
    }
    ok=ok&&btn("songStep2_0")->isChecked()&&!btn("songStep0_0")->isChecked()&&read()==Song{};
    btn("songSave")->click();
    auto generated=read();
    for(unsigned i=0;i<song_steps;++i){
        bool hit=i==2||i==6||i==9||i==12||i==15;
        ok=ok&&(generated.patterns[2][1][i].note>=0)==hit;
        if(hit)ok=ok&&generated.patterns[2][1][i]==SongStep{64,91};
    }
    // Only the generated track can produce sound in this temporary pattern.
    spin("songLevel2")->setValue(0);
    btn("songPlayPattern")->click();ok=wait("playing",1)&&ok;
    double generatedAudio=measure(600);ok=ok&&generatedAudio>.002;
    btn("songStop")->click();ok=wait("playing",0)&&ok;
    // Empty playing loop -> notes -> empty loop, without pressing Play again.
    btn("songClearPattern")->click();btn("songPlayPattern")->click();
    ok=wait("playing",1)&&ok;events.qWait(150);ok=ok&&measure(150)<.00001;
    spin("songRhythmHits")->setValue(16);btn("songGenerateRhythm")->click();btn("songSave")->click();
    events.qWait(150);ok=ok&&status("playing")==1&&status("ready")==1;
    double liveAudio=measure(350);ok=ok&&liveAudio>.002&&status("playing")==1;
    btn("songClearPattern")->click();btn("songSave")->click();events.qWait(350);
    double liveSilence=measure(150);ok=ok&&liveSilence<.00001&&status("playing")==1;
    std::printf("COMPOSER_LIVE_OBS edited=%g cleared=%g playing=%d\n",liveAudio,liveSilence,status("playing"));
    btn("songStop")->click();ok=wait("playing",0)&&ok;
    spin("songLevel2")->setValue(65);
    generated=read();
    std::printf("COMPOSER_EUCLIDEAN_OBS generated audio=%g\n",generatedAudio);
    btn("songClearPattern")->click();
    spin("songVelocity")->setValue(100);
    combo("songPattern")->setCurrentIndex(1);spin("songNote")->setValue(67);btn("songStep1_0")->click();btn("songStep1_4")->click();btn("songStep1_8")->click();btn("songStep1_12")->click();
    auto* playlist=dialog->findChild<QTableWidget*>("songPlaylist");
    ok=playlist&&ok;
    if(playlist){
        events.mouseClick(playlist->viewport(),Qt::LeftButton,Qt::NoModifier,playlist->visualItemRect(playlist->item(1,1)).center());
        ok=combo("songBar1")->currentIndex()==1&&playlist->item(1,1)->text()=="P2"&&playlist->item(0,1)->text().isEmpty()&&ok;
        events.mouseClick(playlist->viewport(),Qt::LeftButton,Qt::NoModifier,playlist->visualItemRect(playlist->item(3,1)).center());
        ok=combo("songBar1")->currentIndex()==3&&ok;
        combo("songBar1")->setCurrentIndex(1);
        ok=playlist->item(1,1)->text()=="P2"&&playlist->item(3,1)->text().isEmpty()&&ok;
    }else combo("songBar1")->setCurrentIndex(1);
    std::printf("COMPOSER_PLAYLIST graphic assignment/synchronized bar editor=%d\n",ok);
    // Export the unsaved draft through the real file dialog and atomic writer.
    QTemporaryDir exportDir;auto midiPath=exportDir.filePath("song.mid");
    auto beforeExport=read();
    QTimer exportTimer;unsigned ticks=0;bool selected=false,confirmed=false;
    QObject::connect(&exportTimer,&QTimer::timeout,[&]{
        ++ticks;
        for(auto* widget:QApplication::topLevelWidgets()){
            if(auto* file=qobject_cast<QFileDialog*>(widget);file&&file->isVisible()&&!selected){
                selected=true;file->selectFile(midiPath);QMetaObject::invokeMethod(file,"accept",Qt::QueuedConnection);
            }
            if(auto* box=qobject_cast<QMessageBox*>(widget);box&&box->isVisible()){
                confirmed=box->icon()==QMessageBox::Information;box->accept();
            }
        }
        if(ticks>100)if(auto* modal=qobject_cast<QDialog*>(QApplication::activeModalWidget()))modal->reject();
    });
    exportTimer.start(20);btn("songExportMidi")->click();exportTimer.stop();
    QFile midiFile(midiPath);bool opened=midiFile.open(QIODevice::ReadOnly);
    std::printf("COMPOSER_EXPORT_UI before=%d file=%d entries=%s\n",ok,opened,qPrintable(QDir(exportDir.path()).entryList(QDir::Files).join(",")));
    ok=ok&&selected&&confirmed&&opened;
    auto midiBytes=midiFile.readAll();midiFile.close();
    ok=ok&&read()==beforeExport&&status("playing")==0;
    std::printf("COMPOSER_EXPORT_UI selected=%d confirmed=%d bytes=%lld\n",selected,confirmed,static_cast<long long>(midiBytes.size()));

    auto wavPath=exportDir.filePath("song.wav");
    selected=false;confirmed=false;ticks=0;
    QTimer wavDialog;
    QObject::connect(&wavDialog,&QTimer::timeout,[&]{
        for(auto* widget:QApplication::topLevelWidgets()){
            if(auto* file=qobject_cast<QFileDialog*>(widget);file&&file->isVisible()&&!selected){
                selected=true;file->selectFile(wavPath);QMetaObject::invokeMethod(file,"accept",Qt::QueuedConnection);
            }
            if(auto* box=qobject_cast<QMessageBox*>(widget);box&&box->isVisible()){
                confirmed=box->icon()==QMessageBox::Information;box->accept();
            }
        }
        if(++ticks>100)if(auto* modal=qobject_cast<QDialog*>(QApplication::activeModalWidget()))modal->reject();
    });
    wavDialog.start(20);btn("songExportWav")->click();
    for(unsigned i=0;i<200&&!confirmed;++i)events.qWait(10);
    wavDialog.stop();
    QFile wavFile(wavPath);bool wavOpened=wavFile.open(QIODevice::ReadOnly);
    auto wavBytes=wavFile.readAll();wavFile.close();
    ok=selected&&confirmed&&wavOpened&&read()==beforeExport&&status("playing")==0&&ok;
    std::printf("COMPOSER_WAV_UI selected=%d confirmed=%d bytes=%lld\n",selected,confirmed,static_cast<long long>(wavBytes.size()));
    // Missing helper is a normal, visible state. Test the real helper
    // separately when a pinned binary is supplied by the test operator.
    btn("songAnalyze")->click();events.qWait(100);
    auto* analysis=dialog->findChild<QDialog*>("songAnalysis");
    auto* analysisStatus=dialog->findChild<QLabel*>("songAnalysisStatus");
    ok=analysis&&analysisStatus&&analysisStatus->text().contains("not installed")&&ok;
    if(analysis)analysis->close();events.qWait(30);
    auto helper=qEnvironmentVariable("HYPERDSP_TEST_SONGSEE");
    if(!helper.isEmpty()){
        QString target=config.filePath("hyperdsp/tools/songsee");
#ifdef _WIN32
        target+=".exe";
#endif
        QDir().mkpath(QFileInfo(target).absolutePath());
        ok=QFile::copy(helper,target)&&QFile::setPermissions(target,QFileDevice::ReadOwner|QFileDevice::WriteOwner|QFileDevice::ExeOwner)&&ok;
        btn("songAnalyze")->click();events.qWait(100);
        analysis=dialog->findChild<QDialog*>("songAnalysis");
        auto* image=dialog->findChild<QLabel*>("songAnalysisImage");
        analysisStatus=dialog->findChild<QLabel*>("songAnalysisStatus");
        for(int i=0;i<500&&image&&image->pixmap().isNull();++i)events.qWait(10);
        bool visible=image&&!image->pixmap().isNull()&&image->pixmap().size()==QSize(1200,900);
        std::printf("COMPOSER_ANALYSIS image=%d status=%s\n",visible,analysisStatus?qPrintable(analysisStatus->text()):"missing");
        ok=visible&&analysis&&analysisStatus&&analysisStatus->text().contains("Complete")&&read()==beforeExport&&status("playing")==0&&ok;
        if(visible&&analysis){
            auto overview=image->pixmap().toImage();
            auto* modes=analysis->findChild<QComboBox*>("songAnalysisMode");
            auto* run=analysis->findChild<QPushButton*>("songAnalysisRun");
            auto* cancel=analysis->findChild<QPushButton*>("songAnalysisCancel");
            ok=modes&&run&&cancel&&modes->count()==10&&ok;
            if(modes&&run&&cancel){
                modes->setCurrentIndex(modes->findData("chroma"));run->click();
                for(int i=0;i<500&&image->pixmap().isNull();++i)events.qWait(10);
                ok=!image->pixmap().isNull()&&image->pixmap().toImage()!=overview&&ok;
                modes->setCurrentIndex(0);run->click();cancel->click();
                for(int i=0;i<500&&!run->isEnabled();++i)events.qWait(10);
                ok=run->isEnabled()&&analysisStatus->text()=="Canceled"&&image->pixmap().isNull()&&ok;
                std::printf("COMPOSER_ANALYSIS modes/cancel=%d\n",ok);
            }
        }
        if(analysis)analysis->close();events.qWait(30);
    }
    ok=ok&&read()==generated;btn("songSave")->click();
    auto saved=read();std::string expectedWav;
    bool rendered=render_song_wav(saved,48000,[&](std::string_view b){expectedWav+=b;return true;},[](uint64_t,uint64_t){return true;});
    ok=rendered&&wavBytes.toStdString()==expectedWav&&ok;
    ok=ok&&midiBytes.toStdString()==encode_song_midi(saved);ok=ok&&saved.bpm==240&&saved.bars==2&&saved.order[1]==1&&saved.patterns[0][0][0].note==60&&saved.patterns[0][2][4].note==48&&saved.patterns[1][1][8].note==67;
    combo("songPattern")->setCurrentIndex(0);btn("songPlayPattern")->click();ok=wait("playing",1)&&ok;
    double pattern=measure(600);ok=ok&&pattern>.002;
    auto* mixerTabs=dialog->findChild<QTabWidget*>("songEditorTabs");
    auto* fader=dialog->findChild<QSlider*>("songMixerVolume0");
    auto* pan=dialog->findChild<QSpinBox*>("songMixerPan0");
    auto* mute=dialog->findChild<QPushButton*>("songMixerMute0");
    auto* solo=dialog->findChild<QPushButton*>("songMixerSolo0");
    auto* meter=dialog->findChild<QProgressBar*>("songMixerMeter0L");
    ok=mixerTabs&&fader&&pan&&mute&&solo&&meter&&ok;
    if(fader&&pan&&mute&&solo&&meter){
        mixerTabs->setCurrentIndex(2);events.qWait(160);
        ok=meter->value()>0&&ok;
        // A pending note draft must not be saved by a mixer edit.
        mixerTabs->setCurrentIndex(0);btn("songStep0_1")->click();mixerTabs->setCurrentIndex(2);
        pan->setValue(-100);fader->setValue(35);solo->click();
        events.qWait(180);auto applied=read();
        ok=applied.tracks[0].pan==-100&&applied.tracks[0].volume==35&&applied.tracks[0].solo&&applied.patterns==saved.patterns&&status("playing")==1&&ok;
        mute->click();events.qWait(200);double muted=measure(180);
        ok=muted<.00001&&status("playing")==1&&read().tracks[0].mute&&ok;
        mute->click();events.qWait(180);double restored=measure(350);ok=restored>.001&&status("playing")==1&&ok;
        solo->click();pan->setValue(0);fader->setValue(int(saved.tracks[0].volume));
        mixerTabs->setCurrentIndex(0);btn("songStep0_1")->click();
        ok=read()==saved&&ok;
        std::printf("COMPOSER_MIX_UI live=%d muted=%g restored=%g\n",ok,muted,restored);
    }

    btn("songStop")->click();ok=wait("playing",0)&&ok;events.qWait(200);double silence=measure(200);ok=ok&&silence<.00001;
    btn("songPlay")->click();ok=wait("playing",1)&&ok;
    double first=measure(600);ok=wait("bar",1)&&first>.002&&ok;
    double second=measure(500);ok=wait("playing",0)&&second>.002&&ok;
    events.qWait(150);double ended=measure(150);ok=ok&&ended<.00001;
    dialog->close();events.qWait(100);dialog=open();
    ok=ok&&dialog&&spin("songBpm")->value()==240&&btn("songStep0_0")->isChecked()&&combo("songBar1")->currentIndex()==1;
    // Refuse stale draft edits, even with a valid external composition.
    spin("songBpm")->setValue(180);auto external=saved;external.bpm=200;
    auto* patch=obs_data_create();auto encoded=encode_song(external);obs_data_set_string(patch,"song",encoded.c_str());obs_source_update(source,patch);obs_data_release(patch);
    btn("songSave")->click();ok=ok&&read()==external;btn("songReload")->click();ok=ok&&spin("songBpm")->value()==200;
    btn("songPlayPattern")->click();ok=wait("playing",1)&&ok;
    btn("songStop")->click();ok=wait("playing",0)&&ok;
    QTemporaryDir temp;auto path=temp.filePath("drum.wav");
    {QFile f(path);if(!f.open(QIODevice::WriteOnly))return 7;
     QByteArray b;auto put=[&](uint32_t n,unsigned k){for(unsigned i=0;i<k;++i)b.append(char(n>>(8*i)));};
     b.append("RIFF");put(36+12000,4);b.append("WAVEfmt ");put(16,4);put(1,2);put(1,2);put(48000,4);put(48000,4);put(1,2);put(8,2);b.append("data");put(12000,4);
     for(unsigned i=0;i<12000;++i)b.append(char(128+int(60*std::sin(6.283185307179586*330*i/48000))));
     if(f.write(b)!=b.size())return 8;}
    auto* drop=btn("songSample0");QMimeData mime;mime.setUrls({QUrl::fromLocalFile(path)});
    QDragEnterEvent enter(QPoint(5,5),Qt::CopyAction,&mime,Qt::LeftButton,Qt::NoModifier);
    QApplication::sendEvent(drop,&enter);
    QDropEvent event(QPointF(5,5),Qt::CopyAction,&mime,Qt::LeftButton,Qt::NoModifier);QApplication::sendEvent(drop,&event);
    ok=ok&&enter.isAccepted()&&event.isAccepted()&&combo("songEngine0")->currentData().toUInt()==sample_engine_id;
    auto* editSample=dialog->findChild<QPushButton*>("songEditSample0");
    ok=editSample&&editSample->isEnabled()&&ok;
    if(editSample){
        editSample->click();events.qWait(100);
        auto* editor=dialog->findChild<QDialog*>("songSamplerEditor");
        if(!editor)return 9;
        auto* wave=editor->findChild<QWidget*>("songSampleWaveform");
        auto* info=editor->findChild<QLabel*>("songSampleInfo");
        auto* pitch=editor->findChild<QCheckBox*>("songSamplePitched");
        auto* start=editor->findChild<QDoubleSpinBox*>("songSampleStart");
        auto* end=editor->findChild<QDoubleSpinBox*>("songSampleEnd");
        auto* reverse=editor->findChild<QCheckBox*>("songSampleReverse");
        auto* tune=editor->findChild<QSpinBox*>("songSampleTune");
        auto* duration=editor->findChild<QSpinBox*>("songSampleDuration");
        auto* apply=editor->findChild<QPushButton*>("songSampleApply");
        if(!wave||!info||!pitch||!start||!end||!reverse||!tune||!duration||!apply)return 10;
        for(unsigned i=0;i<200&&!info->text().contains("seconds");++i)events.qWait(10);
        ok=info->text().contains("seconds")&&ok;
        // Move trim marker using the actual painted control.
        events.mousePress(wave,Qt::LeftButton,Qt::NoModifier,QPoint(12,wave->height()/2));
        events.mouseMove(wave,QPoint(12+(wave->width()-24)/4,wave->height()/2));
        events.mouseRelease(wave,Qt::LeftButton,Qt::NoModifier,QPoint(12+(wave->width()-24)/4,wave->height()/2));
        ok=start->value()>=24&&start->value()<=26&&start->decimals()==1&&start->singleStep()==.1&&start->suffix()==" %"&&ok;
        auto oldTrim=start->value();
        ok=ok&&wave->focusPolicy()==Qt::StrongFocus;
        events.keyClick(wave,Qt::Key_Right);ok=ok&&std::abs(start->value()-oldTrim-.1)<.0001;
        events.keyClick(wave,Qt::Key_Period);events.keyClick(wave,Qt::Key_Left);ok=ok&&std::abs(end->value()-99.9)<.0001;
        start->setValue(10);end->setValue(90);pitch->setChecked(true);reverse->setChecked(true);tune->setValue(0);duration->setValue(150);
        auto before=read();apply->click();events.qWait(50);
        ok=read()==before&&ok; // editor Apply changes the draft, not the source
        btn("songSave")->click();auto shaped=read().tracks[0].sample;
        ok=shaped.start==100&&shaped.end==900&&shaped.pitched&&shaped.reverse&&shaped.duration==150&&ok;
        std::printf("COMPOSER_SAMPLER_UI waveform/trim/draft=%d\n",ok);
    }
    // Isolate the sample from the existing FM layer.
    dialog->findChild<QSpinBox*>("songLevel2")->setValue(0);
    btn("songPlayPattern")->click();ok=wait("playing",1)&&ok;
    auto sample=read();ok=ok&&sample.tracks[0].engine==sample_engine_id&&sample.tracks[0].sample_path==path.toStdString();
    double sampleAudio=measure(500);ok=ok&&sampleAudio>.01;
    btn("songStop")->click();ok=wait("playing",0)&&ok;events.qWait(150);ok=ok&&measure(150)<.00001;
    // Missing sample fails closed; restoring the same file and pressing play retries.
    auto missing=sample;missing.tracks[0].sample_path=path.toStdString()+".missing";
    patch=obs_data_create();encoded=encode_song(missing);obs_data_set_string(patch,"song",encoded.c_str());obs_source_update(source,patch);obs_data_release(patch);
    ok=wait("ready",0)&&ok;events.qWait(200);ok=ok&&status("playing")==0;
    btn("songReload")->click();ok=QFile::copy(path,path+".missing")&&ok;
    btn("songPlayPattern")->click();ok=wait("playing",1)&&ok;
    std::printf("COMPOSER_SAMPLE_OBS audio=%g drop/retry=%d\n",sampleAudio,ok);
    obs_source_dec_active(source);obs_set_output_source(1,nullptr);ok=wait("playing",0)&&ok;
    dialog->close();events.qWait(50);
    obs_source_release(source);obs_data_release(s);
    auto* seqData=obs_data_create();Song sequence;
    sequence.patterns[0][0][0]={60,100,12};
    auto sequenceBytes=encode_song(sequence);obs_data_set_string(seqData,"song",sequenceBytes.c_str());
    auto* seq=obs_source_create("hyperdsp_sequencer","Sequencer fixture",seqData,nullptr);obs_data_release(seqData);
    ok=seq&&ok;
    if(seq){
        obs_set_output_source(1,seq);obs_source_inc_active(seq);obs_source_set_audio_active(seq,true);obs_source_set_audio_mixers(seq,1);
        auto* proc=obs_source_get_proc_handler(seq);
        calldata_t d;calldata_init(&d);
        bool discovered=proc_handler_call(proc,"mqr_source_actions_v1",&d)&&std::string_view(calldata_string(&d,"json")).find("play_pattern")!=std::string_view::npos;
        calldata_free(&d);calldata_init(&d);calldata_set_string(&d,"id","play_pattern");
        bool played=proc_handler_call(proc,"mqr_source_action_v1",&d)&&calldata_bool(&d,"accepted");calldata_free(&d);
        Capture capture;obs_source_add_audio_capture_callback(seq,Capture::callback,&capture);events.qWait(650);obs_source_remove_audio_capture_callback(seq,Capture::callback,&capture);
        bool audio=capture.frames>0&&capture.energy>0&&!capture.invalid;
        calldata_init(&d);proc_handler_call(proc,"hyperdsp_composer_status_v1",&d);
        bool pattern=calldata_bool(&d,"playing")&&calldata_int(&d,"pattern")==0;calldata_free(&d);
        ok=discovered&&played&&audio&&pattern&&ok;
        std::printf("COMPOSER_SEQUENCER discovery/playback/audio=%d\n",ok);
        obs_source_dec_active(seq);obs_set_output_source(1,nullptr);obs_source_release(seq);
    }
    obs_shutdown();
    std::printf("COMPOSER_OBS pattern=%g stop=%g first=%g second=%g ended=%g pass=%d\n",pattern,silence,first,second,ended,ok);
    return ok?0:6;
}
