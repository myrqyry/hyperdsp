#include "song_composer_dialog.hpp"
#include "clap-catalog.hpp"
#include "controls/step_grid.hpp"
#include "controls/piano_roll.hpp"
#include "controls/shape_sequencer.hpp"
#include "framework/dsp/song_composer.hpp"
#include "framework/dsp/song_midi_export.hpp"
#include "framework/dsp/song_wav_export.hpp"
#include "song_analysis_dialog.hpp"
#include "song_midi_import_dialog.hpp"
#include "song_sampler_dialog.hpp"
#include "song_clap_patch_dialog.hpp"
#include <obs-module.h>
#include <obs-frontend-api.h>
#include <QDialogButtonBox>
#include <QBoxLayout>
#include <QFrame>
#include <QApplication>
#include <QDialog>
#include <QPointer>
#include <QThread>
#include <QTimer>
#include <QAbstractItemView>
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
#include <QScrollBar>
#include <QTabWidget>
#include <QTableWidget>
#include <QHeaderView>
#include <optional>
#include <QFileDialog>
#include <QSaveFile>
#include <QMessageBox>
#include <QProgressDialog>
#include <QSlider>
#include <QProgressBar>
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
    ShapeSketches copiedShapes_{};
    QPushButton* paste_=nullptr;
    bool syncing_=false;
    ui::StepGrid* grid_;
    ui::PianoRoll* roll_=nullptr;
    ui::ShapeSequencer* shape_=nullptr;
    QComboBox* rollTrack_=nullptr;
    QComboBox* rollChord_=nullptr;
    QSpinBox* swing_=nullptr;
    QSpinBox *rollStep_=nullptr,*rollPitch_=nullptr,*rollLength_=nullptr,*rollVelocity_=nullptr;
    QPushButton *rollInsert_=nullptr,*rollDelete_=nullptr;
    QLabel* rollInfo_=nullptr;
    int rollSelected_=0;
    auto& rollRow(){return draft_.patterns[pattern()][unsigned(rollTrack_->currentIndex())];}
    void selectRoll(int i){
        if(i>=0)rollSelected_=i;
        if(!roll_)return;
        const auto v=rollRow()[rollSelected_];
        QSignalBlocker a(rollStep_),b(rollPitch_),c(rollLength_),d(rollVelocity_),e(rollChord_);
        rollStep_->setValue(rollSelected_+1);
        rollPitch_->setValue(v.note>=0?v.note:note_->value());
        rollLength_->setRange(1,(int(song_steps)-rollSelected_)*4);
        rollLength_->setValue(v.length);
        rollVelocity_->setValue(v.note>=0?v.velocity:velocity_->value());
        rollChord_->setCurrentIndex(int(v.chord));
        const auto& track=draft_.tracks[unsigned(rollTrack_->currentIndex())];
        roll_->setTrack(track);roll_->setChord(v.chord);
        rollChord_->setEnabled(song_chord_capacity(track)>1);
        roll_->setVelocity(rollVelocity_->value());roll_->setLength(rollLength_->value());
        rollDelete_->setEnabled(v.note>=0);
        roll_->setSelection(v.note>=0?rollSelected_:-1);
        QString info=v.note<0?"Empty step · Add note":QString("%1 %2 · %3 sixteenths · velocity %4").arg(noteName(v.note),song_chord_names[unsigned(v.chord)]).arg(song_gate_units(rollRow(),unsigned(rollSelected_))/4.0).arg(v.velocity);
        if(song_chord_capacity(track)==1)info+=" · Single-note instrument";
        else if(song_chord_capacity(track)==2)info+=" · Two hardware voices maximum";
        rollInfo_->setText(info);
    }

    QSpinBox *bpm_,*bars_,*note_,*velocity_;
    QComboBox* pattern_;
    QCheckBox* loop_;
    QLabel* state_;
    QPushButton* save_;
    std::array<QComboBox*,song_tracks> engines_{},presets_{};
    std::array<QSpinBox*,song_tracks> volumes_{};
    std::array<QSlider*,song_tracks> mixerVolume_{};
    std::array<QSpinBox*,song_tracks> mixerPan_{};
    std::array<QPushButton*,song_tracks> mixerMute_{},mixerSolo_{};
    std::array<QLabel*,song_tracks> mixerName_{},mixerVolumeLabel_{};
    std::array<std::array<QProgressBar*,2>,song_tracks> mixerMeter_{};
    void refreshMixer(){
        for(unsigned t=0;t<song_tracks;++t){
            if(!mixerVolume_[t])continue;
            auto& track=draft_.tracks[t];
            QSignalBlocker a(mixerVolume_[t]),b(mixerPan_[t]),c(mixerMute_[t]),d(mixerSolo_[t]),e(volumes_[t]);
            mixerVolume_[t]->setValue(int(track.volume));mixerVolumeLabel_[t]->setText(QString("%1%").arg(track.volume));volumes_[t]->setValue(int(track.volume));
            mixerPan_[t]->setValue(track.pan);mixerMute_[t]->setChecked(track.mute);mixerSolo_[t]->setChecked(track.solo);
            mixerName_[t]->setText(QString("Track %1\n%2").arg(t+1).arg(engines_[t]->currentText()));
        }
    }
    // Commit only the touched mixer field, not the rest of the draft.
    template<class Field,class Value>
    void changeMixer(unsigned t,Field field,Value value){
        auto* source=obs_weak_source_get_source(weak_);
        if(!source)return;
        if(obs_source_removed(source)||read(source)!=base_){
            obs_source_release(source);refreshMixer();state_->setText("Song changed elsewhere. Reload before mixing.");return;
        }
        auto next=base_;
        next.tracks[t].*field=value;
        if(!valid_song(next)){obs_source_release(source);refreshMixer();return;}
        if(next!=base_){
            auto bytes=encode_song(next);auto* patch=obs_data_create();
            obs_data_set_string(patch,"song",bytes.c_str());obs_source_update(source,patch);obs_data_release(patch);base_=std::move(next);
        }
        draft_.tracks[t].*field=value;
        obs_source_release(source);refresh();
    }

    std::array<SampleDropButton*,song_tracks> samples_{};
    std::array<QPushButton*,song_tracks> sampleEditors_{};
    std::array<QComboBox*,song_bars> order_{};
    QTableWidget* playlist_=nullptr;
    int playingBar_=-1;
    void refreshPlaylist(){
        if(!playlist_)return;
        for(unsigned bar=0;bar<song_bars;++bar){
            const bool active=bar<draft_.bars;
            QSignalBlocker b(order_[bar]);order_[bar]->setCurrentIndex(int(draft_.order[bar]));order_[bar]->setEnabled(active);
            for(unsigned p=0;p<song_patterns;++p){
                auto* item=playlist_->item(int(p),int(bar));
                bool assigned=active&&draft_.order[bar]==p;
                item->setText(assigned?QString("P%1").arg(p+1):QString{});
                item->setBackground(assigned?playlist_->palette().highlight():active?playlist_->palette().base():playlist_->palette().alternateBase());
                item->setForeground(assigned?playlist_->palette().highlightedText():playlist_->palette().text());
                item->setFlags(active?Qt::ItemIsEnabled|Qt::ItemIsSelectable:Qt::NoItemFlags);
            }
        }
    }
    void setPlaylistPlayhead(int bar){
        if(!playlist_||bar==playingBar_)return;
        if(playingBar_>=0)playlist_->horizontalHeaderItem(playingBar_)->setText(QString::number(playingBar_+1));
        playingBar_=bar;
        if(bar>=0)playlist_->horizontalHeaderItem(bar)->setText(QString("▶ %1").arg(bar+1));
    }

    QTimer timer_;
    QLabel* catalogStatus_=nullptr;
    uint64_t catalogRevision_=0;
    static Song read(obs_source_t* source){
        Song result;auto* s=obs_source_get_settings(source);decode_song(obs_data_get_string(s,"song"),result);obs_data_release(s);return result;
    }
    unsigned pattern()const{return unsigned(pattern_->currentIndex());}
    void presets(unsigned t){
        QSignalBlocker block(presets_[t]);auto& track=draft_.tracks[t];auto* p=presets_[t];p->clear();
        if(track.engine==clap_engine_id)p->addItem(track.clap_state?"Native snapshot":track.clap_params.empty()?"Plugin default":"Edited patch");
        else if(track.engine==sample_engine_id)p->addItem("Sampler");
        else if(track.engine==bass_engine_id)for(auto& preset:bass_presets)p->addItem(preset.name);
        else for(auto& preset:chip_presets(ChipKind(track.engine-1)))p->addItem(preset.name);
        p->setCurrentIndex(int(track.preset));
    }
    void refresh(){
        for(unsigned r=0;r<song_tracks;++r)for(unsigned c=0;c<song_steps;++c){
            auto v=draft_.patterns[pattern()][r][c];grid_->setCell(r,c,v.note>=0,v.note>=0&&draft_.tracks[r].engine==sample_engine_id&&!draft_.tracks[r].sample.pitched?"Hit":noteName(v.note));
        }
        refreshPlaylist();refreshMixer();
        for(unsigned t=0;t<song_tracks;++t){
            const auto& track=draft_.tracks[t];auto* b=samples_[t];if(!b)continue;
            auto path=QString::fromUtf8(track.sample_path.c_str());
            bool active=track.engine==sample_engine_id;
            const bool clap=track.engine==clap_engine_id;
            sampleEditors_[t]->setEnabled(clap||(active&&!path.isEmpty()));
            sampleEditors_[t]->setText(clap?"Patch":"Edit");
            sampleEditors_[t]->setToolTip(clap?"Edit CLAP instrument parameters":"Edit sample waveform, trim, pitch and envelope");
            b->setText(active&&!path.isEmpty()?QFontMetrics(b->font()).elidedText(QFileInfo(path).fileName(),Qt::ElideMiddle,150):"Load WAV");
            b->setToolTip(active&&!path.isEmpty()?path+"\nClick or drop a WAV to replace.": "Click or drop a local WAV to turn this track into a drum sample.");
        }
        if(roll_){roll_->setRow(rollRow());selectRoll(rollSelected_);}
        save_->setEnabled(draft_!=base_&&valid_song(draft_));

    }
    void populateClap(unsigned t){
        auto* e=engines_[t];QSignalBlocker block(e);
        for(int i=e->count()-1;i>=0;--i)if(e->itemData(i).toUInt()==clap_engine_id)e->removeItem(i);
#ifdef __linux__
        for(const auto& item:read_clap_catalog())if(item.inspected&&item.instrument&&(item.channels==1||item.channels==2)){
            e->addItem(QString::fromStdString(item.name+" · CLAP"),clap_engine_id);
            e->setItemData(e->count()-1,QString::fromStdString(item.effect_id()),Qt::UserRole+1);
        }
#endif
        auto& track=draft_.tracks[t];int index=e->findData(track.engine);
        if(track.engine==clap_engine_id){
            index=e->findData(QString::fromStdString(track.clap_id),Qt::UserRole+1);
            if(index<0){
                e->addItem(QString::fromStdString("Missing CLAP · "+track.clap_id.substr(track.clap_id.find('\t')+1)),clap_engine_id);
                index=e->count()-1;e->setItemData(index,QString::fromStdString(track.clap_id),Qt::UserRole+1);
            }
        }
        e->setCurrentIndex(index);
    }
    void sync(){
        syncing_=true;bpm_->setValue(int(draft_.bpm));swing_->setValue(int(draft_.swing));bars_->setValue(int(draft_.bars));
        for(unsigned t=0;t<song_tracks;++t){auto v=draft_.tracks[t];populateClap(t);presets(t);volumes_[t]->setValue(int(v.volume));}
        for(unsigned i=0;i<song_bars;++i)order_[i]->setCurrentIndex(int(draft_.order[i]));
        syncing_=false;if(shape_)shape_->reloadSketches();refresh();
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
                            [&](uint64_t done,uint64_t total){work->percent=int(done*100/total);return !work->canceled.load();},clap_instrument_allowlist());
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
        if(catalogStatus_&&isVisible()){
            auto scan=CatalogScan::snapshot();
            bool choosing=false;for(auto* engine:engines_)choosing|=engine&&engine->view()->isVisible();
            if(scan.revision!=catalogRevision_&&!choosing){
                catalogRevision_=scan.revision;for(unsigned t=0;t<song_tracks;++t)populateClap(t);refresh();
            }
            if(catalogStatus_->text()!=QString::fromStdString(scan.status))catalogStatus_->setText(QString::fromStdString(scan.status));
        }
        auto* source=obs_weak_source_get_source(weak_);if(!source){close();return;}if(obs_source_removed(source)){obs_source_release(source);close();return;}
        auto current=read(source);bool conflict=current!=base_;
        if(conflict&&draft_==base_){base_=draft_=current;sync();conflict=false;}
        calldata_t d;calldata_init(&d);proc_handler_call(obs_source_get_proc_handler(source),"hyperdsp_composer_status_v1",&d);
        bool playing=calldata_bool(&d,"playing");auto pat=calldata_int(&d,"pattern");
        grid_->setPlayhead(playing&&pat==pattern()?int(calldata_int(&d,"step")):-1);
        if(roll_)roll_->setPlayhead(playing&&pat==pattern()?int(calldata_int(&d,"step")):-1);
        if(shape_)shape_->setPlayback(playing?int(pat):-1,int(calldata_int(&d,"step")),current,
            QString::fromUtf8(calldata_string(&d,"status")?calldata_string(&d,"status"):"")=="Pattern edits queued");
        setPlaylistPlayhead(playing?std::clamp(int(calldata_int(&d,"bar")),0,int(song_bars)-1):-1);
        for(unsigned t=0;t<song_tracks;++t){
            calldata_t meter;calldata_init(&meter);calldata_set_int(&meter,"track",t);
            bool ok=playing&&proc_handler_call(obs_source_get_proc_handler(source),"hyperdsp_composer_meter_v1",&meter)&&calldata_bool(&meter,"valid");
            for(unsigned ch=0;ch<2;++ch){
                double peak=ok?calldata_float(&meter,ch?"right":"left"):0;
                double db=peak>0?20*std::log10(peak):-60;
                if(!std::isfinite(db))db=-60;
                mixerMeter_[t][ch]->setValue(int(std::clamp(db,-60.,0.)+60));
                mixerMeter_[t][ch]->setToolTip(QString("%1 dBFS").arg(std::max(db,-60.),0,'f',1));
            }
            calldata_free(&meter);
        }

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
    explicit ComposerDialog(obs_source_t* source,QWidget* parent=nullptr):QDialog(parent),weak_(obs_source_get_weak_source(source)),base_(read(source)),draft_(base_){
        const bool sequencer=std::string_view(obs_source_get_id(source))=="hyperdsp_sequencer";
        const bool embedded=parent!=nullptr;
        if(embedded)setWindowFlags(Qt::Widget);
        setObjectName(embedded?"hyperdspNativeSongEditor":"hyperdspSongComposer");setWindowTitle(sequencer?"HyperDSP · Sequencer":"HyperDSP · Song Composer");setAttribute(Qt::WA_DeleteOnClose);

        auto* main=new QVBoxLayout(this);
        auto* transport=new QHBoxLayout;
        auto button=[&](const char* name,const char* text,QLayout* layout){auto* b=new QPushButton(text);b->setObjectName(name);b->setAutoDefault(false);layout->addWidget(b);return b;};
        auto spin=[&](const char* name,int min,int max,int value){auto* s=new QSpinBox;s->setObjectName(name);s->setRange(min,max);s->setValue(value);return s;};
        bpm_=spin("songBpm",40,300,120);transport->addWidget(new QLabel("BPM"));transport->addWidget(bpm_);
        swing_=spin("songSwing",0,100,0);swing_->setSuffix("%");swing_->setToolTip("Delay alternating sixteenth notes; 100% delays the offbeat by half a step.");transport->addWidget(new QLabel("Swing"));transport->addWidget(swing_);
        auto* playPattern=button("songPlayPattern","Play pattern",transport);auto* playSong=button("songPlay","Play song",transport);auto* stop=button("songStop","Stop",transport);
        loop_=new QCheckBox("Loop song");transport->addWidget(loop_);transport->addStretch();main->addLayout(transport);
        connect(playPattern,&QPushButton::clicked,this,[this]{send(true,int(pattern()));});connect(playSong,&QPushButton::clicked,this,[this]{send(true,-1);});connect(stop,&QPushButton::clicked,this,[this]{send(false,-1);});
        auto* rack=new QGroupBox("Channel rack");auto* rackLayout=new QVBoxLayout(rack);
        auto* instruments=new QGridLayout;instruments->addWidget(new QLabel("Track"),0,0);instruments->addWidget(new QLabel("Instrument"),0,1);instruments->addWidget(new QLabel("Preset"),0,2);instruments->addWidget(new QLabel("Level %"),0,3);instruments->addWidget(new QLabel("Sample (drop WAV)"),0,4);
        for(unsigned t=0;t<song_tracks;++t){
            instruments->addWidget(new QLabel(QString::number(t+1)),t+1,0);
            auto* e=new QComboBox;e->setObjectName(QString("songEngine%1").arg(t));
            for(unsigned i=0;i<chip_count;++i)e->addItem(chip_names[i],i+1);e->addItem("Bass Finger",bass_engine_id);e->addItem("WAV sampler",sample_engine_id);
            auto* p=new QComboBox;p->setObjectName(QString("songPreset%1").arg(t));
            auto* v=spin(qPrintable(QString("songLevel%1").arg(t)),0,100,80);engines_[t]=e;presets_[t]=p;volumes_[t]=v;
            instruments->addWidget(e,t+1,1);instruments->addWidget(p,t+1,2);instruments->addWidget(v,t+1,3);
            auto* sample=new SampleDropButton(this,[this,t](QString path){
                auto& track=draft_.tracks[t];if(track.sample_path!=path.toUtf8().toStdString())track.sample={};track.sample_path=path.toUtf8().toStdString();track.engine=sample_engine_id;track.preset=0;track.clap_id.clear();track.clap_params.clear();track.clap_state.reset();
                {QSignalBlocker block(engines_[t]);engines_[t]->setCurrentIndex(engines_[t]->findData(sample_engine_id));}
                presets(t);refresh();
            });sample->setObjectName(QString("songSample%1").arg(t));samples_[t]=sample;
            auto* sampleRow=new QHBoxLayout;sampleRow->setContentsMargins(0,0,0,0);sampleRow->addWidget(sample,1);
            auto* edit=button(qPrintable(QString("songEditSample%1").arg(t)),"Edit",sampleRow);
            sampleEditors_[t]=edit;edit->setToolTip("Edit sample waveform, trim, pitch and envelope");
            connect(edit,&QPushButton::clicked,this,[this,t,main,embedded]{
                if(auto* old=findChild<QDialog*>("songSamplerEditor")){old->raise();old->activateWindow();return;}
                auto track=draft_.tracks[t];
                if(auto* old=findChild<QDialog*>("songClapPatchEditor")){old->raise();old->activateWindow();return;}
                if(track.engine==clap_engine_id){
                    auto catalog=read_clap_catalog();
                    auto it=std::find_if(catalog.begin(),catalog.end(),[&](const auto& x){return x.inspected&&x.instrument&&x.effect_id()==track.clap_id;});
                    if(it==catalog.end()){state_->setText("CLAP instrument missing. Scan CLAP and reload instruments first.");return;}
                    auto* editor=new ui::SongClapPatchDialog(*it,track.clap_params,track.clap_state,this,[this,t,track](const ClapPatch& patch,const ClapState& state){
                        auto& current=draft_.tracks[t];
                        if(current.engine!=clap_engine_id||current.clap_id!=track.clap_id||current.clap_params!=track.clap_params||current.clap_state!=track.clap_state)return false;
                        current.clap_params=patch;current.clap_state=state;presets(t);refresh();return true;
                    });
                    if(embedded){
                        auto* tabs=findChild<QTabWidget*>("songEditorTabs");
                        editor->setWindowFlags(Qt::Widget);main->insertWidget(1,editor,1);
                        if(tabs){tabs->hide();connect(editor,&QObject::destroyed,tabs,[tabs]{tabs->show();});}
                    }
                    editor->show();return;
                }
                if(track.engine!=sample_engine_id||track.sample_path.empty())return;
                auto* editor=new ui::SongSamplerDialog(track.sample_path,track.sample,this,[this,t,track](const SampleSettings& next){
                    auto& current=draft_.tracks[t];
                    if(current.engine!=sample_engine_id||current.sample_path!=track.sample_path||current.sample!=track.sample)return false;
                    current.sample=next;refresh();return true;
                });
                if(embedded){
                    auto* tabs=findChild<QTabWidget*>("songEditorTabs");
                    editor->setWindowFlags(Qt::Widget);
                    main->insertWidget(1,editor,1);
                    if(tabs){tabs->hide();connect(editor,&QObject::destroyed,tabs,[tabs]{tabs->show();});}
                }
                editor->show();
            });
            instruments->addLayout(sampleRow,t+1,4);

            connect(e,&QComboBox::currentIndexChanged,this,[this,t](int){if(!syncing_){auto& track=draft_.tracks[t];auto oldId=track.clap_id;
                track.engine=engines_[t]->currentData().toUInt();track.clap_id=track.engine==clap_engine_id?engines_[t]->currentData(Qt::UserRole+1).toString().toStdString():std::string{};
                if(track.clap_id!=oldId||track.engine!=clap_engine_id){track.clap_params.clear();track.clap_state.reset();}track.preset=0;presets(t);refresh();}});
            connect(p,&QComboBox::currentIndexChanged,this,[this,t](int i){if(!syncing_&&i>=0){draft_.tracks[t].preset=unsigned(i);refresh();}});
            connect(v,&QSpinBox::valueChanged,this,[this,t](int i){if(!syncing_){draft_.tracks[t].volume=unsigned(i);refresh();}});
        }
        rackLayout->addLayout(instruments);
#ifdef __linux__
        auto* clapRow=new QHBoxLayout;auto* scan=button("songScanClap","Scan CLAP",clapRow);auto* reloadClap=button("songReloadClap","Reload instruments",clapRow);clapRow->addStretch();rackLayout->addLayout(clapRow);
        catalogStatus_=new QLabel(QString::fromStdString(CatalogScan::status()));catalogStatus_->setObjectName("songClapScanStatus");catalogStatus_->setWordWrap(true);rackLayout->addWidget(catalogStatus_);
        catalogRevision_=CatalogScan::snapshot().revision;
        connect(scan,&QPushButton::clicked,this,[this]{catalogStatus_->setText(QString::fromStdString(CatalogScan::start_clap()));});
        connect(reloadClap,&QPushButton::clicked,this,[this]{for(unsigned t=0;t<song_tracks;++t)populateClap(t);refresh();catalogStatus_->setText(QString::fromStdString(CatalogScan::status()));});
#endif
        auto* brush=new QHBoxLayout;
        pattern_=new QComboBox;pattern_->setObjectName("songPattern");for(unsigned i=0;i<song_patterns;++i)pattern_->addItem(QString("Pattern %1").arg(i+1));
        note_=spin("songNote",0,127,60);velocity_=spin("songVelocity",1,127,100);
        brush->addWidget(pattern_);brush->addWidget(new QLabel("Paint note (MIDI)"));brush->addWidget(note_);brush->addWidget(new QLabel("Velocity"));brush->addWidget(velocity_);
        auto* copy=button("songCopyPattern","Copy",brush);paste_=button("songPastePattern","Paste",brush);
        paste_->setEnabled(false);copy->setToolTip("Copy the selected pattern, including all four tracks.");
        paste_->setToolTip("Replace the selected draft pattern with the copied pattern. Save or Play to commit.");
        connect(copy,&QPushButton::clicked,this,[this]{copied_=draft_.patterns[pattern()];copiedShapes_=draft_.shapes[pattern()];paste_->setEnabled(true);});
        connect(paste_,&QPushButton::clicked,this,[this]{if(copied_){draft_.patterns[pattern()]=*copied_;draft_.shapes[pattern()]=copiedShapes_;if(shape_)shape_->reloadSketches();refresh();}});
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
        grid_=new ui::StepGrid(song_tracks,song_steps,this);rackLayout->addWidget(grid_);
        auto* tabs=new QTabWidget;tabs->setObjectName("songEditorTabs");tabs->addTab(rack,"Channel rack");
        auto* rollPage=new QWidget;auto* rollLayout=new QVBoxLayout(rollPage);
        auto* rollBar=new QHBoxLayout;rollTrack_=new QComboBox;rollTrack_->setObjectName("songRollTrack");
        for(unsigned t=0;t<song_tracks;++t)rollTrack_->addItem(QString("Track %1").arg(t+1));
        rollBar->addWidget(rollTrack_);
        auto* rollPattern=new QComboBox;for(unsigned i=0;i<song_patterns;++i)rollPattern->addItem(QString("Pattern %1").arg(i+1));
        rollBar->addWidget(rollPattern);
        connect(pattern_,&QComboBox::currentIndexChanged,rollPattern,&QComboBox::setCurrentIndex);
        connect(rollPattern,&QComboBox::currentIndexChanged,pattern_,&QComboBox::setCurrentIndex);
        rollStep_=spin("songRollStep",1,16,1);rollPitch_=spin("songRollPitch",0,127,60);
        rollLength_=spin("songRollLength",1,64,3);rollVelocity_=spin("songRollVelocity",1,127,100);
        for(auto pair:{std::pair<const char*,QSpinBox*>{"Step",rollStep_},{"Pitch",rollPitch_},{"Length (1/64 bar)",rollLength_},{"Velocity",rollVelocity_}}){
            rollBar->addWidget(new QLabel(pair.first));rollBar->addWidget(pair.second);
        }
        rollInsert_=button("songRollInsert","Add / update",rollBar);rollDelete_=button("songRollDelete","Delete",rollBar);
        rollLayout->addLayout(rollBar);
        auto* harmony=new QHBoxLayout;harmony->addWidget(new QLabel("Chord"));
        rollChord_=new QComboBox;rollChord_->setObjectName("songRollChord");for(auto name:song_chord_names)rollChord_->addItem(name);
        rollChord_->setToolTip("Place a chord stack sharing the root note's velocity and duration. Uses available native chip voices.");harmony->addWidget(rollChord_);harmony->addStretch();
        rollLayout->addLayout(harmony);
        auto* scroll=new QScrollArea;roll_=new ui::PianoRoll;roll_->setObjectName("songPianoRoll");scroll->setWidget(roll_);scroll->setWidgetResizable(true);
        scroll->setMinimumHeight(260);rollLayout->addWidget(scroll,1);
        rollInfo_=new QLabel;rollInfo_->setWordWrap(true);rollLayout->addWidget(rollInfo_);
        tabs->addTab(rollPage,"Piano roll");
        auto* mixerPage=new QWidget;auto* mixerLayout=new QVBoxLayout(mixerPage);
        auto* mixerHint=new QLabel("Live mixer · changes are saved immediately. Other draft edits remain unsaved.");mixerHint->setWordWrap(true);mixerLayout->addWidget(mixerHint);
        auto* strips=new QHBoxLayout;
        for(unsigned t=0;t<song_tracks;++t){
            auto* strip=new QGroupBox;auto* column=new QVBoxLayout(strip);
            auto* title=new QLabel;title->setAlignment(Qt::AlignCenter);title->setWordWrap(true);mixerName_[t]=title;column->addWidget(title);
            auto* center=new QHBoxLayout;
            auto* fader=new QSlider(Qt::Vertical);fader->setRange(0,100);fader->setTracking(false);fader->setMinimumHeight(115);fader->setObjectName(QString("songMixerVolume%1").arg(t));
            fader->setAccessibleName(QString("Track %1 volume").arg(t+1));mixerVolume_[t]=fader;center->addWidget(fader,1,Qt::AlignHCenter);
            for(unsigned ch=0;ch<2;++ch){
                auto* m=new QProgressBar;m->setOrientation(Qt::Vertical);m->setRange(0,60);m->setTextVisible(false);m->setFixedWidth(12);
                m->setMinimumHeight(115);m->setObjectName(QString("songMixerMeter%1%2").arg(t).arg(ch?"R":"L"));m->setAccessibleName(ch?"Right peak meter":"Left peak meter");
                mixerMeter_[t][ch]=m;center->addWidget(m);
            }
            column->addLayout(center);
            auto* label=new QLabel;label->setAlignment(Qt::AlignCenter);column->addWidget(label);
            auto* pan=spin(qPrintable(QString("songMixerPan%1").arg(t)),-100,100,0);pan->setPrefix("Pan ");mixerPan_[t]=pan;column->addWidget(pan);
            auto* flags=new QHBoxLayout;
            auto* mute=button(qPrintable(QString("songMixerMute%1").arg(t)),"Mute",flags);mute->setCheckable(true);mixerMute_[t]=mute;
            auto* solo=button(qPrintable(QString("songMixerSolo%1").arg(t)),"Solo",flags);solo->setCheckable(true);mixerSolo_[t]=solo;
            column->addLayout(flags);strips->addWidget(strip,1);
            // Label tracks the same rack level, including programmatic reloads.
            connect(fader,&QSlider::valueChanged,this,[this,t,label](int v){label->setText(QString("%1%").arg(v));changeMixer(t,&SongTrack::volume,unsigned(v));});
            connect(pan,&QSpinBox::valueChanged,this,[this,t](int v){changeMixer(t,&SongTrack::pan,v);});
            connect(mute,&QPushButton::toggled,this,[this,t](bool v){changeMixer(t,&SongTrack::mute,v);});
            connect(solo,&QPushButton::toggled,this,[this,t](bool v){changeMixer(t,&SongTrack::solo,v);});
            // Blocked signals in refreshMixer must still update the readout.
            mixerVolumeLabel_[t]=label;
        }
        mixerLayout->addLayout(strips);mixerLayout->addStretch();tabs->addTab(mixerPage,"Mixer");
        shape_=new ui::ShapeSequencer(draft_.shapes,[this](unsigned p,unsigned t,const ShapeRow& row,std::optional<int> pan){
            draft_.patterns[p][t]=row;
            if(pan)draft_.tracks[t].pan=*pan;
            refresh();
        },[this]{save_->setEnabled(draft_!=base_&&valid_song(draft_));},tabs);
        tabs->addTab(shape_,"Shape sequencer");
        connect(pattern_,&QComboBox::currentIndexChanged,shape_->patternPicker(),&QComboBox::setCurrentIndex);
        connect(shape_->patternPicker(),&QComboBox::currentIndexChanged,pattern_,&QComboBox::setCurrentIndex);
        main->addWidget(tabs);
        roll_->setCallbacks([this](const ui::PianoRoll::Row& row,int i){rollRow()=row;if(i>=0)rollSelected_=i;refresh();},[this](int i){selectRoll(i);});
        connect(rollTrack_,&QComboBox::currentIndexChanged,this,[this](int){roll_->cancelGesture();rollSelected_=0;refresh();});
        connect(rollStep_,&QSpinBox::valueChanged,this,[this](int i){selectRoll(i-1);});
        connect(velocity_,&QSpinBox::valueChanged,roll_,&ui::PianoRoll::setVelocity);
        auto editSelected=[this]{auto& v=rollRow()[rollSelected_];if(v.note>=0){v={rollPitch_->value(),rollVelocity_->value(),rollLength_->value(),SongChord(rollChord_->currentIndex())};refresh();}};
        connect(rollPitch_,&QSpinBox::valueChanged,this,[editSelected](int){editSelected();});
        connect(rollLength_,&QSpinBox::valueChanged,this,[this,editSelected](int n){roll_->setLength(n);editSelected();});
        connect(rollVelocity_,&QSpinBox::valueChanged,this,[this,editSelected](int n){roll_->setVelocity(n);editSelected();});
        connect(rollChord_,&QComboBox::currentIndexChanged,this,[this,editSelected](int c){roll_->setChord(SongChord(c));editSelected();});
        connect(rollInsert_,&QPushButton::clicked,this,[this]{rollRow()[rollSelected_]={rollPitch_->value(),rollVelocity_->value(),rollLength_->value(),SongChord(rollChord_->currentIndex())};refresh();});
        connect(rollDelete_,&QPushButton::clicked,this,[this]{rollRow()[rollSelected_]={};refresh();});
        connect(tabs,&QTabWidget::currentChanged,this,[scroll](int i){if(i==1&&scroll->verticalScrollBar()->value()==0)scroll->ensureVisible(0,(127-60)*ui::PianoRoll::rowHeight,0,120);});

        grid_->setAction([this](unsigned r,unsigned c,bool on){draft_.patterns[pattern()][r][c]={on?note_->value():-1,velocity_->value()};refresh();});
        connect(pattern_,&QComboBox::currentIndexChanged,this,[this](int){roll_->cancelGesture();refresh();});
        connect(clear,&QPushButton::clicked,this,[this]{draft_.patterns[pattern()]={};draft_.shapes[pattern()]={};if(shape_)shape_->reloadSketches();refresh();});
        auto* playlist=new QGroupBox("Song playlist · one pattern per bar");auto* arrangement=new QVBoxLayout(playlist);
        auto* arrangeBar=new QHBoxLayout;bars_=spin("songBars",1,song_bars,4);
        arrangeBar->addWidget(new QLabel("Length (bars)"));arrangeBar->addWidget(bars_);
        arrangeBar->addWidget(new QLabel("Click a pattern lane at a bar to arrange it."),1);
        auto* exact=new QCheckBox("Bar assignments");arrangeBar->addWidget(exact);arrangement->addLayout(arrangeBar);
        playlist_=new QTableWidget(song_patterns,song_bars);playlist_->setObjectName("songPlaylist");
        playlist_->setAccessibleName("Song arrangement, rows are patterns and columns are bars");
        playlist_->setEditTriggers(QAbstractItemView::NoEditTriggers);playlist_->setSelectionMode(QAbstractItemView::SingleSelection);
        playlist_->horizontalHeader()->setSectionResizeMode(QHeaderView::Fixed);playlist_->horizontalHeader()->setDefaultSectionSize(36);
        playlist_->verticalHeader()->setSectionResizeMode(QHeaderView::Fixed);playlist_->verticalHeader()->setDefaultSectionSize(23);
        playlist_->setMinimumHeight(240);playlist_->setMaximumHeight(260);
        for(unsigned p=0;p<song_patterns;++p){
            playlist_->setVerticalHeaderItem(int(p),new QTableWidgetItem(QString("P%1").arg(p+1)));
            for(unsigned bar=0;bar<song_bars;++bar){
                auto* cell=new QTableWidgetItem;cell->setTextAlignment(Qt::AlignCenter);playlist_->setItem(int(p),int(bar),cell);
                if(!p)playlist_->setHorizontalHeaderItem(int(bar),new QTableWidgetItem(QString::number(bar+1)));
            }
        }
        arrangement->addWidget(playlist_);
        auto* exactPage=new QWidget;auto* list=new QGridLayout(exactPage);
        for(unsigned i=0;i<song_bars;++i){
            auto* p=new QComboBox;p->setObjectName(QString("songBar%1").arg(i));for(unsigned n=0;n<song_patterns;++n)p->addItem(QString("P%1").arg(n+1));order_[i]=p;
            list->addWidget(new QLabel(QString::number(i+1)),int(i/8)*2,int(i%8));list->addWidget(p,1+int(i/8)*2,int(i%8));
            connect(p,&QComboBox::currentIndexChanged,this,[this,i](int n){if(!syncing_&&n>=0){draft_.order[i]=unsigned(n);refresh();}});
        }
        arrangement->addWidget(exactPage);exactPage->hide();connect(exact,&QCheckBox::toggled,exactPage,&QWidget::setVisible);
        auto assign=[this](int p,int bar){if(p>=0&&p<int(song_patterns)&&bar>=0&&bar<int(draft_.bars)){draft_.order[bar]=unsigned(p);refresh();}};
        connect(playlist_,&QTableWidget::cellClicked,this,assign);connect(playlist_,&QTableWidget::cellActivated,this,assign);
        main->addWidget(playlist);
        if(embedded||sequencer){
            auto* viewBar=new QHBoxLayout;
            if(!sequencer){
                auto* editPatterns=new QPushButton("Edit local patterns");editPatterns->setObjectName("songEditLocalPatterns");editPatterns->setCheckable(true);
                auto* sources=new QComboBox;sources->setObjectName("songSequencerPicker");
                auto* rescan=new QPushButton("Refresh");rescan->setObjectName("songRefreshSequencers");
                auto* import=new QPushButton("Import saved patterns");import->setObjectName("songImportSequencer");
                auto populate=[sources,import]{
                    auto selected=sources->currentData();sources->clear();
                    obs_enum_sources([](void* ctx,obs_source_t* s){
                        if(!obs_source_removed(s)&&std::string_view(obs_source_get_id(s))=="hyperdsp_sequencer"){
                            static_cast<QComboBox*>(ctx)->addItem(QString::fromUtf8(obs_source_get_name(s)),QString::fromUtf8(obs_source_get_uuid(s)));
                        }
                        return true;
                    },sources);
                    int index=sources->findData(selected);if(index>=0)sources->setCurrentIndex(index);
                    import->setEnabled(sources->count()>0);
                };
                populate();connect(rescan,&QPushButton::clicked,this,populate);
                import->setToolTip("Copy saved patterns, instruments, mixer, tempo and swing from the selected sequencer. Preserve this song's bar arrangement. Save or Play to commit; mute/stop the sequencer to avoid double playback.");
                connect(import,&QPushButton::clicked,this,[this,sources]{
                    auto id=sources->currentData().toString().toUtf8();
                    auto* selected=obs_get_source_by_uuid(id.constData());if(!selected)return;
                    Song incoming;auto* settings=obs_source_get_settings(selected);
                    bool valid=!obs_source_removed(selected)&&std::string_view(obs_source_get_id(selected))=="hyperdsp_sequencer"&&decode_song(obs_data_get_string(settings,"song"),incoming);
                    obs_data_release(settings);obs_source_release(selected);
                    if(!valid)return;
                    // Import is an explicit draft replacement, not a runtime
                    // dependency. Keep the current arrangement and source ID.
                    draft_.patterns=incoming.patterns;draft_.shapes=incoming.shapes;draft_.tracks=incoming.tracks;draft_.bpm=incoming.bpm;draft_.swing=incoming.swing;sync();
                });
                viewBar->addWidget(new QLabel("Sequencer"));viewBar->addWidget(sources,1);viewBar->addWidget(rescan);viewBar->addWidget(import);viewBar->addWidget(editPatterns);
                tabs->hide();playPattern->hide();
                connect(editPatterns,&QPushButton::toggled,this,[tabs,playlist,playPattern,playSong](bool edit){
                    tabs->setVisible(edit);playlist->setVisible(!edit);playPattern->setVisible(edit);playSong->setVisible(!edit);
                });
            }else{
                playlist->hide();playSong->hide();loop_->hide();
                viewBar->addWidget(new QLabel("Write and audition patterns here. Import saved patterns into Song Composer."));viewBar->addStretch();
            }
            main->insertLayout(1,viewBar);
        }

        auto* footer=new QHBoxLayout;state_=new QLabel;state_->setWordWrap(true);footer->addWidget(state_,1);
        auto* importMusic=button("songImportMusic","Import music",footer);
        importMusic->setToolTip("Preview local MIDI or Basic Pitch audio transcription, then replace only the editable draft.");
        connect(importMusic,&QPushButton::clicked,this,[this]{
            ui::SongMidiImportDialog dialog(draft_,this);
            if(dialog.exec()==QDialog::Accepted){draft_=dialog.importPlan().song;pattern_->setCurrentIndex(0);sync();}
        });
        if(sequencer)importMusic->hide();
        auto* exportButton=button("songExportMidi","Export MIDI",footer);
        exportButton->setToolTip("Export the current draft arrangement, without saving or changing playback.");
        connect(exportButton,&QPushButton::clicked,this,[this]{exportMidi();});
        auto* wavButton=button("songExportWav","Export WAV",footer);
        wavButton->setToolTip("Render the current draft to stereo 48 kHz WAV using the actual instruments.");
        connect(wavButton,&QPushButton::clicked,this,[this]{exportWav();});
        auto* analyze=button("songAnalyze","Analyze song",footer);
        analyze->setToolTip("Analyze an offline render of the current draft with local Songsee.");
        if(sequencer){exportButton->hide();wavButton->hide();analyze->hide();}
        connect(analyze,&QPushButton::clicked,this,[this]{
            if(auto* previous=findChild<QDialog*>("songAnalysis")){previous->raise();previous->activateWindow();return;}
            auto* viewer=new ui::SongAnalysisDialog(draft_,this);viewer->show();
        });
        auto* reload=button("songReload","Reload",footer);save_=button("songSave",sequencer?"Save patterns":"Save song",footer);save_->setToolTip("Save note edits live at the next step. Tempo, swing, instrument, chord voice-mode or arrangement changes stop playback.");main->addLayout(footer);
        connect(reload,&QPushButton::clicked,this,[this]{if(auto* s=obs_weak_source_get_source(weak_)){base_=draft_=read(s);obs_source_release(s);sync();}});
        connect(save_,&QPushButton::clicked,this,[this]{save();});
        connect(swing_,&QSpinBox::valueChanged,this,[this](int n){if(!syncing_){draft_.swing=unsigned(n);refresh();}});
        connect(bpm_,&QSpinBox::valueChanged,this,[this](int n){if(!syncing_){draft_.bpm=unsigned(n);refresh();}});
        connect(bars_,&QSpinBox::valueChanged,this,[this](int n){if(!syncing_){draft_.bars=unsigned(n);refresh();}});
        connect(&wavTimer_,&QTimer::timeout,this,[this]{
            if(!wavJob_)return;
            if(wavJob_->finished.load()){finishWav();return;}
            if(wavProgress_){if(wavProgress_->wasCanceled())wavJob_->canceled=true;else wavProgress_->setValue(wavJob_->percent.load());}
        });
        sync();timer_.setInterval(80);connect(&timer_,&QTimer::timeout,this,[this]{poll();});timer_.start();if(!embedded)resize(1080,sizeHint().height());
    }
    ~ComposerDialog()override{wavTimer_.stop();wavJob_.reset();obs_weak_source_release(weak_);}
    bool saveForNative(){
        if(auto* sampler=findChild<QDialog*>("songSamplerEditor");sampler&&sampler->isVisible()){
            state_->setText("Apply or cancel the sampler edits before closing.");return false;
        }
        if(auto* patch=findChild<QDialog*>("songClapPatchEditor");patch&&patch->isVisible()){
            state_->setText("Apply or cancel the CLAP patch edits before closing.");return false;
        }
        return save();
    }
    bool matches(obs_source_t* s){auto* w=obs_source_get_weak_source(s);bool match=w==weak_;obs_weak_source_release(w);return match;}
};
std::vector<QPointer<ComposerDialog>> dialogs;
void scanProperties();
class PropertyWatcher : public QObject {
    bool pending_=false;
    void schedule(){
        if(pending_)return;
        pending_=true;
        QTimer::singleShot(0,this,[this]{pending_=false;scanProperties();});
    }
public:
    explicit PropertyWatcher(QObject* parent):QObject(parent){}
    bool eventFilter(QObject* obj,QEvent* ev)override{
        const auto type=ev->type();
        if(type==QEvent::Show){
            if(obj->inherits("OBSBasicProperties"))schedule();
        }else if(type==QEvent::ChildAdded){
            if(auto* child=static_cast<QChildEvent*>(ev)->child();child&&(child->inherits("OBSBasicProperties")||obj->inherits("OBSBasicProperties")))
                schedule();
        }else if(type==QEvent::Hide||type==QEvent::Close){
            if(obj->inherits("OBSBasicProperties"))schedule();
        }
        return QObject::eventFilter(obj,ev);
    }
};
QPointer<PropertyWatcher> propertyWatcher;
struct NativePanel{
    QPointer<QDialog> host;
    QPointer<ComposerDialog> editor;
    QPointer<QWidget> view,preview;
    QPointer<QPushButton> nativeOk,proxyOk;
    bool okDefault=false;
    bool viewVisible=false,previewVisible=false;
};
std::vector<NativePanel> panels;
obs_source_t* propertyOwner(QDialog* host){
    auto* locale=obs_frontend_get_locale_string("Basic.PropertiesWindow");
    QString format=locale?QString::fromUtf8(locale):QString{};
    if(!format.contains("%1"))return nullptr;
    struct Match{QString title,format;obs_source_t* source=nullptr;bool ambiguous=false;} match{host->windowTitle(),format};
    obs_enum_sources([](void* ctx,obs_source_t* source){
        auto& m=*static_cast<Match*>(ctx);
        if(!obs_source_removed(source)&&m.format.arg(QString::fromUtf8(obs_source_get_name(source)))==m.title){
            if(m.source)m.ambiguous=true;else m.source=obs_source_get_ref(source);
        }
        return true;
    },&match);
    if(!match.source)return nullptr;
    auto id=std::string_view(obs_source_get_id(match.source));
    if(match.ambiguous||(id!="hyperdsp_song_composer"&&id!="hyperdsp_sequencer")){obs_source_release(match.source);return nullptr;}
    return match.source;
}
void removePanel(NativePanel& p){
    if(p.proxyOk)delete p.proxyOk.data();
    if(p.nativeOk){p.nativeOk->show();p.nativeOk->setDefault(p.okDefault);}
    if(p.editor)delete p.editor.data();
    if(p.view)p.view->setVisible(p.viewVisible);
    if(p.preview)p.preview->setVisible(p.previewVisible);
}
void scanProperties(){
    for(auto it=panels.begin();it!=panels.end();){
        if(!it->host){it=panels.erase(it);continue;}
        if(!it->editor||!it->host->isVisible()){removePanel(*it);it=panels.erase(it);continue;}
        auto* source=propertyOwner(it->host);
        bool same=source&&it->editor->matches(source);if(source)obs_source_release(source);
        if(!same){removePanel(*it);it=panels.erase(it);}else ++it;
    }
    for(auto* window:QApplication::topLevelWidgets()){
        auto* host=qobject_cast<QDialog*>(window);
        if(!host||!host->isVisible()||!host->inherits("OBSBasicProperties"))continue;
        if(std::any_of(panels.begin(),panels.end(),[host](const NativePanel& p){return p.host==host;}))continue;
        auto* frame=host->findChild<QFrame*>("propertiesFrame");
        auto* preview=host->findChild<QFrame*>("previewFrame");
        auto* layout=frame?qobject_cast<QBoxLayout*>(frame->layout()):nullptr;
        auto* box=host->findChild<QDialogButtonBox*>("buttonBox");
        QWidget* view=nullptr;
        if(frame)for(auto* child:frame->findChildren<QWidget*>())if(child->inherits("OBSPropertiesView")){if(view){view=nullptr;break;}view=child;}
        if(!layout||!view||!box||!box->button(QDialogButtonBox::Ok))continue;
        auto* source=propertyOwner(host);if(!source)continue;
        const bool seq=std::string_view(obs_source_get_id(source))=="hyperdsp_sequencer";
        const auto hint=seq?QStringLiteral("Four instruments · eight patterns. Edit the sequencer here."):QStringLiteral("Arrange patterns into a song. Edit the composer here.");
        bool matchedHint=false;
        for(auto* label:view->findChildren<QLabel*>())if(label->text()==hint){matchedHint=true;break;}
        if(!matchedHint){obs_source_release(source);continue;}
        // Bind the editor to the source's weak reference; no private OBS
        // C++ ABI dependency. Keep native Properties buttons/rollback.
        for(auto& d:dialogs)if(d&&d->matches(source))d->close();
        NativePanel panel;panel.host=host;panel.view=view;panel.preview=preview;
        panel.viewVisible=!view->isHidden();panel.previewVisible=preview&&!preview->isHidden();
        panel.editor=new ComposerDialog(source,frame);obs_source_release(source);
        view->hide();if(preview)preview->hide();
        layout->addWidget(panel.editor,1);panel.editor->show();
        // The native OK path must see committed settings before OBS
        // captures its undo/close state. Keep the original button and
        // its connections; a proxy validates/saves then invokes it.
        panel.nativeOk=box->button(QDialogButtonBox::Ok);panel.okDefault=panel.nativeOk->isDefault();
        auto* confirm=new QPushButton(panel.nativeOk->text(),box);confirm->setObjectName("hyperdspNativeSongOk");
        box->addButton(confirm,QDialogButtonBox::ActionRole);panel.proxyOk=confirm;
        panel.nativeOk->setDefault(false);panel.nativeOk->hide();confirm->setAutoDefault(true);confirm->setDefault(true);
        QObject::connect(confirm,&QPushButton::clicked,panel.editor,[editor=panel.editor,ok=panel.nativeOk]{
            if(editor&&ok&&editor->saveForNative())ok->click();
        });

        host->resize(std::max(host->width(),1100),std::max(host->height(),540));
        panels.push_back(panel);
    }
}
}
void register_song_properties(){
    auto* app=qobject_cast<QApplication*>(QCoreApplication::instance());
    if(!app||!obs_frontend_get_main_window()||propertyWatcher)return;
    propertyWatcher=new PropertyWatcher(app);
    app->installEventFilter(propertyWatcher);
    scanProperties();
}
void show_song_composer(obs_source_t* source){
    auto* app=qobject_cast<QApplication*>(QCoreApplication::instance());if(!app||!source||QThread::currentThread()!=app->thread())return;
    // The native scanner normally mounts automatically. The explicit
    // button remains an escape hatch on an unsupported host layout.
    for(auto& p:panels)if(p.editor&&p.editor->matches(source)){p.host->raise();p.host->activateWindow();return;}
    std::erase_if(dialogs,[](const auto& p){return p.isNull();});for(auto& d:dialogs)if(d&&d->matches(source)){d->show();d->raise();d->activateWindow();return;}
    auto* d=new ComposerDialog(source);dialogs.emplace_back(d);d->show();
}
void close_song_composers(){if(propertyWatcher){if(auto* app=QCoreApplication::instance())app->removeEventFilter(propertyWatcher);delete propertyWatcher.data();propertyWatcher=nullptr;}for(auto& p:panels)removePanel(p);panels.clear();for(auto& d:dialogs)if(d)delete d.data();dialogs.clear();}
}
