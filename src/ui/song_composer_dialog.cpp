#include "song_composer_dialog.hpp"
#include "controls/step_grid.hpp"
#include "framework/dsp/song_composer.hpp"
#include "framework/dsp/song_midi_export.hpp"
#include "framework/dsp/song_wav_export.hpp"
#include "song_analysis_dialog.hpp"
#include <obs-module.h>
#include <QApplication>
#include <QDialog>
#include <QPointer>
#include <QThread>
#include <QTimer>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QSpinBox>
#include <QComboBox>
#include <QCheckBox>
#include <QPushButton>
#include <QLabel>
#include <QSignalBlocker>
#include <QScrollArea>
#include <optional>
#include <QFileDialog>
#include <QSaveFile>
#include <QMessageBox>
#include <QProgressDialog>
#include <atomic>
#include <thread>
#include <QFileInfo>
#include <QFontMetrics>
#include <QMimeData>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <vector>
namespace hyperdsp {
namespace {
QString noteName(int n){
    static const char* names[]={"C","C#","D","D#","E","F","F#","G","G#","A","A#","B"};
    return n<0?"·":QString("%1%2").arg(names[n%12]).arg(n/12-1);
}
class SampleDropButton final:public QPushButton{
    std::function<void(QString)> selected_;
    static QString sample(const QMimeData* mime){
        if(!mime||!mime->hasUrls()||mime->urls().size()!=1||!mime->urls()[0].isLocalFile())return {};
        auto path=mime->urls()[0].toLocalFile();QFileInfo f(path);
        return f.isFile()&&f.suffix().compare("wav",Qt::CaseInsensitive)==0?f.absoluteFilePath():QString{};
    }
public:
    explicit SampleDropButton(QWidget* parent,std::function<void(QString)> selected):QPushButton(parent),selected_(std::move(selected)){
        setAcceptDrops(true);setAutoDefault(false);
        connect(this,&QPushButton::clicked,this,[this]{auto path=QFileDialog::getOpenFileName(this,"Load drum sample",{},"WAV audio (*.wav *.WAV)");if(!path.isEmpty())selected_(path);});
    }
protected:
    void dragEnterEvent(QDragEnterEvent* e)override{if(!sample(e->mimeData()).isEmpty())e->acceptProposedAction();else e->ignore();}
    void dropEvent(QDropEvent* e)override{auto path=sample(e->mimeData());if(path.isEmpty()){e->ignore();return;}selected_(path);e->acceptProposedAction();}
};
class ComposerDialog final:public QDialog{
    obs_weak_source_t* weak_;
    Song base_,draft_;
    std::optional<decltype(Song::patterns)::value_type> copied_;
    QPushButton* paste_=nullptr;
    bool syncing_=false;
    ui::StepGrid* grid_;
    QSpinBox *bpm_,*bars_,*note_,*velocity_;
    QComboBox* pattern_;
    QCheckBox* loop_;
    QLabel* state_;
    QPushButton* save_;
    std::array<QComboBox*,song_tracks> engines_{},presets_{};
    std::array<QSpinBox*,song_tracks> volumes_{};
    std::array<SampleDropButton*,song_tracks> samples_{};
    std::array<QComboBox*,song_bars> order_{};
    QTimer timer_;
    static Song read(obs_source_t* source){
        Song result;auto* s=obs_source_get_settings(source);decode_song(obs_data_get_string(s,"song"),result);obs_data_release(s);return result;
    }
    unsigned pattern()const{return unsigned(pattern_->currentIndex());}
    void presets(unsigned t){
        QSignalBlocker block(presets_[t]);auto& track=draft_.tracks[t];auto* p=presets_[t];p->clear();
        if(track.engine==sample_engine_id)p->addItem("One-shot");
        else if(track.engine==bass_engine_id)for(auto& preset:bass_presets)p->addItem(preset.name);
        else for(auto& preset:chip_presets(ChipKind(track.engine-1)))p->addItem(preset.name);
        p->setCurrentIndex(int(track.preset));
    }
    void refresh(){
        for(unsigned r=0;r<song_tracks;++r)for(unsigned c=0;c<song_steps;++c){
            auto v=draft_.patterns[pattern()][r][c];grid_->setCell(r,c,v.note>=0,v.note>=0&&draft_.tracks[r].engine==sample_engine_id?"Hit":noteName(v.note));
        }
        for(unsigned i=0;i<song_bars;++i)order_[i]->setEnabled(i<draft_.bars);
        for(unsigned t=0;t<song_tracks;++t){
            const auto& track=draft_.tracks[t];auto* b=samples_[t];if(!b)continue;
            auto path=QString::fromUtf8(track.sample_path.c_str());
            bool active=track.engine==sample_engine_id;
            b->setText(active&&!path.isEmpty()?QFontMetrics(b->font()).elidedText(QFileInfo(path).fileName(),Qt::ElideMiddle,150):"Load WAV");
            b->setToolTip(active&&!path.isEmpty()?path+"\nClick or drop a WAV to replace.": "Click or drop a local WAV to turn this track into a drum sample.");
        }
        save_->setEnabled(draft_!=base_&&valid_song(draft_));
    }
    void sync(){
        syncing_=true;bpm_->setValue(int(draft_.bpm));bars_->setValue(int(draft_.bars));
        for(unsigned t=0;t<song_tracks;++t){auto v=draft_.tracks[t];engines_[t]->setCurrentIndex(engines_[t]->findData(v.engine));presets(t);volumes_[t]->setValue(int(v.volume));}
        for(unsigned i=0;i<song_bars;++i)order_[i]->setCurrentIndex(int(draft_.order[i]));
        syncing_=false;refresh();
    }
    bool save(){
        if(!valid_song(draft_)){state_->setText("Choose a WAV for every sample track before saving.");return false;}
        auto* source=obs_weak_source_get_source(weak_);if(!source)return false;
        if(obs_source_removed(source)||read(source)!=base_){obs_source_release(source);state_->setText("Song changed elsewhere. Reload before saving.");return false;}
        if(draft_!=base_){
            auto* patch=obs_data_create();auto encoded=encode_song(draft_);
            obs_data_set_string(patch,"song",encoded.c_str());obs_source_update(source,patch);obs_data_release(patch);base_=draft_;
        }
        obs_source_release(source);refresh();return true;
    }
    void exportMidi(){
        const auto bytes=encode_song_midi(draft_);
        if(bytes.empty()){QMessageBox::warning(this,"MIDI export","Complete the song settings before exporting.");return;}
        auto path=QFileDialog::getSaveFileName(this,"Export song as MIDI","song.mid","Standard MIDI File (*.mid *.midi)");
        if(path.isEmpty())return;
        if(QFileInfo(path).suffix().isEmpty())path+=".mid";
        const auto ext=QFileInfo(path).suffix().toLower();
        if(ext!="mid"&&ext!="midi"){QMessageBox::warning(this,"MIDI export","Use a .mid or .midi filename.");return;}
        const auto canonical=QFileInfo(path).canonicalFilePath();
        if(!canonical.isEmpty())for(const auto& track:draft_.tracks)
            if(!track.sample_path.empty()&&QFileInfo(QString::fromUtf8(track.sample_path.c_str())).canonicalFilePath()==canonical){
                QMessageBox::warning(this,"MIDI export","Cannot replace a source sample.");return;
            }
        QSaveFile file(path);file.setDirectWriteFallback(false);
        if(!file.open(QIODevice::WriteOnly)||file.write(bytes.data(),qint64(bytes.size()))!=qint64(bytes.size())||!file.commit()){
            QMessageBox::warning(this,"MIDI export","Could not write MIDI file: "+file.errorString());return;
        }
        QMessageBox::information(this,"MIDI export","Exported the current arrangement as MIDI. Reassign instruments and sample triggers in your DAW; audio and chip presets are not embedded.");
    }
    struct WavJob{
        std::atomic<bool> canceled{false},finished{false};
        std::atomic<int> percent{0};
        QString error;
        bool success=false;
        std::thread worker;
        ~WavJob(){canceled=true;if(worker.joinable())worker.join();}
    };
    std::unique_ptr<WavJob> wavJob_;
    QPointer<QProgressDialog> wavProgress_;
    QTimer wavTimer_;
    void finishWav(){
        if(!wavJob_||!wavJob_->finished.load())return;
        wavTimer_.stop();
        if(wavJob_->worker.joinable())wavJob_->worker.join();
        const bool success=wavJob_->success,canceled=wavJob_->canceled.load();
        const auto error=wavJob_->error;
        wavJob_.reset();
        if(wavProgress_){wavProgress_->hide();wavProgress_->deleteLater();wavProgress_=nullptr;}
        if(success||!canceled){
            auto* box=new QMessageBox(success?QMessageBox::Information:QMessageBox::Warning,"WAV export",
                success?"Exported stereo PCM16 WAV at 48 kHz. The live source was not changed.":error.isEmpty()?"Export failed.":error,
                QMessageBox::Ok,this);
            box->setAttribute(Qt::WA_DeleteOnClose);box->open();
        }
    }
    void exportWav(){
        if(wavJob_)return;
        const Song snapshot=draft_;
        if(!valid_song(snapshot)){QMessageBox::warning(this,"WAV export","Complete the song settings before exporting.");return;}
        QFileDialog picker(this,"Export song as WAV","song.wav","WAV audio (*.wav)");
        picker.setAcceptMode(QFileDialog::AcceptSave);picker.setFileMode(QFileDialog::AnyFile);picker.setDefaultSuffix("wav");
        if(picker.exec()!=QDialog::Accepted||picker.selectedFiles().isEmpty())return;
        const auto path=picker.selectedFiles().front();
        if(QFileInfo(path).suffix().compare("wav",Qt::CaseInsensitive)!=0){QMessageBox::warning(this,"WAV export","Use a .wav filename.");return;}
        const auto canonical=QFileInfo(path).canonicalFilePath();
        if(!canonical.isEmpty())for(const auto& track:snapshot.tracks)
            if(!track.sample_path.empty()&&QFileInfo(QString::fromUtf8(track.sample_path.c_str())).canonicalFilePath()==canonical){
                QMessageBox::warning(this,"WAV export","Cannot replace a source sample.");return;
            }
        auto job=std::make_unique<WavJob>();
        auto* work=job.get();
        try{
            work->worker=std::thread([snapshot,path,work]{
                try{
                    QSaveFile file(path);file.setDirectWriteFallback(false);
                    if(!file.open(QIODevice::WriteOnly))work->error=file.errorString();
                    else{
                        bool rendered=render_song_wav(snapshot,48000,
                            [&](std::string_view bytes){return !work->canceled.load()&&file.write(bytes.data(),qint64(bytes.size()))==qint64(bytes.size());},
                            [&](uint64_t done,uint64_t total){work->percent=int(done*100/total);return !work->canceled.load();});
                        if(rendered&&!work->canceled.load()){work->success=file.commit();if(!work->success)work->error=file.errorString();}
                        else{file.cancelWriting();if(!work->canceled.load())work->error="Rendering or writing failed.";}
                    }
                }catch(const std::exception& e){work->error=QString::fromUtf8(e.what());}
                catch(...){work->error="Unexpected rendering error.";}
                work->finished=true;
            });
        }catch(const std::exception& e){QMessageBox::warning(this,"WAV export",QString::fromUtf8(e.what()));return;}
        wavJob_=std::move(job);
        wavProgress_=new QProgressDialog("Rendering the arrangement at 48 kHz…","Cancel",0,100,this);
        wavProgress_->setWindowTitle("WAV export");wavProgress_->setWindowModality(Qt::NonModal);
        wavProgress_->setAutoClose(false);wavProgress_->setAutoReset(false);wavProgress_->setMinimumDuration(0);
        connect(wavProgress_,&QProgressDialog::canceled,this,[this]{if(wavJob_)wavJob_->canceled=true;});
        wavProgress_->show();wavTimer_.start(40);
    }
    void send(bool play,int pat){
        if(play&&!save())return;
        auto* source=obs_weak_source_get_source(weak_);if(!source)return;
        calldata_t d;calldata_init(&d);calldata_set_bool(&d,"play",play);calldata_set_int(&d,"pattern",pat);calldata_set_bool(&d,"loop",pat>=0||loop_->isChecked());
        bool ok=proc_handler_call(obs_source_get_proc_handler(source),"hyperdsp_composer_transport_v1",&d)&&calldata_bool(&d,"accepted");
        calldata_free(&d);obs_source_release(source);if(!ok)state_->setText("Source must be active and enabled.");
    }
    void poll(){
        auto* source=obs_weak_source_get_source(weak_);if(!source){close();return;}if(obs_source_removed(source)){obs_source_release(source);close();return;}
        auto current=read(source);bool conflict=current!=base_;
        if(conflict&&draft_==base_){base_=draft_=current;sync();conflict=false;}
        calldata_t d;calldata_init(&d);proc_handler_call(obs_source_get_proc_handler(source),"hyperdsp_composer_status_v1",&d);
        bool playing=calldata_bool(&d,"playing");auto pat=calldata_int(&d,"pattern");
        grid_->setPlayhead(playing&&pat==pattern()?int(calldata_int(&d,"step")):-1);
        QString info=playing?QString("Playing · bar %1 · pattern %2 · step %3").arg(calldata_int(&d,"bar")+1).arg(pat+1).arg(calldata_int(&d,"step")+1):QString::fromUtf8(calldata_string(&d,"status")?calldata_string(&d,"status"):"");
        if(playing&&QString::fromUtf8(calldata_string(&d,"status")?calldata_string(&d,"status"):"")=="Pattern edits queued")
            info+=" · Applying at next step";
        if(!obs_source_active(source)||!obs_source_enabled(source))info="Activate the source in OBS to play.";
        if(conflict)info="Song changed elsewhere. Reload to discard the stale draft.";
        else if(!valid_song(draft_))info="Choose a WAV for each sample track.";
        else if(draft_!=base_)info+=" · Unsaved draft";
        state_->setText(info);calldata_free(&d);obs_source_release(source);
    }
public:
    explicit ComposerDialog(obs_source_t* source):weak_(obs_source_get_weak_source(source)),base_(read(source)),draft_(base_){
        setObjectName("hyperdspSongComposer");setWindowTitle("HyperDSP · Song Composer");setAttribute(Qt::WA_DeleteOnClose);
        auto* main=new QVBoxLayout(this);
        auto* transport=new QHBoxLayout;
        auto button=[&](const char* name,const char* text,QLayout* layout){auto* b=new QPushButton(text);b->setObjectName(name);b->setAutoDefault(false);layout->addWidget(b);return b;};
        auto spin=[&](const char* name,int min,int max,int value){auto* s=new QSpinBox;s->setObjectName(name);s->setRange(min,max);s->setValue(value);return s;};
        bpm_=spin("songBpm",40,300,120);transport->addWidget(new QLabel("BPM"));transport->addWidget(bpm_);
        auto* playPattern=button("songPlayPattern","Play pattern",transport);auto* playSong=button("songPlay","Play song",transport);auto* stop=button("songStop","Stop",transport);
        loop_=new QCheckBox("Loop song");transport->addWidget(loop_);transport->addStretch();main->addLayout(transport);
        connect(playPattern,&QPushButton::clicked,this,[this]{send(true,int(pattern()));});connect(playSong,&QPushButton::clicked,this,[this]{send(true,-1);});connect(stop,&QPushButton::clicked,this,[this]{send(false,-1);});
        auto* rack=new QGroupBox("Channel rack");auto* rackLayout=new QVBoxLayout(rack);
        auto* instruments=new QGridLayout;instruments->addWidget(new QLabel("Track"),0,0);instruments->addWidget(new QLabel("Instrument"),0,1);instruments->addWidget(new QLabel("Preset"),0,2);instruments->addWidget(new QLabel("Level %"),0,3);instruments->addWidget(new QLabel("Sample (drop WAV)"),0,4);
        for(unsigned t=0;t<song_tracks;++t){
            instruments->addWidget(new QLabel(QString::number(t+1)),t+1,0);
            auto* e=new QComboBox;e->setObjectName(QString("songEngine%1").arg(t));
            for(unsigned i=0;i<chip_count;++i)e->addItem(chip_names[i],i+1);e->addItem("Bass Finger",bass_engine_id);e->addItem("WAV one-shot",sample_engine_id);
            auto* p=new QComboBox;p->setObjectName(QString("songPreset%1").arg(t));
            auto* v=spin(qPrintable(QString("songLevel%1").arg(t)),0,100,80);engines_[t]=e;presets_[t]=p;volumes_[t]=v;
            instruments->addWidget(e,t+1,1);instruments->addWidget(p,t+1,2);instruments->addWidget(v,t+1,3);
            auto* sample=new SampleDropButton(this,[this,t](QString path){
                auto& track=draft_.tracks[t];track.sample_path=path.toUtf8().toStdString();track.engine=sample_engine_id;track.preset=0;
                {QSignalBlocker block(engines_[t]);engines_[t]->setCurrentIndex(engines_[t]->findData(sample_engine_id));}
                presets(t);refresh();
            });sample->setObjectName(QString("songSample%1").arg(t));samples_[t]=sample;
            instruments->addWidget(sample,t+1,4);

            connect(e,&QComboBox::currentIndexChanged,this,[this,t](int){if(!syncing_){draft_.tracks[t].engine=engines_[t]->currentData().toUInt();draft_.tracks[t].preset=0;presets(t);refresh();}});
            connect(p,&QComboBox::currentIndexChanged,this,[this,t](int i){if(!syncing_&&i>=0){draft_.tracks[t].preset=unsigned(i);refresh();}});
            connect(v,&QSpinBox::valueChanged,this,[this,t](int i){if(!syncing_){draft_.tracks[t].volume=unsigned(i);refresh();}});
        }
        rackLayout->addLayout(instruments);auto* brush=new QHBoxLayout;
        pattern_=new QComboBox;pattern_->setObjectName("songPattern");for(unsigned i=0;i<song_patterns;++i)pattern_->addItem(QString("Pattern %1").arg(i+1));
        note_=spin("songNote",0,127,60);velocity_=spin("songVelocity",1,127,100);
        brush->addWidget(pattern_);brush->addWidget(new QLabel("Paint note (MIDI)"));brush->addWidget(note_);brush->addWidget(new QLabel("Velocity"));brush->addWidget(velocity_);
        auto* copy=button("songCopyPattern","Copy",brush);paste_=button("songPastePattern","Paste",brush);
        paste_->setEnabled(false);copy->setToolTip("Copy the selected pattern, including all four tracks.");
        paste_->setToolTip("Replace the selected draft pattern with the copied pattern. Save or Play to commit.");
        connect(copy,&QPushButton::clicked,this,[this]{copied_=draft_.patterns[pattern()];paste_->setEnabled(true);});
        connect(paste_,&QPushButton::clicked,this,[this]{if(copied_){draft_.patterns[pattern()]=*copied_;refresh();}});
        auto* clear=button("songClearPattern","Clear pattern",brush);rackLayout->addLayout(brush);
        auto* rhythm=new QHBoxLayout;
        rhythm->addWidget(new QLabel("Euclidean rhythm"));
        auto* rhythmTrack=new QComboBox;rhythmTrack->setObjectName("songRhythmTrack");
        for(unsigned t=0;t<song_tracks;++t)rhythmTrack->addItem(QString("Track %1").arg(t+1));
        rhythm->addWidget(rhythmTrack);
        auto* hits=spin("songRhythmHits",0,song_steps,5);rhythm->addWidget(new QLabel("Hits"));rhythm->addWidget(hits);
        auto* rotation=spin("songRhythmRotation",0,song_steps-1,0);rhythm->addWidget(new QLabel("Rotate"));rhythm->addWidget(rotation);
        auto* generate=button("songGenerateRhythm","Generate rhythm",rhythm);
        generate->setToolTip("Evenly space hits in the selected track of the current draft pattern, replacing that row. Uses Paint note and Velocity.");
        rotation->setToolTip("Shift hits later by this many steps, wrapping around the bar.");
        rhythm->addStretch();rackLayout->addLayout(rhythm);
        connect(generate,&QPushButton::clicked,this,[this,rhythmTrack,hits,rotation]{
            draft_.patterns[pattern()][unsigned(rhythmTrack->currentIndex())]=euclidean_song_row(
                unsigned(hits->value()),unsigned(rotation->value()),note_->value(),velocity_->value());
            refresh();
        });
        grid_=new ui::StepGrid(song_tracks,song_steps,this);rackLayout->addWidget(grid_);main->addWidget(rack);
        grid_->setAction([this](unsigned r,unsigned c,bool on){draft_.patterns[pattern()][r][c]={on?note_->value():-1,velocity_->value()};refresh();});
        connect(pattern_,&QComboBox::currentIndexChanged,this,[this](int){refresh();});
        connect(clear,&QPushButton::clicked,this,[this]{draft_.patterns[pattern()]={};refresh();});
        auto* playlist=new QGroupBox("Song playlist · one pattern per bar");auto* list=new QGridLayout(playlist);
        bars_=spin("songBars",1,song_bars,4);list->addWidget(new QLabel("Length (bars)"),0,0,1,2);list->addWidget(bars_,0,2,1,2);
        for(unsigned i=0;i<song_bars;++i){
            auto* p=new QComboBox;p->setObjectName(QString("songBar%1").arg(i));for(unsigned n=0;n<song_patterns;++n)p->addItem(QString("P%1").arg(n+1));order_[i]=p;
            list->addWidget(new QLabel(QString::number(i+1)),1+int(i/8)*2,int(i%8));list->addWidget(p,2+int(i/8)*2,int(i%8));
            connect(p,&QComboBox::currentIndexChanged,this,[this,i](int n){if(!syncing_&&n>=0){draft_.order[i]=unsigned(n);refresh();}});
        }
        main->addWidget(playlist);
        auto* footer=new QHBoxLayout;state_=new QLabel;state_->setWordWrap(true);footer->addWidget(state_,1);
        auto* exportButton=button("songExportMidi","Export MIDI",footer);
        exportButton->setToolTip("Export the current draft arrangement, without saving or changing playback.");
        connect(exportButton,&QPushButton::clicked,this,[this]{exportMidi();});
        auto* wavButton=button("songExportWav","Export WAV",footer);
        wavButton->setToolTip("Render the current draft to stereo 48 kHz WAV using the actual instruments.");
        connect(wavButton,&QPushButton::clicked,this,[this]{exportWav();});
        auto* analyze=button("songAnalyze","Analyze song",footer);
        analyze->setToolTip("Analyze an offline render of the current draft with local Songsee.");
        connect(analyze,&QPushButton::clicked,this,[this]{
            if(auto* previous=findChild<QDialog*>("songAnalysis")){previous->raise();previous->activateWindow();return;}
            auto* viewer=new ui::SongAnalysisDialog(draft_,this);viewer->show();
        });
        auto* reload=button("songReload","Reload",footer);save_=button("songSave","Save song",footer);save_->setToolTip("Save note edits live at the next step. Tempo, instrument or arrangement changes stop playback.");main->addLayout(footer);
        connect(reload,&QPushButton::clicked,this,[this]{if(auto* s=obs_weak_source_get_source(weak_)){base_=draft_=read(s);obs_source_release(s);sync();}});
        connect(save_,&QPushButton::clicked,this,[this]{save();});
        connect(bpm_,&QSpinBox::valueChanged,this,[this](int n){if(!syncing_){draft_.bpm=unsigned(n);refresh();}});
        connect(bars_,&QSpinBox::valueChanged,this,[this](int n){if(!syncing_){draft_.bars=unsigned(n);refresh();}});
        connect(&wavTimer_,&QTimer::timeout,this,[this]{
            if(!wavJob_)return;
            if(wavJob_->finished.load()){finishWav();return;}
            if(wavProgress_){if(wavProgress_->wasCanceled())wavJob_->canceled=true;else wavProgress_->setValue(wavJob_->percent.load());}
        });
        sync();timer_.setInterval(80);connect(&timer_,&QTimer::timeout,this,[this]{poll();});timer_.start();resize(1080,sizeHint().height());
    }
    ~ComposerDialog()override{wavTimer_.stop();wavJob_.reset();obs_weak_source_release(weak_);}
    bool matches(obs_source_t* s){auto* w=obs_source_get_weak_source(s);bool match=w==weak_;obs_weak_source_release(w);return match;}
};
std::vector<QPointer<ComposerDialog>> dialogs;
}
void show_song_composer(obs_source_t* source){
    auto* app=qobject_cast<QApplication*>(QCoreApplication::instance());if(!app||!source||QThread::currentThread()!=app->thread())return;
    std::erase_if(dialogs,[](const auto& p){return p.isNull();});for(auto& d:dialogs)if(d&&d->matches(source)){d->show();d->raise();d->activateWindow();return;}
    auto* d=new ComposerDialog(source);dialogs.emplace_back(d);d->show();
}
void close_song_composers(){for(auto& d:dialogs)if(d)delete d.data();dialogs.clear();}
}
