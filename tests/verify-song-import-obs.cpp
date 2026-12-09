#include <QApplication>
#include <QDialog>
#include <QPushButton>
#include <QLineEdit>
#include <QLabel>
#include <QTableWidget>
#include <QDoubleSpinBox>
#include <QComboBox>
#include <QTimer>
#include <QTemporaryDir>
#include <QPointer>
#include <obs-module.h>
#include "framework/dsp/song_composer.hpp"
#include "framework/dsp/song_midi_export.hpp"
#include "widget-events.hpp"
#include <fstream>
#include <iostream>
using namespace hyperdsp;
int main(int argc,char**argv){
 QApplication app(argc,argv);WidgetEvents events;QTemporaryDir config;
 if(argc!=3||!config.isValid()||!obs_startup("en-US",config.path().toUtf8().constData(),nullptr))return 1;
 obs_audio_info ai{};ai.samples_per_sec=48000;ai.speakers=SPEAKERS_STEREO;
 if(!obs_reset_audio(&ai))return 2;
 obs_module_t* module=nullptr;
 if(obs_open_module(&module,argv[1],argv[2])!=MODULE_SUCCESS||!obs_init_module(module))return 3;
 Song initial;initial.bars=1;initial.patterns[0][0][0]={55,90,4};initial.patterns[0][2][5]={74,90,4};
 auto* settings=obs_data_create();obs_data_set_string(settings,"song",encode_song(initial).c_str());
 auto* source=obs_source_create("hyperdsp_song_composer","Import fixture",settings,nullptr);obs_data_release(settings);if(!source)return 4;
 auto read=[&]{Song s;auto* d=obs_source_get_settings(source);bool ok=decode_song(obs_data_get_string(d,"song"),s);obs_data_release(d);if(!ok)std::abort();return s;};
 auto* props=obs_source_properties(source);auto* open=obs_properties_get(props,"open_composer");
 if(open)obs_property_button_clicked(open,nullptr);obs_properties_destroy(props);events.qWait(150);
 QPointer<QDialog> editor;
 for(auto* w:QApplication::topLevelWidgets())if(w->objectName()=="hyperdspSongComposer")editor=qobject_cast<QDialog*>(w);
 if(!editor)return 5;
 auto* import=editor->findChild<QPushButton*>("songImportMusic");auto* save=editor->findChild<QPushButton*>("songSave");if(!import||!save)return 6;
 Song fixture;fixture.bars=1;fixture.patterns[0][0][0]={60,100,4,SongChord::Major};
 auto midi=config.filePath("chord.mid");std::ofstream(midi.toStdString(),std::ios::binary)<<encode_song_midi(fixture);
 bool ok=true;
 auto runImport=[&](bool apply,bool audio){
  QTimer::singleShot(30,editor,[&]{
   auto* dialog=editor->findChild<QDialog*>("songMidiImportDialog");
   if(!dialog){ok=false;return;}
   auto* button=dialog->findChild<QPushButton*>("songImportApply");
   auto* table=dialog->findChild<QTableWidget*>("songImportNotes");
   auto* status=dialog->findChild<QLabel*>("songImportStatus");
   auto set=[&](const char* id,const QString& value){dialog->findChild<QLineEdit*>(id)->setText(value);};
   if(audio){
    set("songImportAudioPath",qEnvironmentVariable("IMPORT_AUDIO_FIXTURE"));
    set("songImportWorker",qEnvironmentVariable("IMPORT_AUDIO_WORKER"));
    set("songImportModel",qEnvironmentVariable("IMPORT_AUDIO_MODEL"));
    set("songImportScratch",qEnvironmentVariable("IMPORT_AUDIO_SCRATCH"));
    for(auto* spin:dialog->findChildren<QDoubleSpinBox*>())spin->setValue(.6);
    if(qEnvironmentVariable("IMPORT_AUDIO_DEVICE")=="--cuda-hybrid"){
     auto* device=dialog->findChild<QComboBox*>("songImportDevice");
     if(!device||device->findData("--cuda-hybrid")<0){ok=false;dialog->reject();return;}
     device->setCurrentIndex(device->findData("--cuda-hybrid"));
    }
    dialog->findChild<QPushButton*>("songImportTranscribe")->click();
    for(int i=0;i<300&&!button->isEnabled();++i)events.qWait(100);
    ok=ok&&button->isEnabled()&&status->text().contains("4 input notes")&&table->rowCount()>=4;
   }else{
    set("songImportMidiPath",midi);
    dialog->findChild<QPushButton*>("songImportPreview")->click();
    ok=ok&&button->isEnabled()&&table->rowCount()==3;
   }
   ok=ok&&read()==initial;
   std::cout<<"IMPORT_PREVIEW "<<status->text().toStdString()<<std::endl;
   if(apply&&button->isEnabled())button->click();else dialog->reject();
  });
  import->click();
  ok=ok&&read()==initial;
 };
 runImport(false,false);ok=ok&&read()==initial;
 const bool audio=qEnvironmentVariableIsSet("IMPORT_AUDIO_FIXTURE");
 runImport(true,audio);
 save->click();
 auto song=read();ok=ok&&song!=initial&&song.tracks==initial.tracks;
 bool found[4]={};for(auto& p:song.patterns)for(auto& lane:p)for(auto n:lane){if(n.note==60)found[0]=true;if(n.note==64)found[1]=true;if(n.note==67)found[2]=true;if(n.note==69)found[3]=true;}
 ok=ok&&found[0]&&found[1]&&found[2]&&(!audio||found[3]);
 std::cout<<"SONG_IMPORT_OBS "<<(ok?"PASS":"FAIL")<<" audio="<<audio<<std::endl;
 editor->close();events.qWait(30);obs_source_release(source);obs_shutdown();return ok?0:7;
}
