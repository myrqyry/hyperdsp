#pragma once
#include <QSvgRenderer>
#include <QXmlStreamReader>
#include <QIconEngine>
#include <QIcon>
#include <QPainter>
#include <QPixmap>
#include <QSet>
#include <QRegularExpression>
namespace hyperdsp::padsvg {
inline constexpr qsizetype maxBytes=64*1024;
// Static, self-contained SVG icon subset. No external assets, scripts,
// animation, embedded images, CSS stylesheets or reference expansion.
inline bool valid(const QByteArray& bytes){
    if(bytes.isEmpty()||bytes.size()>maxBytes)return false;
    static const QSet<QString> elements={"svg","g","path","rect","circle","ellipse","line","polyline","polygon","defs","linearGradient","radialGradient","stop","title","desc"};
    static const QSet<QString> attributes={"id","viewBox","width","height","x","y","x1","x2","y1","y2","cx","cy","r","rx","ry","fx","fy","d","points","transform","fill","fill-rule","fill-opacity","stroke","stroke-width","stroke-linecap","stroke-linejoin","stroke-miterlimit","stroke-dasharray","stroke-dashoffset","stroke-opacity","opacity","color","offset","stop-color","stop-opacity","gradientUnits","gradientTransform","spreadMethod","preserveAspectRatio","version"};
    static const QRegularExpression localPaint("^url\\(#[A-Za-z_][A-Za-z0-9_.:-]*\\)$");
    QXmlStreamReader xml(bytes);int depth=0,nodes=0;bool root=false;
    while(!xml.atEnd()){
        auto token=xml.readNext();
        if(token==QXmlStreamReader::DTD||token==QXmlStreamReader::EntityReference||token==QXmlStreamReader::ProcessingInstruction)return false;
        if(token==QXmlStreamReader::StartElement){
            if(++depth>32||++nodes>1024)return false;
            auto name=xml.name().toString();
            if(!elements.contains(name)||(depth==1&&name!="svg"))return false;
            auto ns=xml.namespaceUri();if(!ns.isEmpty()&&ns!=QStringLiteral("http://www.w3.org/2000/svg"))return false;
            root=true;
            for(auto attr:xml.attributes()){
                auto key=attr.name().toString(),value=attr.value().toString().trimmed();
                if(!attr.namespaceUri().isEmpty()||!attributes.contains(key))return false;
                if(value.contains("url",Qt::CaseInsensitive)&&!((key=="fill"||key=="stroke")&&localPaint.match(value).hasMatch()))return false;
            }
        }else if(token==QXmlStreamReader::EndElement)--depth;
    }
    if(!root||xml.hasError()||depth)return false;
    QSvgRenderer renderer(bytes);
    const auto size=renderer.viewBoxF();
    return renderer.isValid()&&size.isValid()&&size.width()<=100000&&size.height()<=100000;
}
inline QByteArray decode(const QByteArray& encoded){
    if(encoded.size()>maxBytes*2)return {};
    auto data=QByteArray::fromBase64Encoding(encoded,QByteArray::AbortOnBase64DecodingErrors);
    return data&&valid(data.decoded)?data.decoded:QByteArray();
}
class Engine final:public QIconEngine{
    QByteArray bytes_;bool tint_;QColor color_;
public:
    Engine(QByteArray bytes,bool tint,QColor color):bytes_(std::move(bytes)),tint_(tint),color_(color){}
    QIconEngine* clone()const override{return new Engine(bytes_,tint_,color_);}
    QPixmap pixmap(const QSize& size,QIcon::Mode,QIcon::State)override{
        if(size.isEmpty()||size.width()>2048||size.height()>2048)return {};
        QPixmap result(size);result.fill(Qt::transparent);
        QPainter painter(&result);painter.setRenderHint(QPainter::Antialiasing);
        QSvgRenderer renderer(bytes_);auto view=renderer.viewBoxF().size();
        view.scale(QSizeF(size),Qt::KeepAspectRatio);
        renderer.render(&painter,QRectF((size.width()-view.width())/2,(size.height()-view.height())/2,view.width(),view.height()));
        if(tint_){painter.setCompositionMode(QPainter::CompositionMode_SourceIn);painter.fillRect(result.rect(),color_);}
        return result;
    }
    void paint(QPainter* p,const QRect& rect,QIcon::Mode mode,QIcon::State state)override{
        const auto ratio=p->device()->devicePixelRatioF();
        auto px=pixmap((QSizeF(rect.size())*ratio).toSize(),mode,state);
        p->drawPixmap(rect,px);
    }
    QSize actualSize(const QSize& size,QIcon::Mode,QIcon::State)override{return size;}
};
inline QIcon icon(const QByteArray& bytes,bool tint,const QColor& color){
    return valid(bytes)?QIcon(new Engine(bytes,tint,color)):QIcon();
}
}
