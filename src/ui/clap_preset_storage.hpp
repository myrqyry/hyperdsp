#pragma once
#include "framework/dsp/clap_instrument.hpp"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QUuid>
#include <QRegularExpression>
#include <QString>
#include <obs-module.h>
#include <jansson.h>
#include <cmath>
#include <algorithm>
#include <cstdlib>
#include <memory>
#include <vector>
namespace hyperdsp::ui {
struct ClapPreset {
    QString id,name;
    std::string identity;
    ClapPatch patch;
    ClapState state;
};
class ClapPresetStorage {
    QString root_;
    static constexpr qsizetype limit=196608;
    static bool validId(const QString& id){return QRegularExpression("^[a-f0-9]{32}$").match(id).hasMatch();}
    QString path(const QString& id)const{return QDir(root_).filePath(id+".json");}
    static bool valid(const ClapPreset& p){
        if(p.name.trimmed().isEmpty()||p.name.toUtf8().size()>160||p.identity.empty()||p.identity.size()>4096||p.identity.find(char(0))!=std::string::npos||p.patch.size()>256)return false;
        if(p.state&&(!p.patch.empty()||p.state->size()>clap_state_limit))return false;
        for(auto [id,v]:p.patch)if(id==UINT32_MAX||!std::isfinite(v))return false;
        return true;
    }
public:
    explicit ClapPresetStorage(QString root={}):root_(std::move(root)){}
    static QString defaultRoot(){
        auto env=qgetenv("HYPERDSP_CLAP_PRESET_ROOT");
        if(!env.isEmpty())return QString::fromUtf8(env);
        char* p=obs_module_config_path("clap-presets");
        QString root=p?QString::fromUtf8(p):QString();bfree(p);return root;
    }
    bool read(const QString& id,ClapPreset& out,QString& error)const{
        error="Malformed or unavailable CLAP preset";
        if(root_.isEmpty()||!validId(id))return false;
        QFile f(path(id));
        if(QFileInfo(f).isSymLink()||!f.open(QIODevice::ReadOnly)||f.size()>limit)return false;
        auto bytes=f.read(limit+1);if(bytes.size()>limit)return false;
        auto* doc=json_loadb(bytes.constData(),size_t(bytes.size()),JSON_REJECT_DUPLICATES,nullptr);
        if(!doc)return false;
        std::unique_ptr<json_t,decltype(&json_decref)> owner(doc,json_decref);
        auto* name=json_object_get(doc,"name"),*identity=json_object_get(doc,"identity"),*params=json_object_get(doc,"params");
        auto version=json_integer_value(json_object_get(doc,"version"));
        if((version!=1&&version!=2)||!json_is_string(name)||!json_is_string(identity)||!json_is_array(params)||json_array_size(params)>256)return false;
        ClapPreset candidate{id,QString::fromUtf8(json_string_value(name),qsizetype(json_string_length(name))),
            std::string(json_string_value(identity),json_string_length(identity)),{}};
        for(size_t i=0;i<json_array_size(params);++i){
            auto* pair=json_array_get(params,i);auto* key=json_array_get(pair,0),*value=json_array_get(pair,1);
            if(!json_is_array(pair)||json_array_size(pair)!=2||!json_is_integer(key)||!json_is_number(value))return false;
            auto k=json_integer_value(key);auto v=json_number_value(value);
            if(k<0||k>=UINT32_MAX||!candidate.patch.emplace(uint32_t(k),v).second)return false;
        }
        if(version==2){
            auto* state=json_object_get(doc,"state");
            if(!json_is_string(state))return false;
            candidate.state=decode_clap_state({json_string_value(state),json_string_length(state)});
            if(!candidate.state)return false;
        }
        if(!valid(candidate))return false;
        out=std::move(candidate);error.clear();return true;
    }
    QString save(const QString& name,const std::string& identity,const ClapPatch& patch,QString& error,const ClapState& state={})const{
        ClapPreset p{QUuid::createUuid().toString(QUuid::Id128),name.trimmed(),identity,patch,state};
        if(!valid(p)||root_.isEmpty()){error="Enter a valid preset name (160 UTF-8 bytes maximum)";return {};}
        auto* doc=json_pack("{s:i,s:s,s:s,s:[]}", "version",state?2:1,"name",p.name.toUtf8().constData(),"identity",identity.c_str(),"params");
        if(!doc){error="Cannot encode preset";return {};}
        if(state)json_object_set_new(doc,"state",json_string(encode_clap_state(*state).c_str()));
        auto* params=json_object_get(doc,"params");
        for(auto [id,v]:patch)json_array_append_new(params,json_pack("[If]",static_cast<json_int_t>(id),v));
        char* raw=json_dumps(doc,JSON_COMPACT);json_decref(doc);
        QByteArray bytes=raw?QByteArray(raw):QByteArray();std::free(raw);
        if(bytes.isEmpty()||bytes.size()>limit||!QDir().mkpath(root_)){error="Cannot create preset storage";return {};}
        QSaveFile file(path(p.id));file.setDirectWriteFallback(false);
        if(!file.open(QIODevice::WriteOnly)||file.write(bytes)!=bytes.size()||!file.commit()){error="Cannot atomically save preset";return {};}
        error.clear();return p.id;
    }
    std::vector<ClapPreset> list(const std::string& identity)const{
        std::vector<ClapPreset> out;if(root_.isEmpty())return out;
        for(const auto& f:QDir(root_).entryInfoList({"*.json"},QDir::Files|QDir::NoSymLinks,QDir::Name)){
            ClapPreset p;QString error;
            if(read(f.completeBaseName(),p,error)&&p.identity==identity)out.push_back(std::move(p));
        }
        std::sort(out.begin(),out.end(),[](const auto& a,const auto& b){return a.name.localeAwareCompare(b.name)<0;});
        return out;
    }
};
}
