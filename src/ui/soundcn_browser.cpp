#include "soundcn_browser.hpp"
#include "soundcn_assets.hpp"
#include "framework/dsp/wav_audio.hpp"
#include "platform/native_library.hpp"
#include <obs-module.h>
#include <util/bmem.h>
#include <QDialog>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QLabel>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QUrl>
#include <QProcess>
#include <QTemporaryDir>
#include <QStandardPaths>
#include <QSaveFile>
#include <QFile>
#include <QDir>
#include <QTimer>
#include <QPointer>
#include <QJsonDocument>
namespace hyperdsp {
namespace {
class Browser final:public QDialog{
    QNetworkAccessManager network_{this};
    QPointer<QNetworkReply> reply_;
    QPointer<QProcess> decoder_;
    std::unique_ptr<QTemporaryDir> temp_;
    QList<soundcn::Item> entries_;
    QListWidget* list_;
    QLineEdit* search_;
    QPushButton* download_;
    QLabel* status_;
    std::function<void(const QString&)> assign_;
    const QString root_="https://raw.githubusercontent.com/kapishdima/soundcn/"+QString(soundcn::revision)+"/";
    QString cacheDir(){
        char* raw=obs_module_config_path("samples/soundcn");
        QString base=raw?QString::fromUtf8(raw):QString();if(raw)bfree(raw);
        return base.isEmpty()?QString():QDir(base).filePath(soundcn::revision);
    }
    void busy(bool b){search_->setEnabled(!b);list_->setEnabled(!b);download_->setEnabled(!b&&list_->currentItem());}
    void fail(QString message){status_->setText(message);busy(false);}
    void request(QString relative,qsizetype limit,std::function<void(QByteArray)> done){
        if(reply_)return;
        busy(true);
        QNetworkRequest req{QUrl(root_+relative)};
        req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::ManualRedirectPolicy);
        req.setTransferTimeout(15000);
        auto* r=network_.get(req);reply_=r;
        auto data=std::make_shared<QByteArray>();auto tooBig=std::make_shared<bool>(false);
        auto drain=[r,data,tooBig,limit]{
            if(*tooBig)return;
            const auto remaining=limit-data->size();
            if(r->bytesAvailable()>remaining){*tooBig=true;r->abort();return;}
            data->append(r->readAll());
        };
        connect(r,&QNetworkReply::readyRead,this,drain);
        connect(r,&QNetworkReply::finished,this,[this,r,data,tooBig,drain,done=std::move(done)]{
            drain();reply_=nullptr;
            const bool ok=!*tooBig&&r->error()==QNetworkReply::NoError&&r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt()==200;
            r->deleteLater();
            if(!ok){fail("Download failed or exceeded the size limit.");return;}
            done(std::move(*data));
        });
    }
    void populate(){
        list_->clear();const auto query=search_->text().trimmed();
        for(const auto& item:entries_)if(query.isEmpty()||item.title.contains(query,Qt::CaseInsensitive)||item.slug.contains(query,Qt::CaseInsensitive)||item.description.contains(query,Qt::CaseInsensitive)){
            auto* row=new QListWidgetItem(item.title,list_);row->setData(Qt::UserRole,item.slug);row->setToolTip(item.description+"\nKenney · CC0");
        }
        if(list_->count())list_->setCurrentRow(0);
        download_->setEnabled(list_->currentItem());
    }
    bool validWav(const QString& path){
        try{return !load_bounded_wav(platform::native_path(path.toUtf8().constData()),48000,2,false,false,false).empty();}
        catch(...){return false;}
    }
    bool save(const QString& path,const QByteArray& bytes){
        QSaveFile file(path);return file.open(QIODevice::WriteOnly)&&file.write(bytes)==bytes.size()&&file.commit();
    }
    void choose(){
        auto* row=list_->currentItem();if(!row||reply_||decoder_)return;
        const auto slug=row->data(Qt::UserRole).toString();if(!soundcn::slugValid(slug))return;
        auto dir=cacheDir();if(dir.isEmpty()||!QDir().mkpath(dir)){fail("Local sample cache is unavailable.");return;}
        const auto path=QDir(dir).filePath(slug+".wav");
        const auto metadata=QDir(dir).filePath(slug+".json");
        if(QFile::exists(metadata)&&validWav(path)){assign_(path);accept();return;}
        const auto ffmpeg=QStandardPaths::findExecutable("ffmpeg");
        if(ffmpeg.isEmpty()){fail("A local FFmpeg executable is required to import MP3 samples.");return;}
        status_->setText("Downloading selected sample…");
        request("registry/soundcn/sounds/"+slug+"/"+slug+".ts",soundcn::assetLimit,[this,slug,path,metadata,ffmpeg](QByteArray bytes){
            auto audio=soundcn::mp3(bytes,slug);if(audio.isEmpty()){fail("Asset failed identity, license or audio validation.");return;}
            temp_=std::make_unique<QTemporaryDir>();
            if(!temp_->isValid()){fail("Temporary directory unavailable.");return;}
            const auto output=temp_->filePath("sample.wav");
            auto* p=new QProcess(this);decoder_=p;
            p->setProgram(ffmpeg);p->setArguments({"-hide_banner","-loglevel","error","-nostdin","-protocol_whitelist","pipe,file","-f","mp3","-i","pipe:0","-t","10","-ac","2","-ar","48000","-c:a","pcm_s16le","-f","wav",output});
            p->setStandardErrorFile(QProcess::nullDevice());p->setStandardOutputFile(QProcess::nullDevice());
            connect(p,&QProcess::started,this,[p,audio=std::move(audio)]{p->write(audio);p->closeWriteChannel();});
            connect(p,&QProcess::errorOccurred,this,[this,p](QProcess::ProcessError e){if(e==QProcess::FailedToStart){decoder_=nullptr;p->deleteLater();temp_.reset();fail("Local FFmpeg could not start.");}});
            connect(p,qOverload<int,QProcess::ExitStatus>(&QProcess::finished),this,[this,p,output,path,metadata,slug](int code,QProcess::ExitStatus exit){
                decoder_=nullptr;p->deleteLater();
                if(code||exit!=QProcess::NormalExit||!validWav(output)){temp_.reset();fail("Sample could not be decoded.");return;}
                QFile file(output);if(!file.open(QIODevice::ReadOnly)||file.size()>4*1024*1024){temp_.reset();fail("Decoded sample is unavailable or too large.");return;}
                auto wave=file.readAll();file.close();temp_.reset();
                const QJsonObject record{{"provider","soundcn"},{"revision",soundcn::revision},{"name",slug},{"license","CC0"},{"author","Kenney"},{"source",root_+"registry/soundcn/sounds/"+slug+"/"+slug+".ts"}};
                if(!save(path,wave)||!save(metadata,QJsonDocument(record).toJson())){fail("Could not save local sample and provenance.");return;}
                assign_(path);accept();
            });
            QTimer::singleShot(15000,p,[p]{if(p->state()!=QProcess::NotRunning)p->kill();});
            status_->setText("Converting locally to WAV…");p->start();
        });
    }
public:
    Browser(QWidget* parent,std::function<void(const QString&)> assign):QDialog(parent),assign_(std::move(assign)){
        setWindowTitle("Soundcn · Sample Library");setAttribute(Qt::WA_DeleteOnClose);resize(500,440);
        auto* layout=new QVBoxLayout(this);auto* hint=new QLabel("Kenney CC0 sounds · Download only the selected sample. Local FFmpeg converts it to WAV.");hint->setWordWrap(true);layout->addWidget(hint);
        search_=new QLineEdit;search_->setPlaceholderText("Search sounds");layout->addWidget(search_);
        list_=new QListWidget;layout->addWidget(list_,1);
        status_=new QLabel("Loading catalog…");status_->setWordWrap(true);layout->addWidget(status_);
        auto* buttons=new QHBoxLayout;download_=new QPushButton("Download & assign");auto* cancel=new QPushButton("Close");buttons->addWidget(download_);buttons->addWidget(cancel);layout->addLayout(buttons);
        connect(search_,&QLineEdit::textChanged,this,[this]{populate();});
        connect(list_,&QListWidget::currentItemChanged,this,[this]{download_->setEnabled(!reply_&&!decoder_&&list_->currentItem());});
        connect(download_,&QPushButton::clicked,this,[this]{choose();});connect(cancel,&QPushButton::clicked,this,&QDialog::reject);
        request("registry.json",soundcn::catalogLimit,[this](QByteArray data){entries_=soundcn::catalog(data);populate();status_->setText(QString("%1 licensed samples available").arg(entries_.size()));busy(false);});
    }
    ~Browser()override{
        if(reply_){disconnect(reply_,nullptr,this,nullptr);reply_->abort();}
        if(decoder_){disconnect(decoder_,nullptr,this,nullptr);decoder_->kill();decoder_->waitForFinished(1000);}
    }
};
}
void open_soundcn_browser(QWidget* parent,std::function<void(const QString&)> assign){auto* browser=new Browser(parent,std::move(assign));browser->show();}
}
