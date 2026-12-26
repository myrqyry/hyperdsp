#pragma once
#include "framework/dsp/graph_audition.hpp"
#include "lv2-catalog.hpp"
#include "ui_future.hpp"
#include <obs-module.h>
#include <QWidget>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QPushButton>
#include <QLabel>
#include <QVBoxLayout>
#include <QFormLayout>
#include <QFileDialog>
#include <QFileInfo>
#include <QFile>
#include <QScrollArea>
#include <QProcess>
#include <QDir>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QSet>
#include <QTimer>
#include <QShowEvent>
#include <QHideEvent>
#include <QSignalBlocker>
#include <future>
#include <chrono>
#include <functional>
namespace hyperdsp {
class AuditionPanel final:public QWidget {
    std::function<QByteArray()> draft_;
    QComboBox *signal_,*device_;
    QDoubleSpinBox *frequency_,*level_,*volume_;
    QPushButton *open_,*render_,*dry_,*wet_,*stop_,*refresh_;
    QLabel *fileLabel_,*status_;
    QProcess playback_,discovery_;
    QTimer timer_,discoveryDeadline_,playbackDeadline_;
    std::shared_future<GraphAudition> future_;
    GraphAudition result_;
    QByteArray captured_,pending_;
    QString path_,capturedPath_;
    int kind_=-1;
    double hz_=0,db_=0;
    unsigned rate_=0,channels_=0;
    bool ready_=false,stopping_=false,playbackTimedOut_=false;
    bool autoRender_=false,rerenderPending_=false;
    QByteArray observed_;
    std::chrono::steady_clock::time_point rerenderAt_;
    QByteArray signature()const{
        obs_audio_info ai{};
        if(signal_->currentIndex()!=int(AuditionSignal::File))obs_get_audio_info(&ai);
        QJsonArray parts{QString::fromUtf8(draft_()),signal_->currentIndex(),frequency_->value(),level_->value(),path_,
                         int(ai.samples_per_sec),int(get_audio_channels(ai.speakers))};
        return QJsonDocument(parts).toJson(QJsonDocument::Compact);
    }
    static QString playbackHelper(){
        const auto* binary=obs_get_module_binary_path(obs_current_module());
        if(!binary)return {};
        const QDir base=QFileInfo(QString::fromUtf8(binary)).absoluteDir();
#ifdef _WIN32
        const QString name="hyperdsp-audition-playback.exe";
#else
        const QString name="hyperdsp-audition-playback";
#endif
        QStringList paths{base.filePath(name),base.filePath("tools/"+name)};
        auto parent=base;parent.cdUp();
        if(base.dirName()=="64bit"&&parent.dirName()=="bin")paths.append(base.filePath("../../tools/"+name));
        if(base.dirName()=="MacOS"&&parent.dirName()=="Contents")paths.append(base.filePath("../Resources/tools/"+name));
        for(const auto& path:paths){
            QFileInfo file(path);
            if(file.isFile()&&file.isExecutable())return file.absoluteFilePath();
        }
        return {};
    }
    void resetDevices(){
        QSignalBlocker block(device_);
        device_->clear();device_->addItem("Select output device…");device_->setToolTip({});
    }
    static QString processError(QProcess& process,const QString& fallback){
        const auto diagnostic=QString::fromUtf8(process.readAllStandardError().left(1024)).trimmed();
        return diagnostic.isEmpty()?fallback:fallback+" · "+diagnostic;
    }
    bool matches()const{
        if(draft_()!=captured_||signal_->currentIndex()!=kind_||frequency_->value()!=hz_||level_->value()!=db_||path_!=capturedPath_)return false;
        if(kind_==int(AuditionSignal::File))return true;
        obs_audio_info ai{};
        return obs_get_audio_info(&ai)&&ai.samples_per_sec==rate_&&get_audio_channels(ai.speakers)==channels_;
    }
    void buttons(){
        bool playing=playback_.state()!=QProcess::NotRunning;
        bool discovering=discovery_.state()!=QProcess::NotRunning;
        bool enabled=ready_&&!playing&&!discovering&&device_->currentIndex()>0&&!playbackHelper().isEmpty();
        dry_->setEnabled(enabled);wet_->setEnabled(enabled);stop_->setEnabled(playing&&!stopping_);
        render_->setEnabled(!future_.valid()&&!playing);
        device_->setEnabled(!playing&&!discovering);refresh_->setEnabled(!playing&&!discovering);
        volume_->setEnabled(!playing);
    }
    void stopPlayback(){
        if(playback_.state()!=QProcess::NotRunning){
            stopping_=true;playback_.kill();status_->setText("Stopping audition…");
        }
        buttons();
    }
    void invalidate(){
        if(!ready_)return;
        stopPlayback();ready_=false;result_={};status_->setText("Draft or signal changed — refreshing isolated A/B…");buttons();
    }
    void poll(){
        if(autoRender_){
            auto current=signature();
            if(current!=observed_){
                observed_=std::move(current);rerenderPending_=true;
                rerenderAt_=std::chrono::steady_clock::now()+std::chrono::milliseconds(300);
                invalidate();
            }
        }
        if(future_.valid()&&future_.wait_for(std::chrono::seconds(0))==std::future_status::ready){
            try{result_=future_.get();}catch(const std::exception& e){result_={};result_.error=e.what();}
            future_ = {};ready_=result_.ok&&matches();
            if(!matches())status_->setText("Draft or signal changed — refreshing isolated A/B…");
            else if(!result_.ok)status_->setText("Error: "+QString::fromStdString(result_.error));
            else{
                auto frames=result_.dry.size()/result_.channels;
                QString text=QString("Ready · %1 s · %2 kHz · %3 ch").arg(double(frames)/result_.rate,0,'f',2).arg(result_.rate/1000.,0,'g',5).arg(result_.channels);
                if(!result_.latency_known)text+=" · external latency unknown";
                else if(result_.latency)text+=" · latency aligned";
                if(result_.external_routes)text+=" · external signals zero";
                if(result_.timeline_tempo)text+=" · manual delay fallback (isolated audition)";
                if(result_.truncated)text+=" · first 8 s";
                status_->setText(text);
            }
            if(!ready_)result_={};
            buttons();
        }
        if(ready_&&!matches())invalidate();
        if(autoRender_&&rerenderPending_&&isVisible()&&!future_.valid()&&playback_.state()==QProcess::NotRunning&&
            std::chrono::steady_clock::now()>=rerenderAt_)render();
    }
    void render(){
        if(!ui::ui_futures_accepting()||future_.valid()||playback_.state()!=QProcess::NotRunning)return;
        autoRender_=true;rerenderPending_=false;observed_=signature();
        captured_=draft_();capturedPath_=path_;kind_=signal_->currentIndex();hz_=frequency_->value();db_=level_->value();
        obs_audio_info ai{};
        if(kind_!=int(AuditionSignal::File)&&!obs_get_audio_info(&ai)){status_->setText("Error: OBS audio format unavailable");return;}
        rate_=ai.samples_per_sec;channels_=get_audio_channels(ai.speakers);
        ready_=false;result_={};status_->setText("Rendering isolated A/B…");
        try{
            future_=std::async(std::launch::async,[raw=captured_.toStdString(),path=capturedPath_,kind=kind_,hz=hz_,db=db_,rate=rate_,channels=channels_]{
                std::vector<uint8_t> bytes;
                if(kind==int(AuditionSignal::File)){
                    QFile file(path);QFileInfo info(path);
                    if(!info.isFile()||!file.open(QIODevice::ReadOnly)||file.size()>qint64(audition_file_limit)){
                        GraphAudition bad;bad.error="Select a local PCM16 WAV no larger than 32 MiB";return bad;
                    }
                    auto data=file.read(qint64(audition_file_limit)+1);
                    bytes.assign(data.begin(),data.end());
                }
                return audition_graph(raw,rate,channels,AuditionSignal(kind),hz,db,bytes,
                    draft_external_allowlist(raw));
            });
            ui::retain_ui_future(future_);
        }catch(const std::exception& e){status_->setText("Error: "+QString::fromUtf8(e.what()));}
        buttons();
    }
    void refreshDevices(){
        if(discovery_.state()!=QProcess::NotRunning||playback_.state()!=QProcess::NotRunning)return;
        auto program=playbackHelper();
        if(program.isEmpty()){
            resetDevices();device_->setItemText(0,"Playback helper missing");status_->setText("Playback helper missing; install HyperDSP with its tools.");buttons();return;
        }
        discoveryDeadline_.start(5000);discovery_.start(program,{"--list"});buttons();
    }
    void play(bool wet){
        if(!ready_||!matches()){invalidate();return;}
        if(device_->currentIndex()<=0||playback_.state()!=QProcess::NotRunning||discovery_.state()!=QProcess::NotRunning)return;
        auto program=playbackHelper();
        if(program.isEmpty()){status_->setText("Playback helper missing; install HyperDSP with its tools.");buttons();return;}
        auto bytes=audition_pcm(result_,wet,volume_->value());
        if(bytes.empty()){status_->setText("Error: no audition PCM");return;}
        pending_=QByteArray(reinterpret_cast<const char*>(bytes.data()),qsizetype(bytes.size()));
        stopping_=false;playbackTimedOut_=false;
        playbackDeadline_.start(15000);
        status_->setText(wet?"Requested playback: B · processed":"Requested playback: A · dry");
        playback_.start(program,{"--play",device_->currentData().toString(),QString::number(result_.rate),QString::number(result_.channels)});
        buttons();
    }
public:
    explicit AuditionPanel(std::function<QByteArray()> draft,QWidget* parent=nullptr):QWidget(parent),draft_(std::move(draft)){
        auto* root=new QVBoxLayout(this);root->setContentsMargins(4,4,4,4);root->setSpacing(4);
        auto* form=new QFormLayout;form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        signal_=new QComboBox;signal_->setObjectName("auditionSignal");signal_->addItems({"Sine","Pink noise","Log sweep","Local PCM16 WAV"});
        form->addRow("Signal",signal_);
        auto spin=[](const char* name,double min,double max,double value,const char* suffix){
            auto* w=new QDoubleSpinBox;w->setObjectName(name);w->setRange(min,max);w->setValue(value);w->setDecimals(1);w->setSuffix(suffix);return w;
        };
        frequency_=spin("auditionFrequency",20,20000,1000," Hz");
        level_=spin("auditionLevel",-60,0,-12," dBFS");
        auto* signalRow=new QWidget;auto* signalLayout=new QHBoxLayout(signalRow);signalLayout->setContentsMargins(0,0,0,0);
        signalLayout->addWidget(frequency_,1);signalLayout->addWidget(level_,1);form->addRow("Frequency / peak",signalRow);
        open_=new QPushButton("Choose WAV…");open_->setObjectName("chooseAuditionFile");fileLabel_=new QLabel("No file selected");fileLabel_->setTextFormat(Qt::PlainText);fileLabel_->setWordWrap(true);
        auto* fileRow=new QWidget;auto* fileLayout=new QHBoxLayout(fileRow);fileLayout->setContentsMargins(0,0,0,0);
        fileLayout->addWidget(open_);fileLayout->addWidget(fileLabel_,1);form->addRow("File",fileRow);
        device_=new QComboBox;device_->setObjectName("auditionDevice");device_->setMinimumContentsLength(12);device_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        device_->addItem("Select output device…");
        refresh_=new QPushButton("Refresh");refresh_->setObjectName("refreshAuditionDevices");auto* devices=new QWidget;auto* deviceLayout=new QHBoxLayout(devices);deviceLayout->setContentsMargins(0,0,0,0);deviceLayout->addWidget(device_,1);deviceLayout->addWidget(refresh_);
        form->addRow("Playback device",devices);
        volume_=spin("auditionVolume",-60,0,-18," dB");form->addRow("Listening gain",volume_);
        auto* settings=new QWidget;settings->setLayout(form);
        auto* scroll=new QScrollArea;scroll->setFrameShape(QFrame::NoFrame);scroll->setWidgetResizable(true);scroll->setWidget(settings);
        root->addWidget(scroll,1);
        auto* transport=new QHBoxLayout;
        auto make=[&](const char* label,const char* name){auto* b=new QPushButton(label);b->setObjectName(name);transport->addWidget(b);return b;};
        render_=make("Render","renderAudition");dry_=make("A · Dry","playDry");wet_=make("B · Wet","playWet");stop_=make("Stop","stopAudition");root->addLayout(transport);
        status_=new QLabel("Render the draft once to enable automatic refresh. Select a playback device to listen.");status_->setObjectName("auditionStatus");status_->setWordWrap(true);status_->setTextFormat(Qt::PlainText);root->addWidget(status_);
        auto* warning=new QLabel("Preview bypasses the OBS mixer. Desktop audio capture can still record the selected device. Use an uncaptured output. Both versions share a −12 dBFS digital peak ceiling; start quiet. Scanned CLAP and qualified LV2 effects run trusted code inside OBS on a separate draft instance (Linux).");
        warning->setWordWrap(true);root->addWidget(warning);
        auto updateSignal=[=,this]{
            bool file=signal_->currentIndex()==int(AuditionSignal::File);
            fileRow->setVisible(file);if(auto* label=form->labelForField(fileRow))label->setVisible(file);
            signalRow->setVisible(!file);if(auto* label=form->labelForField(signalRow))label->setVisible(!file);
            frequency_->setEnabled(signal_->currentIndex()==0);invalidate();
        };
        connect(signal_,&QComboBox::currentIndexChanged,this,updateSignal);updateSignal();
        connect(frequency_,&QDoubleSpinBox::valueChanged,this,[this]{invalidate();});
        connect(level_,&QDoubleSpinBox::valueChanged,this,[this]{invalidate();});
        connect(open_,&QPushButton::clicked,this,[this]{
            auto path=QFileDialog::getOpenFileName(this,"Choose local PCM16 WAV",{},"WAV (*.wav)");
            if(!path.isEmpty()){path_=path;fileLabel_->setText(QFileInfo(path).fileName());invalidate();}
        });
        connect(refresh_,&QPushButton::clicked,this,[this]{refreshDevices();});
        connect(device_,&QComboBox::currentIndexChanged,this,[this]{buttons();});
        connect(render_,&QPushButton::clicked,this,[this]{render();});
        connect(dry_,&QPushButton::clicked,this,[this]{play(false);});
        connect(wet_,&QPushButton::clicked,this,[this]{play(true);});
        connect(stop_,&QPushButton::clicked,this,[this]{stopPlayback();});
        discoveryDeadline_.setSingleShot(true);playbackDeadline_.setSingleShot(true);
        connect(&discoveryDeadline_,&QTimer::timeout,this,[this]{if(discovery_.state()!=QProcess::NotRunning)discovery_.kill();});
        connect(&playbackDeadline_,&QTimer::timeout,this,[this]{
            if(playback_.state()!=QProcess::NotRunning){playbackTimedOut_=true;playback_.kill();}
        });
        connect(&discovery_,&QProcess::finished,this,[this](int code,QProcess::ExitStatus exit){
            discoveryDeadline_.stop();auto old=device_->currentData();resetDevices();
            auto bytes=discovery_.readAllStandardOutput();
            QJsonParseError error{};
            auto doc=bytes.size()<=2*1024*1024?QJsonDocument::fromJson(bytes,&error):QJsonDocument{};
            if(code==0&&exit==QProcess::NormalExit&&error.error==QJsonParseError::NoError&&doc.isArray()&&doc.array().size()<=1024){
                QSignalBlocker block(device_);QSet<QString> seen;
                for(auto entry:doc.array()){
                    auto obj=entry.toObject();auto id=obj.value("id").toString();auto name=obj.value("name").toString();
                    if(id.isEmpty()||id.size()>1024||name.isEmpty()||name.size()>1024||seen.contains(id))continue;
                    seen.insert(id);device_->addItem(name,id);
                }
                auto i=device_->findData(old);device_->setCurrentIndex(i>0?i:0);
                if(device_->count()==1){
                    device_->setItemText(0,"No output devices — Refresh");
                    if(!ready_)status_->setText("No output devices available.");
                }
            }else{
                auto message=processError(discovery_,"Output device discovery failed");
                device_->setItemText(0,"Discovery failed — Refresh");device_->setToolTip(message);
                if(!ready_)status_->setText(message);
            }
            buttons();
        });
        connect(&discovery_,&QProcess::errorOccurred,this,[this](QProcess::ProcessError error){
            if(error==QProcess::FailedToStart){discoveryDeadline_.stop();resetDevices();device_->setItemText(0,"Discovery unavailable — Refresh");if(!ready_)status_->setText("Output device discovery unavailable.");buttons();}
        });
        connect(&playback_,&QProcess::started,this,[this]{
            if(stopping_){playback_.kill();return;}
            if(playback_.write(pending_)!=pending_.size()){stopPlayback();return;}
            playback_.closeWriteChannel();pending_.clear();
        });
        connect(&playback_,&QProcess::finished,this,[this](int code,QProcess::ExitStatus exit){
            playbackDeadline_.stop();pending_.clear();bool stopped=stopping_;stopping_=false;
            if(ready_)status_->setText(playbackTimedOut_?"Error: output playback timed out":stopped?"Stopped":code==0&&exit==QProcess::NormalExit?"Finished playback":processError(playback_,"Error: output playback failed"));
            playbackTimedOut_=false;
            buttons();
        });
        connect(&playback_,&QProcess::errorOccurred,this,[this](QProcess::ProcessError error){
            if(error==QProcess::FailedToStart){playbackDeadline_.stop();pending_.clear();stopping_=false;status_->setText("Error: playback process unavailable");buttons();}
        });
        timer_.setInterval(50);connect(&timer_,&QTimer::timeout,this,[this]{poll();});buttons();
    }
    ~AuditionPanel()override{
        future_ = {};timer_.stop();discoveryDeadline_.stop();playbackDeadline_.stop();playback_.disconnect(this);discovery_.disconnect(this);
        if(playback_.state()!=QProcess::NotRunning){playback_.kill();playback_.waitForFinished(250);}
        if(discovery_.state()!=QProcess::NotRunning){discovery_.kill();discovery_.waitForFinished(250);}
    }
protected:
    void showEvent(QShowEvent* e)override{QWidget::showEvent(e);poll();refreshDevices();timer_.start();}
    void hideEvent(QHideEvent* e)override{timer_.stop();stopPlayback();QWidget::hideEvent(e);}
};
}
