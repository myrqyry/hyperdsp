#include <QLayout>
#include <QTabWidget>
#include <QLabel>
#include <QDialogButtonBox>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QCheckBox>
#include <QMimeData>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QUrl>
#include <QFile>
#include <cmath>
#include <obs-module.h>
#include <obs-frontend-api.h>
#include <QApplication>
#include <QDialog>
#include <QTimer>
#include <QPointer>
#include <QPushButton>
#include <QSpinBox>
#include <QDoubleSpinBox>
#include <QComboBox>
OBS_DECLARE_MODULE()
static obs_source_t* source=nullptr;
static QPointer<QDialog> dialog;
static int failures=0;
static void check(const char* name,bool ok){blog(LOG_INFO,"COMPOSER_FRONTEND %s=%d",name,ok);if(!ok)++failures;}
static void finish(){
    if(dialog)dialog->close();
    if(source){obs_source_remove(source);obs_source_release(source);source=nullptr;}
    blog(LOG_INFO,"COMPOSER_FRONTEND failures=%d",failures);
    if(auto* w=static_cast<QWidget*>(obs_frontend_get_main_window()))w->close();
}
static void run(){
    const auto folder=QString::fromLocal8Bit(qgetenv("VISUAL_EVIDENCE"));
    if(folder.isEmpty()){check("evidence_directory",false);finish();return;}
    QFile wav(folder+"/Kick.wav");
    QByteArray bytes;auto put=[&](uint32_t v,unsigned n){for(unsigned i=0;i<n;++i)bytes.append(char(v>>(8*i)));};
    bytes.append("RIFF");put(36+12000*2,4);bytes.append("WAVEfmt ");put(16,4);put(1,2);put(1,2);put(48000,4);put(96000,4);put(2,2);put(16,2);
    bytes.append("data");put(12000*2,4);
    for(unsigned i=0;i<12000;++i){double t=i/48000.;put(uint16_t(int16_t(24000*std::exp(-24*t)*std::sin(6.28318530718*(55*t+4*(1-std::exp(-30*t)))))),2);}
    if(!wav.open(QIODevice::WriteOnly)||wav.write(bytes)!=bytes.size()){check("fixture_wav",false);finish();return;}wav.close();
    auto* s=obs_data_create();source=obs_source_create("hyperdsp_song_composer","Composer UI fixture",s,nullptr);obs_data_release(s);
    auto* current=obs_frontend_get_current_scene();check("source",source&&current);
    if(!source||!current){if(current)obs_source_release(current);finish();return;}
    obs_scene_add(obs_scene_from_source(current),source);obs_source_release(current);
    auto* settings=obs_data_create();auto* seq=obs_source_create("hyperdsp_sequencer","Sequencer UI fixture",settings,nullptr);obs_data_release(settings);
    check("sequencer_source",seq!=nullptr);if(!seq){finish();return;}
    auto* currentScene=obs_frontend_get_current_scene();obs_scene_add(obs_scene_from_source(currentScene),seq);obs_source_release(currentScene);
    auto panel=[]()->QWidget*{
        for(auto* w:QApplication::topLevelWidgets())if(w->inherits("OBSBasicProperties")&&w->isVisible())return w;
        return nullptr;
    };
    auto read=[](obs_source_t* src){auto* d=obs_source_get_settings(src);auto j=QJsonDocument::fromJson(QByteArray(obs_data_get_string(d,"song"))).object();obs_data_release(d);return j;};
    obs_frontend_open_source_properties(seq);
    QTimer::singleShot(650,qApp,[seq,panel,read]{
        auto* host=panel();auto* editor=host?host->findChild<QWidget*>("hyperdspNativeSongEditor"):nullptr;
        auto* tabs=editor?editor->findChild<QTabWidget*>("songEditorTabs"):nullptr;
        check("native_sequencer",editor&&tabs&&tabs->isVisible()&&!editor->findChild<QWidget*>("songPlaylist")->isVisible());
        if(!editor){obs_source_release(seq);finish();return;}
        auto* note=editor->findChild<QSpinBox*>("songNote");auto* step=editor->findChild<QPushButton*>("songStep0_0");
        note->setValue(67);step->click();
        auto* drop=editor->findChild<QPushButton*>("songSample0");QMimeData mime;
        mime.setUrls({QUrl::fromLocalFile(QString::fromLocal8Bit(qgetenv("VISUAL_EVIDENCE"))+"/Kick.wav")});
        QDragEnterEvent en(QPoint(5,5),Qt::CopyAction,&mime,Qt::LeftButton,Qt::NoModifier);QApplication::sendEvent(drop,&en);
        QDropEvent ev(QPointF(5,5),Qt::CopyAction,&mime,Qt::LeftButton,Qt::NoModifier);QApplication::sendEvent(drop,&ev);
        editor->findChild<QPushButton*>("songEditSample0")->click();
        QTimer::singleShot(400,qApp,[seq,panel,read]{
            auto* host=panel();auto* editor=host->findChild<QWidget*>("hyperdspNativeSongEditor");
            auto* sampler=editor->findChild<QDialog*>("songSamplerEditor");
            check("inline_sampler",sampler&&!sampler->isWindow()&&sampler->isVisible()&&sampler->findChild<QLabel*>("songSampleInfo")->text().contains("seconds"));
            if(sampler){
                sampler->findChild<QDoubleSpinBox*>("songSampleStart")->setValue(10);
                host->grab().save(QString::fromLocal8Bit(qgetenv("VISUAL_EVIDENCE"))+"/native-sequencer-sampler.png");
                sampler->findChild<QPushButton*>("songSampleApply")->click();
            }
            QTimer::singleShot(100,qApp,[seq,panel,read]{
                auto* host=panel();auto* editor=host->findChild<QWidget*>("hyperdspNativeSongEditor");
                host->grab().save(QString::fromLocal8Bit(qgetenv("VISUAL_EVIDENCE"))+"/native-sequencer.png");
                auto before=read(seq);
                auto* ok=host->findChild<QPushButton*>("hyperdspNativeSongOk");
                if(!ok)ok=host->findChild<QDialogButtonBox*>("buttonBox")->button(QDialogButtonBox::Ok);
                ok->click();
                QTimer::singleShot(250,qApp,[seq,panel,read,before]{
                    auto expected=read(seq);
                    check("native_ok_saves_draft",expected!=before&&expected["patterns"].toArray()[0].toArray()[0].toArray()[0].toArray()[0].toInt()==67);
                    obs_frontend_open_source_properties(seq);
                    QTimer::singleShot(350,qApp,[seq,panel,read,expected]{
                        auto* host=panel();auto* editor=host->findChild<QWidget*>("hyperdspNativeSongEditor");
                        editor->findChild<QPushButton*>("songStep0_0")->click();
                        editor->findChild<QPushButton*>("songSave")->click();
                        check("changed_before_cancel",read(seq)!=expected);
                        host->findChild<QDialogButtonBox*>("buttonBox")->button(QDialogButtonBox::Cancel)->click();
                        QTimer::singleShot(200,qApp,[seq,panel,read,expected]{
                            check("native_cancel_rollback",read(seq)==expected);
                            obs_frontend_open_source_properties(source);
                            QTimer::singleShot(400,qApp,[seq,panel,read]{
                                auto* host=panel();auto* editor=host?host->findChild<QWidget*>("hyperdspNativeSongEditor"):nullptr;
                                check("native_arrangement",editor&&editor->findChild<QWidget*>("songPlaylist")->isVisible()&&!editor->findChild<QTabWidget*>("songEditorTabs")->isVisible());
                                if(!editor){obs_source_release(seq);finish();return;}
                                auto* pick=editor->findChild<QComboBox*>("songSequencerPicker");
                                int i=pick->findData(QString::fromUtf8(obs_source_get_uuid(seq)));check("sequencer_picker",i>=0);
                                if(i>=0){pick->setCurrentIndex(i);editor->findChild<QPushButton*>("songImportSequencer")->click();}
                                host->grab().save(QString::fromLocal8Bit(qgetenv("VISUAL_EVIDENCE"))+"/native-song-composer.png");
                                auto* ok=host->findChild<QPushButton*>("hyperdspNativeSongOk");
                                if(ok)ok->click();
                                auto j=read(source),k=read(seq);
                                check("pattern_transfer",ok&&j["patterns"]==k["patterns"]&&j["tracks"]==k["tracks"]);
                                obs_source_remove(seq);obs_source_release(seq);finish();
                            });
                        });
                    });
                });
            });
        });
    });
}
static void event(enum obs_frontend_event e,void*){if(e==OBS_FRONTEND_EVENT_FINISHED_LOADING)QTimer::singleShot(900,qApp,run);}
bool obs_module_load(){obs_frontend_add_event_callback(event,nullptr);return true;}
void obs_module_unload(){obs_frontend_remove_event_callback(event,nullptr);}
