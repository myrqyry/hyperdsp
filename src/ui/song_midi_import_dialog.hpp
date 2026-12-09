#pragma once
#include "framework/dsp/song_midi_import.hpp"
#include <QDialog>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QComboBox>
#include <QProcess>
#include <QStandardPaths>
#include <QDoubleSpinBox>
#include <QTemporaryDir>
#include <QTimer>
#include <QTableWidget>
#include <QHeaderView>
#include <memory>
namespace hyperdsp::ui {
class SongMidiImportDialog final:public QDialog{
    const Song original_;
    std::vector<ImportedNote> notes_;
    std::optional<MidiImportPlan> plan_;
    QLineEdit *midi_,*audio_,*worker_,*model_,*scratch_;
    QSpinBox* bpm_;
    QDoubleSpinBox *frame_,*onset_;
    QSpinBox* minimum_;
    QComboBox* device_;
    QLabel* status_;
    QTableWidget* table_;
    QPushButton *preview_,*transcribe_,*apply_;
    QProcess* process_;
    QTimer deadline_;
    std::unique_ptr<QTemporaryDir> temporary_;
    bool timedOut_=false,decoding_=false;
    QString workerPath_;QStringList workerArgs_;QString diagnostic_;
    static QLineEdit* pathRow(QFormLayout* form,QWidget* parent,const QString& label,const char* id,const QString& filter,bool dir=false){
        auto* row=new QWidget(parent);auto* layout=new QHBoxLayout(row);layout->setContentsMargins(0,0,0,0);
        auto* edit=new QLineEdit(row);edit->setObjectName(id);layout->addWidget(edit,1);
        auto* browse=new QPushButton("Browse…",row);browse->setAutoDefault(false);layout->addWidget(browse);
        QObject::connect(browse,&QPushButton::clicked,row,[edit,parent,label,filter,dir]{
            if(edit->isReadOnly())return;
            auto path=dir?QFileDialog::getExistingDirectory(parent,label,edit->text()):QFileDialog::getOpenFileName(parent,label,edit->text(),filter);
            if(!path.isEmpty())edit->setText(path);
        });
        form->addRow(label,row);return edit;
    }
    void clearPlan(){plan_.reset();apply_->setEnabled(false);table_->setRowCount(0);status_->setText("Preview required.");}
    void showPlan(){
        clearPlan();
        try{
            plan_=plan_midi_import(original_,notes_,unsigned(bpm_->value()));
            table_->setRowCount(0);
            for(unsigned bar=0;bar<plan_->song.bars;++bar)for(unsigned step=0;step<song_steps;++step)for(unsigned lane=0;lane<song_tracks;++lane){
                auto n=plan_->song.patterns[bar][lane][step];if(n.note<0)continue;
                int row=table_->rowCount();table_->insertRow(row);
                const QString values[]={QString::number(bar+1),QString::number(step+1),QString::number(lane+1),QString::number(n.note),QString::number(n.velocity),QString::number(n.length/4.0)};
                for(int col=0;col<6;++col)table_->setItem(row,col,new QTableWidgetItem(values[col]));
            }
            status_->setText(QString("%1 input notes · %2 bars · %3 bar-boundary retriggers · maximum timing adjustment %4 ms. Replaces all draft patterns, sketches and arrangement; keeps instruments/mixer (including mutes). Swing reset to zero. MIDI instruments, controllers, pitch bend and tempo changes are not retained (note times use the tempo map).")
                .arg(plan_->notes).arg(plan_->song.bars).arg(plan_->splits).arg(plan_->max_error_ms,0,'f',1));
            apply_->setEnabled(true);
        }catch(const std::exception& e){status_->setText(QString::fromUtf8(e.what()));}
    }
    void readMidi(const QString& path){
        clearPlan();notes_.clear();
        QFile file(path);
        if(!file.open(QIODevice::ReadOnly)||file.size()>4*1024*1024){status_->setText("Cannot read MIDI file (maximum 4 MiB).");return;}
        try{
            auto bytes=file.read(4*1024*1024+1);
            notes_=decode_midi_notes(std::string_view(bytes.constData(),size_t(bytes.size())));
            showPlan();
        }catch(const std::exception& e){status_->setText(QString::fromUtf8(e.what()));}
    }
    void busy(bool yes){
        preview_->setEnabled(!yes);transcribe_->setEnabled(!yes);bpm_->setEnabled(!yes);
        for(auto* edit:{midi_,audio_,worker_,model_,scratch_})edit->setReadOnly(yes);
        device_->setEnabled(!yes);frame_->setEnabled(!yes);onset_->setEnabled(!yes);minimum_->setEnabled(!yes);
        apply_->setEnabled(!yes&&plan_.has_value());
    }
    void finishProcess(bool success){
        deadline_.stop();
        diagnostic_=(diagnostic_+QString::fromUtf8(process_->readAllStandardError())).right(2048);
        process_->readAllStandardOutput();
        if(success&&temporary_)readMidi(temporary_->filePath("transcribed.mid"));
        else status_->setText(timedOut_?"Transcription exceeded the five-minute limit.":"Local transcription failed. "+diagnostic_);
        temporary_.reset();busy(false);
    }
    void startTranscription(){
        clearPlan();notes_.clear();
        if(!QFileInfo(worker_->text()).isExecutable()||!QFileInfo(model_->text()).isFile()||!QFileInfo(audio_->text()).isFile()||!QFileInfo(scratch_->text()).isDir()){
            status_->setText("Choose the trusted local Sound worker, ONNX model, recording, and scratch directory.");return;
        }
        temporary_=std::make_unique<QTemporaryDir>(QDir(scratch_->text()).filePath("hyperdsp-pitch-XXXXXX"));
        if(!temporary_->isValid()){temporary_.reset();status_->setText("Cannot create local scratch directory.");return;}
        const auto ffmpeg=QStandardPaths::findExecutable("ffmpeg");
        if(ffmpeg.isEmpty()){temporary_.reset();status_->setText("FFmpeg is required for local audio decoding.");return;}
        workerPath_=QFileInfo(worker_->text()).absoluteFilePath();
        workerArgs_={QFileInfo(model_->text()).absoluteFilePath(),temporary_->filePath("input.f32"),temporary_->filePath("transcribed.mid"),device_->currentData().toString(),QString::number(frame_->value()),QString::number(onset_->value()),QString::number(minimum_->value())};
        process_->setProgram(ffmpeg);
        process_->setArguments({"-nostdin","-v","error","-protocol_whitelist","file,pipe","-i",QFileInfo(audio_->text()).absoluteFilePath(),"-map","0:a:0","-vn","-t","600.1","-ar","22050","-ac","1","-f","f32le",temporary_->filePath("input.f32")});
        timedOut_=false;decoding_=true;diagnostic_.clear();busy(true);status_->setText("Decoding audio locally…");deadline_.start(300000);process_->start();
    }
public:
    explicit SongMidiImportDialog(const Song& original,QWidget* parent):QDialog(parent),original_(original){
        setObjectName("songMidiImportDialog");setWindowTitle("Import music");resize(650,580);
        auto* layout=new QVBoxLayout(this);auto* intro=new QLabel("Import a MIDI recording or transcribe an audio file with a trusted local LLL.Sound Basic Pitch utility. Review the quantized notes before replacing the current draft.");intro->setWordWrap(true);layout->addWidget(intro);
        auto* form=new QFormLayout;layout->addLayout(form);
        midi_=pathRow(form,this,"MIDI file","songImportMidiPath","MIDI (*.mid *.midi)");
        preview_=new QPushButton("Preview MIDI");preview_->setObjectName("songImportPreview");form->addRow("",preview_);
        audio_=pathRow(form,this,"Audio file","songImportAudioPath","Audio files (*.wav *.flac *.mp3 *.ogg *.m4a);;All files (*)");
        worker_=pathRow(form,this,"Sound worker","songImportWorker","All files (*)");
        model_=pathRow(form,this,"Basic Pitch model","songImportModel","ONNX (*.onnx)");
        scratch_=pathRow(form,this,"Scratch directory","songImportScratch",{},true);scratch_->setText(QDir::tempPath());
        device_=new QComboBox;device_->setObjectName("songImportDevice");device_->addItem("CPU","--cpu");device_->addItem("CUDA hybrid (CPU graph ops allowed)","--cuda-hybrid");form->addRow("Inference device",device_);
        frame_=new QDoubleSpinBox;frame_->setRange(.05,.95);frame_->setSingleStep(.05);frame_->setValue(.3);form->addRow("Frame threshold",frame_);
        onset_=new QDoubleSpinBox;onset_->setRange(.05,.95);onset_->setSingleStep(.05);onset_->setValue(.5);form->addRow("Onset threshold",onset_);
        minimum_=new QSpinBox;minimum_->setRange(0,1000);minimum_->setValue(128);minimum_->setSuffix(" ms");form->addRow("Minimum note",minimum_);
        transcribe_=new QPushButton("Transcribe audio and preview");transcribe_->setObjectName("songImportTranscribe");form->addRow("",transcribe_);
        bpm_=new QSpinBox;bpm_->setObjectName("songImportBpm");bpm_->setRange(40,300);bpm_->setValue(int(original.bpm));form->addRow("Target BPM",bpm_);
        status_=new QLabel("No import preview yet.");status_->setObjectName("songImportStatus");status_->setWordWrap(true);layout->addWidget(status_);
        table_=new QTableWidget(0,6);table_->setObjectName("songImportNotes");table_->setHorizontalHeaderLabels({"Bar","Step","Lane","MIDI pitch","Velocity","Length (steps)"});table_->setEditTriggers(QAbstractItemView::NoEditTriggers);table_->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);layout->addWidget(table_,1);
        auto* buttons=new QDialogButtonBox(QDialogButtonBox::Cancel);apply_=buttons->addButton("Replace draft",QDialogButtonBox::AcceptRole);apply_->setObjectName("songImportApply");apply_->setEnabled(false);layout->addWidget(buttons);
        process_=new QProcess(this);deadline_.setSingleShot(true);
        connect(preview_,&QPushButton::clicked,this,[this]{readMidi(midi_->text());});
        connect(transcribe_,&QPushButton::clicked,this,[this]{startTranscription();});
        connect(bpm_,qOverload<int>(&QSpinBox::valueChanged),this,[this](int){if(!notes_.empty())showPlan();});
        for(auto* edit:{midi_,audio_,worker_,model_})connect(edit,&QLineEdit::textChanged,this,[this]{clearPlan();notes_.clear();});
        connect(device_,qOverload<int>(&QComboBox::currentIndexChanged),this,[this](int){clearPlan();notes_.clear();});
        for(auto* setting:{frame_,onset_})connect(setting,qOverload<double>(&QDoubleSpinBox::valueChanged),this,[this](double){clearPlan();notes_.clear();});
        connect(minimum_,qOverload<int>(&QSpinBox::valueChanged),this,[this](int){clearPlan();notes_.clear();});
        connect(buttons,&QDialogButtonBox::accepted,this,[this]{if(plan_&&process_->state()==QProcess::NotRunning)accept();});
        connect(buttons,&QDialogButtonBox::rejected,this,&QDialog::reject);
        connect(process_,qOverload<int,QProcess::ExitStatus>(&QProcess::finished),this,[this](int code,QProcess::ExitStatus status){const bool ok=code==0&&status==QProcess::NormalExit&&!timedOut_;
            if(ok&&decoding_){
                decoding_=false;diagnostic_.clear();process_->setProgram(workerPath_);process_->setArguments(workerArgs_);
                status_->setText("Transcribing locally…");process_->start();
            }else finishProcess(ok);});
        connect(process_,&QProcess::errorOccurred,this,[this](QProcess::ProcessError error){if(error==QProcess::FailedToStart)finishProcess(false);});
        connect(&deadline_,&QTimer::timeout,this,[this]{timedOut_=true;process_->kill();});
        // Bound retained process diagnostics while the UI remains responsive.
        connect(process_,&QProcess::readyReadStandardOutput,this,[this]{process_->readAllStandardOutput();});
        connect(process_,&QProcess::readyReadStandardError,this,[this]{auto msg=process_->readAllStandardError();diagnostic_=(diagnostic_+QString::fromUtf8(msg)).right(2048);});
    }
    ~SongMidiImportDialog()override{
        if(process_->state()!=QProcess::NotRunning){
            process_->disconnect(this);
            process_->kill();process_->waitForFinished(1000);
        }
    }
    const MidiImportPlan& importPlan()const{return *plan_;}
};
}
