#pragma once
#include "clap-catalog.hpp"
#include "framework/dsp/clap_state.hpp"
#include <QProcess>
#include <QTemporaryDir>
#include <QJsonDocument>
#include <QJsonObject>
#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <functional>
#include <memory>

namespace hyperdsp::ui {
// One disposable helper per editor. A private directory, bounded result,
// and explicit successful exit are required before any draft mutation.
class ClapEditorJob final:public QObject {
    QTemporaryDir dir_;
    QProcess process_;
    QByteArray diagnostic_;
    size_t limit_;
    std::function<void(ClapState,QString)> complete_;
    bool completed_=false;
    void finish(ClapState state,QString error){
        if(completed_)return;completed_=true;setObjectName("");
        auto cb=std::move(complete_);deleteLater();if(cb)cb(std::move(state),std::move(error));
    }
    void readDiagnostic(){
        auto bytes=process_.readAllStandardError();
        if(diagnostic_.size()<2048)diagnostic_.append(bytes.left(2048-diagnostic_.size()));
    }
public:
    ClapEditorJob(QObject* parent,size_t limit,std::function<void(ClapState,QString)> complete):
        QObject(parent),limit_(limit),complete_(std::move(complete)){
        setObjectName("clapNativeEditorJob");
        process_.setStandardOutputFile(QProcess::nullDevice());
        connect(&process_,&QProcess::readyReadStandardError,this,[this]{readDiagnostic();});
        connect(&process_,&QProcess::errorOccurred,this,[this](QProcess::ProcessError error){
            if(error==QProcess::FailedToStart)finish({},"Native editor could not start: "+process_.errorString());
        });
        connect(&process_,qOverload<int,QProcess::ExitStatus>(&QProcess::finished),this,[this](int code,QProcess::ExitStatus status){
            readDiagnostic();
            if(status!=QProcess::NormalExit){finish({},"Native editor crashed; draft retained.");return;}
            if(code==1){finish({},"Native editor discarded; draft retained.");return;}
            if(code!=0){finish({},"Native editor failed; draft retained. "+QString::fromUtf8(diagnostic_).trimmed());return;}
            QFile out(dir_.filePath("state.hex"));
            if(!out.open(QIODevice::ReadOnly)||out.size()>qint64(limit_*2)){finish({},"Missing or oversized native state.");return;}
            auto state=decode_clap_state(out.readAll().toStdString());
            if(!state||state->size()>limit_){finish({},"Malformed native state.");return;}
            finish(std::move(state),{});
        });
    }
    ~ClapEditorJob()override{
        disconnect(&process_,nullptr,this,nullptr);
        if(process_.state()!=QProcess::NotRunning){process_.kill();process_.waitForFinished(1000);}
    }
    static QString executable(){
#ifdef __linux__
        auto* binary=obs_get_module_binary_path(obs_current_module());
        if(!binary)return {};
        QDir base=QFileInfo(QString::fromUtf8(binary)).absoluteDir();
        QStringList candidates{base.filePath("hyperdsp-clap-editor"),base.filePath("tools/hyperdsp-clap-editor"),base.filePath("../../tools/hyperdsp-clap-editor")};
        for(auto& candidate:candidates){QFileInfo file(candidate);if(file.isFile()&&file.isExecutable())return file.absoluteFilePath();}
#endif
        return {};
    }
    bool start(const std::string& identity,const QJsonObject& params,const ClapState& state,bool instrument,QString& error){
#ifdef __linux__
        auto allowed=instrument?clap_instrument_allowlist():clap_effect_allowlist();
        if(std::find(allowed.begin(),allowed.end(),identity)==allowed.end()){error="Plugin is not in the local scanned catalog.";return false;}
        auto path=identity.substr(5);auto sep=path.find('\t');
        if(sep==std::string::npos||!dir_.isValid()||limit_>clap_state_limit||(state&&state->size()>limit_)){error="Invalid native editor request.";return false;}
        auto helper=executable();if(helper.isEmpty()){error="Native editor helper missing; install HyperDSP with its tools.";return false;}
        if(qEnvironmentVariableIsEmpty("DISPLAY")){error="Native editor requires an X11 display.";return false;}
        QJsonObject request{{"path",QString::fromStdString(path.substr(0,sep))},{"id",QString::fromStdString(path.substr(sep+1))},{"limit",int(limit_)}};
        if(state)request["state"]=QString::fromStdString(encode_clap_state(*state));else request["params"]=params;
        QFile input(dir_.filePath("request.json"));auto bytes=QJsonDocument(request).toJson(QJsonDocument::Compact);
        if(!input.open(QIODevice::WriteOnly)||input.write(bytes)!=bytes.size()){error="Cannot write private editor request.";return false;}input.close();
        auto env=QProcessEnvironment::systemEnvironment();env.insert("QT_QPA_PLATFORM","xcb");process_.setProcessEnvironment(env);
        process_.setProgram(helper);process_.setArguments({input.fileName(),dir_.filePath("state.hex")});process_.start();return true;
#else
        error="Native CLAP editors require Linux/X11.";return false;
#endif
    }
};
}
