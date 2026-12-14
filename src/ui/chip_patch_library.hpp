#pragma once
#include "framework/dsp/chip_patch_import.hpp"
#include <obs-module.h>
#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QMap>
#include <QSaveFile>
#include <QString>
#include <QStringList>
#include <functional>
namespace hyperdsp::ui {
struct ChipPatchAlias {
    QString bank,name,game,category;
    bool partial=false;
    bool operator==(const ChipPatchAlias&)const=default;
    QString label()const{return name+" · "+bank+(game.isEmpty()?"":" · "+game)+(category.isEmpty()?"":" · "+category);}
};
struct ChipLibraryEntry {
    ChipKind chip=ChipKind::YM2612;
    ChipSettings settings;
    std::vector<ChipPatchAlias> aliases;
    bool favorite=false;
};
class ChipPatchLibrary {
public:
    using Entries=QMap<QString,ChipLibraryEntry>;
    struct ImportResult {int files=0,skipped=0,patches=0,added=0,aliases=0;bool capped=false;QStringList errors;};
private:
    QString root_;
    static constexpr qsizetype byteLimit=64*1024*1024,entryLimit=20000,aliasLimit=100000;
    QString path()const{return QDir(root_).filePath("patches-v1.json");}
    static bool labelValid(const QString& s){return s.size()<=1024&&!s.contains(QChar(0));}
    static bool valid(const ChipLibraryEntry& e){
        if(!chip_import_supported(e.chip)||e.aliases.empty()||e.aliases.size()>size_t(aliasLimit))return false;
        for(unsigned i=0;i<e.settings.values.size();++i){
            auto f=CS(i);int v=e.settings.values[i],max=chip_setting_max(e.chip,f);
            bool fm=f==CS::FmAlgorithm||f==CS::FmFeedback||i>=unsigned(CS::Op1Multiple);
            if(fm&&max>=0){if(v<0||v>max)return false;}
            else if(v!=-1)return false;
        }
        if(e.settings.custom_wave)return false;
        for(auto& a:e.aliases)if(a.bank.isEmpty()||a.name.isEmpty()||!labelValid(a.bank)||!labelValid(a.name)||!labelValid(a.game)||!labelValid(a.category))return false;
        return true;
    }
    static QString id(const ChipLibraryEntry& e){
        QByteArray data;data.append(char(unsigned(e.chip)));
        for(int v:e.settings.values)data.append(char(v+1));
        return QString::fromLatin1(QCryptographicHash::hash(data,QCryptographicHash::Sha256).toHex());
    }
    bool save(const Entries& entries,QString& error)const{
        if(entries.size()>entryLimit){error="Library entry limit reached.";return false;}
        QJsonArray array;qsizetype aliases=0;
        for(auto it=entries.cbegin();it!=entries.cend();++it){
            const auto& e=it.value();
            aliases+=qsizetype(e.aliases.size());
            if(aliases>aliasLimit||!valid(e)||id(e)!=it.key()){error="Invalid or oversized patch library.";return false;}
            QJsonArray regs,origins;for(int v:e.settings.values)regs.append(v);
            for(auto& a:e.aliases)origins.append(QJsonObject{{"bank",a.bank},{"name",a.name},{"game",a.game},{"category",a.category},{"partial",a.partial}});
            array.append(QJsonObject{{"chip",int(e.chip)},{"registers",regs},{"origins",origins},{"favorite",e.favorite}});
        }
        auto bytes=QJsonDocument(QJsonObject{{"version",1},{"entries",array}}).toJson(QJsonDocument::Compact);
        if(bytes.size()>byteLimit){error="Library storage limit reached.";return false;}
        QSaveFile f(path());f.setDirectWriteFallback(false);
        if(!f.open(QIODevice::WriteOnly)||f.write(bytes)!=bytes.size()||!f.commit()){error="Cannot atomically save library.";return false;}
        error.clear();return true;
    }
    bool mutate(Entries& out,QString& error,const std::function<bool(Entries&)>& fn)const{
        if(root_.isEmpty()||!QDir().mkpath(root_)){error="Patch library storage unavailable.";return false;}
        QLockFile lock(path()+".lock");
        if(!lock.tryLock(0)){error="Patch library is busy; try again.";return false;}
        Entries latest;if(!load(latest,error))return false;
        if(!fn(latest))return false;
        if(!save(latest,error))return false;
        out=std::move(latest);return true;
    }
public:
    explicit ChipPatchLibrary(QString root):root_(std::move(root)){}
    static QString defaultRoot(){
        auto env=qgetenv("HYPERDSP_CHIP_LIBRARY_ROOT");
        if(!env.isEmpty())return QString::fromUtf8(env);
        char* p=obs_module_config_path("chip-patch-library");QString result=p?QString::fromUtf8(p):QString();bfree(p);return result;
    }
    bool load(Entries& out,QString& error)const{
        if(root_.isEmpty()){error="Patch library storage unavailable.";return false;}
        QFile f(path());QFileInfo info(f);
        if(!info.exists()&&!info.isSymLink()){out.clear();error.clear();return true;}
        error="Invalid or unreadable patch library; existing file preserved.";
        if(info.isSymLink()||!f.open(QIODevice::ReadOnly)||f.size()>byteLimit)return false;
        auto bytes=f.read(byteLimit+1);if(bytes.size()>byteLimit)return false;
        auto doc=QJsonDocument::fromJson(bytes);auto obj=doc.object();
        if(!doc.isObject()||obj.value("version").toInt(-1)!=1||!obj.value("entries").isArray())return false;
        auto array=obj.value("entries").toArray();if(array.size()>entryLimit)return false;
        Entries result;qsizetype aliases=0;
        for(auto item:array){
            auto o=item.toObject();int k=o.value("chip").toInt(-1);
            if(k<0||k>=int(chip_count)||!o.value("registers").isArray()||!o.value("origins").isArray()||!o.value("favorite").isBool())return false;
            ChipLibraryEntry e;e.chip=ChipKind(k);e.favorite=o.value("favorite").toBool();
            auto regs=o.value("registers").toArray();if(regs.size()!=qsizetype(e.settings.values.size()))return false;
            for(qsizetype i=0;i<regs.size();++i){auto v=regs[i];if(!v.isDouble()||v.toDouble()!=v.toInt(-999))return false;e.settings.values[size_t(i)]=v.toInt();}
            auto origins=o.value("origins").toArray();aliases+=origins.size();if(aliases>aliasLimit)return false;
            for(auto a:origins){
                auto x=a.toObject();
                if(!x.value("bank").isString()||!x.value("name").isString()||!x.value("game").isString()||!x.value("category").isString()||!x.value("partial").isBool())return false;
                e.aliases.push_back({x.value("bank").toString(),x.value("name").toString(),x.value("game").toString(),x.value("category").toString(),x.value("partial").toBool()});
            }
            if(!valid(e)||result.contains(id(e)))return false;
            result.insert(id(e),std::move(e));
        }
        out=std::move(result);error.clear();return true;
    }
    bool favorite(const QString& key,bool favorite,Entries& out,QString& error)const{
        return mutate(out,error,[&](Entries& entries){auto it=entries.find(key);if(it==entries.end()){error="Patch no longer in library.";return false;}it->favorite=favorite;return true;});
    }
    bool importPath(const QString& input,ChipKind chip,const QString& game,const QString& category,Entries& out,ImportResult& report,QString& error)const{
        report={};error.clear();
        if(!chip_import_supported(chip)||!labelValid(game)||!labelValid(category)){error="Invalid target chip or metadata.";return false;}
        QFileInfo root(input);if(!root.exists()||root.isSymLink()){error="Choose a local patch file or folder.";return false;}
        QStringList paths;auto supported=[](const QFileInfo& f){auto ext=f.suffix().toLower();return ext=="opm"||ext=="tfi"||ext=="vgi"||ext=="vgm"||ext=="vgz";};
        if(root.isDir()){
            QDirIterator iter(root.absoluteFilePath(),QDir::Files|QDir::NoSymLinks,QDirIterator::Subdirectories);
            unsigned scanned=0;
            while(iter.hasNext()){
                iter.next();if(++scanned>10000||paths.size()>=2048){report.capped=true;break;}
                if(supported(iter.fileInfo()))paths.append(iter.filePath());
            }
            paths.sort(Qt::CaseInsensitive);
        }else if(root.isFile()&&supported(root))paths.append(root.absoluteFilePath());
        if(paths.isEmpty()){error="No supported OPM, TFI, VGI, VGM or VGZ files found.";return false;}
        Entries pending;qsizetype bytesRead=0,originCount=0;
        auto skipped=[&](const QString& file,const QString& why){++report.skipped;if(report.errors.size()<6)report.errors.append(file+": "+why);};
        for(const auto& path:paths){
            QFile f(path);QFileInfo info(f);
            const auto format=info.suffix().toLower().toStdString();
            const auto limit=chip_vgm_format(format)?qint64(chip_vgm_limit):qint64(2*1024*1024);
            if(info.isSymLink()||!f.open(QIODevice::ReadOnly)||f.size()>limit){skipped(info.fileName(),"Cannot read file or file exceeds format limit");continue;}
            auto bytes=f.read(limit+1);bytesRead+=bytes.size();if(bytesRead>byteLimit){report.capped=true;break;}
            std::string err;
            auto patches=import_chip_patches(chip,format,info.completeBaseName().toStdString(),std::string_view(bytes.constData(),size_t(bytes.size())),err);
            if(patches.empty()){skipped(info.fileName(),QString::fromStdString(err));continue;}
            ++report.files;
            for(const auto& p:patches){
                ChipLibraryEntry e;e.chip=chip;e.settings=p.settings;
                ChipPatchAlias alias{info.absoluteFilePath(),QString::fromStdString(p.name),game,category,p.approximate};
                e.aliases.push_back(alias);
                if(!valid(e)){skipped(info.fileName(),"Invalid patch metadata");continue;}
                auto key=id(e);
                if((!pending.contains(key)&&pending.size()>=entryLimit)||originCount>=aliasLimit){report.capped=true;break;}
                auto it=pending.find(key);
                if(it==pending.end()){pending.insert(key,std::move(e));++originCount;}
                else if(std::find(it->aliases.begin(),it->aliases.end(),alias)==it->aliases.end()){it->aliases.push_back(alias);++originCount;}
                ++report.patches;
            }
            if(report.capped&& (pending.size()>=entryLimit||originCount>=aliasLimit))break;
        }
        if(pending.isEmpty()){error="No valid patches imported.";if(!report.errors.isEmpty())error+=" "+report.errors.first();return false;}
        return mutate(out,error,[&](Entries& entries){
            for(auto it=pending.cbegin();it!=pending.cend();++it){
                auto existing=entries.find(it.key());
                if(existing==entries.end()){entries.insert(it.key(),it.value());++report.added;report.aliases+=int(it->aliases.size());}
                else for(const auto& alias:it->aliases)if(std::find(existing->aliases.begin(),existing->aliases.end(),alias)==existing->aliases.end()){existing->aliases.push_back(alias);++report.aliases;}
            }
            return true;
        });
    }
};
}
