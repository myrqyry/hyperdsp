#pragma once
#include "framework/dsp/song_wav_export.hpp"
#include "clap-catalog.hpp"
#include <obs-module.h>
#include <util/bmem.h>
#include <QDialog>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QComboBox>
#include <QPushButton>
#include <QScrollArea>
#include <QImageReader>
#include <QPixmap>
#include <QTemporaryDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QProcessEnvironment>
#include <QElapsedTimer>
#include <QTimer>
#include <atomic>
#include <thread>
namespace hyperdsp::ui {
// The dialog owns an immutable composition snapshot and one bounded
// analysis job. The worker never accesses OBS or QWidget objects.
class SongAnalysisDialog final:public QDialog{
    struct Job{
        std::atomic<bool> cancel{false},done{false};
        std::atomic<int> progress{0};
        QImage result;
        QString error;
        std::thread thread;
        ~Job(){cancel=true;if(thread.joinable())thread.join();}
    };
    Song song_;
    QString helper_;
    QLabel *status_,*image_,*legend_;
    QPushButton *run_,*cancel_;
    QComboBox* mode_;
    QTimer timer_;
    std::unique_ptr<Job> job_;
    static QString executable(){
#ifdef _WIN32
        constexpr const char* name="tools/songsee.exe";
#else
        constexpr const char* name="tools/songsee";
#endif
        char* path=obs_module_config_path(name);
        QString result=path?QString::fromUtf8(path):QString{};
        bfree(path);return result;
    }
    void run(){
        if(job_)return;
        QFileInfo helper(helper_);
        if(!helper.isAbsolute()||!helper.isFile()||!helper.isExecutable()){
            status_->setText("Songsee not installed. Install the local helper at: "+helper_);return;
        }
        if(!valid_song(song_)){status_->setText("Complete the composition settings before analysis.");return;}
        auto candidate=std::make_unique<Job>();auto* j=candidate.get();
        const auto mode=mode_->currentData().toString();
        try{
            j->thread=std::thread([j,song=song_,program=helper.absoluteFilePath(),mode]{
                try{
                    QTemporaryDir temp;
                    if(!temp.isValid())throw std::runtime_error("Could not create private analysis directory");
                    auto wav=temp.filePath("song.wav"),png=temp.filePath("analysis.png");
                    QFile file(wav);
                    if(!file.open(QIODevice::WriteOnly))throw std::runtime_error("Could not create analysis audio");
                    bool ok=render_song_wav(song,48000,[&](std::string_view b){
                        return !j->cancel.load()&&file.write(b.data(),qint64(b.size()))==qint64(b.size());
                    },[&](uint64_t done,uint64_t total){j->progress=int(done*100/total);return !j->cancel.load();},clap_instrument_allowlist());
                    file.close();
                    if(!ok&&!j->cancel.load())throw std::runtime_error("Audio rendering failed");
                    if(ok&&!j->cancel.load()){
                        j->progress=101;
                        QProcess proc;
                        proc.setWorkingDirectory(temp.path());
                        proc.setProgram(program);
                        proc.setArguments({wav,"--viz",mode,"--format","png","--width","1200","--height","900",
                                           "--hop","1024","--ffmpeg-timeout","15s","--output",png,"--quiet"});
                        auto env=QProcessEnvironment::systemEnvironment();
                        env.insert("GOMEMLIMIT","256MiB");env.insert("GOMAXPROCS","2");proc.setProcessEnvironment(env);
                        proc.setStandardOutputFile(QProcess::nullDevice());proc.setStandardErrorFile(QProcess::nullDevice());
                        proc.start();
                        QElapsedTimer deadline;deadline.start();
                        if(!proc.waitForStarted(3000))throw std::runtime_error("Songsee could not start");
                        while(proc.state()!=QProcess::NotRunning&&!j->cancel.load()&&deadline.elapsed()<60000)
                            proc.waitForFinished(100);
                        if(proc.state()!=QProcess::NotRunning){
                            proc.kill();proc.waitForFinished(3000);
                            if(!j->cancel.load())throw std::runtime_error("Songsee exceeded its 60-second deadline");
                        }
                        if(!j->cancel.load()){
                            if(proc.exitStatus()!=QProcess::NormalExit||proc.exitCode()!=0)throw std::runtime_error("Songsee analysis failed");
                            QFileInfo output(png);
                            if(!output.isFile()||output.size()>16*1024*1024)throw std::runtime_error("Invalid analysis image");
                            QImageReader reader(png,"png");
                            if(reader.size()!=QSize(1200,900))throw std::runtime_error("Unexpected analysis dimensions");
                            j->result=reader.read();
                            if(j->result.isNull())throw std::runtime_error("Could not decode analysis image");
                        }
                    }
                }catch(const std::exception& e){j->error=QString::fromUtf8(e.what());}
                catch(...){j->error="Unexpected analysis failure";}
                j->done=true;
            });
        }catch(const std::exception& e){status_->setText(QString::fromUtf8(e.what()));return;}
        job_=std::move(candidate);image_->clear();image_->setMinimumSize(0,0);
        legend_->setText(mode_->currentIndex()==0?
            "Top: Spectrogram · Mel · Chroma   |   Middle: HPSS · Self-similarity · Loudness   |   Bottom: Tempogram · MFCC · Flux":
            mode_->currentText());

        run_->setEnabled(false);mode_->setEnabled(false);cancel_->setEnabled(true);
        status_->setText("Rendering draft…");timer_.start(60);
    }
    void tick(){
        if(!job_)return;
        if(job_->done.load()){
            timer_.stop();job_->thread.join();
            if(job_->cancel.load())status_->setText("Canceled");
            else if(!job_->error.isEmpty())status_->setText(job_->error);
            else if(!job_->result.isNull()){image_->setPixmap(QPixmap::fromImage(job_->result));image_->setMinimumSize(job_->result.size());status_->setText("Complete · offline draft snapshot");}
            else status_->setText("No analysis image produced");
            job_.reset();run_->setEnabled(true);mode_->setEnabled(true);cancel_->setEnabled(false);
        }else if(job_->cancel.load())status_->setText("Canceling…");
        else if(job_->progress.load()>100)status_->setText("Analyzing audio with Songsee…");
        else status_->setText(QString("Rendering draft · %1%").arg(job_->progress.load()));
    }
public:
    SongAnalysisDialog(const Song& song,QWidget* parent):QDialog(parent),song_(song),helper_(executable()){
        setObjectName("songAnalysis");setWindowTitle("HyperDSP · Song analysis");setAttribute(Qt::WA_DeleteOnClose);
        auto* layout=new QVBoxLayout(this);
        auto* bar=new QHBoxLayout;
        mode_=new QComboBox;mode_->setObjectName("songAnalysisMode");
        mode_->addItem("All nine views","spectrogram,mel,chroma,hpss,selfsim,loudness,tempogram,mfcc,flux");
        const char* labels[]={"Spectrogram","Mel spectrogram","Chroma","Harmonic / percussive","Self-similarity","Loudness","Tempogram","MFCC","Spectral flux"};
        const char* keys[]={"spectrogram","mel","chroma","hpss","selfsim","loudness","tempogram","mfcc","flux"};
        for(unsigned i=0;i<9;++i)mode_->addItem(labels[i],keys[i]);
        run_=new QPushButton("Analyze");cancel_=new QPushButton("Cancel");cancel_->setEnabled(false);
        run_->setObjectName("songAnalysisRun");cancel_->setObjectName("songAnalysisCancel");
        bar->addWidget(mode_,1);bar->addWidget(run_);bar->addWidget(cancel_);layout->addLayout(bar);
        status_=new QLabel;status_->setObjectName("songAnalysisStatus");status_->setWordWrap(true);layout->addWidget(status_);
        legend_=new QLabel;legend_->setWordWrap(true);layout->addWidget(legend_);
        auto* scroll=new QScrollArea;scroll->setWidgetResizable(true);
        image_=new QLabel;image_->setObjectName("songAnalysisImage");image_->setAlignment(Qt::AlignCenter);scroll->setWidget(image_);layout->addWidget(scroll,1);
        connect(run_,&QPushButton::clicked,this,[this]{run();});connect(cancel_,&QPushButton::clicked,this,[this]{if(job_)job_->cancel=true;});
        connect(&timer_,&QTimer::timeout,this,[this]{tick();});
        resize(1000,680);run();
    }
    ~SongAnalysisDialog()override{timer_.stop();job_.reset();}
};
}
