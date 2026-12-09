#pragma once
#include <QJsonObject>
#include <QJsonArray>
#include <QJsonDocument>
#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <QSaveFile>
#include <QUuid>
#include <QPointF>
#include <QString>
#include <QRegularExpression>
#include <jansson.h>
#include <cmath>
#include <map>
#include <vector>
#include <algorithm>
#include <iterator>
namespace hyperdsp {
struct RackGroup {
    QString name;
    std::vector<int> members;
    bool collapsed=false;
    bool operator==(const RackGroup&)const=default;
};
inline bool valid_rack_groups(const std::vector<RackGroup>& groups,int count){
    if(groups.size()>31||count<0||count>16)return false;
    for(size_t i=0;i<groups.size();++i){
        const auto& g=groups[i];const auto& m=g.members;
        if(g.name.trimmed().isEmpty()||g.name.toUtf8().size()>160||m.empty()||m.size()>16||
            m.front()<0||m.back()>=count||!std::is_sorted(m.begin(),m.end())||
            std::adjacent_find(m.begin(),m.end())!=m.end())return false;
        for(size_t j=0;j<i;++j){
            const auto& n=groups[j].members;
            if(m==n)return false;
            std::vector<int> intersection;
            std::set_intersection(m.begin(),m.end(),n.begin(),n.end(),std::back_inserter(intersection));
            if(!intersection.empty()&&intersection.size()!=m.size()&&intersection.size()!=n.size())return false;
        }
    }
    return true;
}
struct BuilderDocument {
    QJsonObject graph;
    std::map<int,QPointF> positions;
    QString name;
    std::vector<RackGroup> groups;
};
inline QJsonArray rack_members_json(const std::vector<int>& members){
    QJsonArray a;for(int n:members)a.append(n);return a;
}
inline bool has_rack_bypass(const QJsonObject& graph){
    return graph.contains("bypass_racks")&&(!graph.value("bypass_racks").isArray()||!graph.value("bypass_racks").toArray().isEmpty());
}
inline bool rack_bypassed(const QJsonObject& graph,const RackGroup& group){
    return graph.value("bypass_racks").toArray().contains(rack_members_json(group.members));
}
inline bool recover_bypass_groups(BuilderDocument& doc){
    if(!doc.graph.contains("bypass_racks"))return true;
    auto value=doc.graph.value("bypass_racks");
    if(!value.isArray()||value.toArray().size()>31)return false;
    auto groups=doc.groups;
    std::vector<std::vector<int>> seen;
    const int count=int(doc.graph.value("nodes").toArray().size());
    for(auto entry:value.toArray()){
        if(!entry.isArray()||entry.toArray().isEmpty()||entry.toArray().size()>16)return false;
        RackGroup group{"Bypassed rack",{},false};
        for(auto id:entry.toArray()){
            int n=id.toInt(-1);if(!id.isDouble()||n<0||n>=count||id.toDouble()!=n||
                (!group.members.empty()&&n<=group.members.back()))return false;
            group.members.push_back(n);
        }
        if(std::find(seen.begin(),seen.end(),group.members)!=seen.end())return false;
        seen.push_back(group.members);
        if(std::none_of(groups.begin(),groups.end(),[&](const auto& g){return g.members==group.members;}))
            groups.push_back(std::move(group));
    }
    if(!valid_rack_groups(groups,count))return false;
    doc.groups=std::move(groups);return true;
}
inline QJsonObject builder_document_json(const BuilderDocument& d){
    QJsonArray layout;
    for(auto& [id,p]:d.positions)layout.append(QJsonObject{{"id",id},{"x",p.x()},{"y",p.y()}});
    QJsonObject doc{{"version",d.groups.empty()?1:2},{"graph",d.graph},{"positions",layout},{"name",d.name}};
    if(!d.groups.empty()){
        QJsonArray groups;
        for(const auto& g:d.groups){
            QJsonArray members;for(int n:g.members)members.append(n);
            groups.append(QJsonObject{{"name",g.name},{"members",members},{"collapsed",g.collapsed}});
        }
        doc["groups"]=groups;
    }
    return doc;
}
class BuilderStorage {
    QString root_;
    static constexpr qsizetype limit=96*1024;
    static bool validId(const QString& id){return QRegularExpression("^[a-f0-9]{32}$").match(id).hasMatch();}
    static bool decode(const QJsonObject& obj,BuilderDocument& out,QString& error){
        auto fail=[&](const char* msg){error=QString::fromUtf8(msg);return false;};
        const bool grouped=obj.value("version")==2;
        if((obj.value("version")!=1&&!grouped)||!obj.value("graph").isObject()||!obj.value("positions").isArray()||!obj.value("name").isString())
            return fail("Unknown or malformed editor document");
        BuilderDocument d;d.graph=obj.value("graph").toObject();d.name=obj.value("name").toString();
        if(d.name.toUtf8().size()>160||QJsonDocument(d.graph).toJson(QJsonDocument::Compact).size()>65536)
            return fail("Editor document exceeds size limits");
        auto nodes=d.graph.value("nodes").toArray();auto positions=obj.value("positions").toArray();
        if(positions.size()>18)return fail("Too many layout positions");
        for(auto v:positions){
            auto p=v.toObject();auto id=p.value("id"),x=p.value("x"),y=p.value("y");
            if(!id.isDouble()||!x.isDouble()||!y.isDouble())return fail("Malformed layout position");
            double n=id.toDouble(),xx=x.toDouble(),yy=y.toDouble();
            if(!std::isfinite(n)||n!=std::floor(n)||n<-2||n>=16||n>=nodes.size()||
                !std::isfinite(xx)||!std::isfinite(yy)||std::abs(xx)>5000||std::abs(yy)>5000||
                !d.positions.emplace(int(n),QPointF(xx,yy)).second)return fail("Invalid layout position");
        }
        if(grouped){
            auto groups=obj.value("groups");if(!groups.isArray()||groups.toArray().size()>31)return fail("Malformed rack groups");
            for(auto v:groups.toArray()){
                auto g=v.toObject();
                if(!g.value("name").isString()||!g.value("members").isArray()||!g.value("collapsed").isBool()||g.value("members").toArray().size()>16)
                    return fail("Malformed rack group");
                RackGroup group{g.value("name").toString(),{},g.value("collapsed").toBool()};
                for(auto id:g.value("members").toArray()){
                    auto n=id.toInt(-1);if(n<0||n>=16||!id.isDouble()||id.toDouble()!=n)return fail("Invalid rack member");
                    group.members.push_back(n);
                }
                d.groups.push_back(std::move(group));
            }
            if(!valid_rack_groups(d.groups,int(nodes.size())))return fail("Overlapping, duplicate or invalid rack groups");
        }else if(obj.contains("groups"))return fail("Rack groups require editor version 2");
        if(!recover_bypass_groups(d))return fail("Invalid rack bypass membership");
        out=std::move(d);error.clear();return true;
    }
    bool read(const QString& path,BuilderDocument& d,QString& error)const{
        QFile file(path);
        if(!file.open(QIODevice::ReadOnly)||file.size()>limit){error="Cannot read editor document (96 KiB limit)";return false;}
        auto bytes=file.read(limit+1);if(bytes.size()>limit){error="Editor document too large";return false;}
        json_error_t strict{};auto* parsed=json_loadb(bytes.constData(),size_t(bytes.size()),JSON_REJECT_DUPLICATES,&strict);
        if(!parsed){error=QString::fromUtf8(strict.text);return false;}json_decref(parsed);
        auto doc=QJsonDocument::fromJson(bytes);
        return decode(doc.object(),d,error);
    }
    bool write(const QString& path,const BuilderDocument& d,QString& error)const{
        BuilderDocument checked;auto obj=builder_document_json(d);
        if(!decode(obj,checked,error))return false;
        auto bytes=QJsonDocument(obj).toJson(QJsonDocument::Compact);
        if(bytes.size()>limit||root_.isEmpty()||!QDir().mkpath(QFileInfo(path).absolutePath())){error="Cannot create editor storage";return false;}
        QSaveFile file(path);file.setDirectWriteFallback(false);
        if(!file.open(QIODevice::WriteOnly)||file.write(bytes)!=bytes.size()||!file.commit()){error="Cannot atomically save editor document";return false;}
        error.clear();return true;
    }
    QString path(const QString& relative)const{return root_.isEmpty()?QString():QDir(root_).filePath(relative);}
public:
    explicit BuilderStorage(QString root={}):root_(std::move(root)){}
    bool hasRecovery()const{return !root_.isEmpty()&&QFileInfo::exists(path("recovery.json"));}
    bool archiveRecovery(QString& error)const{
        if(!hasRecovery()){error="Recovery file unavailable";return false;}
        auto backup=path("recovery-unreadable-"+QUuid::createUuid().toString(QUuid::Id128)+".json");
        if(!QFile::copy(path("recovery.json"),backup)){error="Cannot preserve unreadable recovery";return false;}
        return true;
    }
    bool hasPrevious()const{return !root_.isEmpty()&&QFileInfo::exists(path("previous.json"));}
    bool readRecovery(BuilderDocument& d,QString& e)const{return read(path("recovery.json"),d,e);}
    bool saveRecovery(const BuilderDocument& d,QString& e)const{return write(path("recovery.json"),d,e);}
    bool readPrevious(BuilderDocument& d,QString& e)const{return read(path("previous.json"),d,e);}
    bool savePrevious(const BuilderDocument& d,QString& e)const{return write(path("previous.json"),d,e);}
    QString savePreset(const QString& name,BuilderDocument d,QString& e)const{
        d.name=name.trimmed();if(d.name.isEmpty()){e="Enter a preset name";return {};}
        if(root_.isEmpty()){e="Editor storage unavailable";return {};}
        auto id=QUuid::createUuid().toString(QUuid::Id128);
        return write(path("presets/"+id+".json"),d,e)?id:QString();
    }
    bool readPreset(const QString& id,BuilderDocument& d,QString& e)const{
        if(!validId(id)){e="Invalid preset identity";return false;}
        return read(path("presets/"+id+".json"),d,e);
    }
    struct Preset {QString id,name;};
    std::vector<Preset> presets()const{
        std::vector<Preset> result;if(root_.isEmpty())return result;
        auto entries=QDir(path("presets")).entryInfoList({"*.json"},QDir::Files|QDir::NoSymLinks,QDir::Name);
        for(auto& f:entries){auto id=f.completeBaseName();BuilderDocument d;QString e;
            if(validId(id)&&readPreset(id,d,e))result.push_back({id,d.name});
        }
        return result;
    }
    static bool readGraph(const QString& path,BuilderDocument& d,QString& error){
        QFile file(path);
        if(!file.open(QIODevice::ReadOnly)||file.size()>65536){error="Cannot read graph (64 KiB limit)";return false;}
        auto bytes=file.read(65537);if(bytes.size()>65536){error="Graph too large";return false;}
        json_error_t strict{};auto* parsed=json_loadb(bytes.constData(),size_t(bytes.size()),JSON_REJECT_DUPLICATES,&strict);
        if(!parsed){error=QString::fromUtf8(strict.text);return false;}json_decref(parsed);
        auto doc=QJsonDocument::fromJson(bytes);
        if(!doc.isObject()){error="Expected a graph object";return false;}
        BuilderDocument next{doc.object(),{}, {}};
        if(!recover_bypass_groups(next)){error="Invalid rack bypass membership";return false;}
        d=std::move(next);return true;
    }
};
}
