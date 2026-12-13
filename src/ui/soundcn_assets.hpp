#pragma once
#include <QByteArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QRegularExpression>
#include <QString>
#include <QList>
#include <QSet>
namespace hyperdsp::soundcn {
inline constexpr char revision[]="7cbfbb3f56e8548b81fb26410bdcea657447d087";
inline constexpr size_t catalogLimit=2*1024*1024,assetLimit=512*1024;
struct Item{QString slug,title,description;};
inline bool slugValid(const QString& name){
    static const QRegularExpression re("^[a-z0-9][a-z0-9-]{0,79}$");
    return re.match(name).hasMatch();
}
inline QList<Item> catalog(const QByteArray& bytes){
    if(bytes.isEmpty()||size_t(bytes.size())>catalogLimit)return {};
    QJsonParseError error;auto doc=QJsonDocument::fromJson(bytes,&error);
    if(error.error!=QJsonParseError::NoError||!doc.isObject())return {};
    auto arr=doc.object().value("items").toArray();if(arr.size()>2048)return {};
    QList<Item> out;QSet<QString> seen;
    for(const auto& entry:arr){
        auto obj=entry.toObject(),meta=obj.value("meta").toObject();
        auto slug=obj.value("name").toString(),author=obj.value("author").toString();
        auto duration=meta.value("duration").toDouble(-1);
        if(!slugValid(slug)||!(author=="Kenney"||author=="Kenney <https://kenney.nl>")||meta.value("license")!="CC0"||meta.value("format")!="mp3"||duration<=0||duration>10||seen.contains(slug))continue;
        seen.insert(slug);out.append({slug,obj.value("title").toString(slug).left(100),obj.value("description").toString().left(500)});
    }
    return out;
}
inline QByteArray mp3(const QByteArray& bytes,const QString& expected){
    if(bytes.isEmpty()||size_t(bytes.size())>assetLimit||!slugValid(expected))return {};
    auto s=QString::fromUtf8(bytes);
    auto field=[&](const QString& key,const QString& value){
        QRegularExpression re("\\b"+key+"\\s*:\\s*\"([^\"]*)\"");
        auto it=re.globalMatch(s);if(!it.hasNext())return false;auto match=it.next();return match.captured(1)==value&&!it.hasNext();
    };
    if(!field("name",expected)||!field("format","mp3")||!field("license","CC0")||!field("author","Kenney"))return {};
    static const QRegularExpression uri(R"re(\bdataUri\s*:\s*"data:audio/mpeg;base64,([A-Za-z0-9+/=]+)")re");
    auto it=uri.globalMatch(s);if(!it.hasNext())return {};
    auto payload=it.next().captured(1);if(it.hasNext())return {};
    auto result=QByteArray::fromBase64Encoding(payload.toLatin1(),QByteArray::AbortOnBase64DecodingErrors);
    if(!result||result.decoded.size()>256*1024)return {};
    return result.decoded;
}
}
