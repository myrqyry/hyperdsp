#include "effect_builder.hpp"
#include "builder_graph_edit.hpp"
#include "clap_editor_job.hpp"
#include "ui_future.hpp"
#include "filter_analysis.hpp"
#include <QDialog>
#include <QDockWidget>
#include <QThread>
#include "audition_panel.hpp"
#include "effect-metadata.hpp"
#include "framework/dsp/monitor_spectrum.hpp"
#include "framework/dsp/monitor_analysis.hpp"
#include "framework/dsp/graph_preview.hpp"
#include <future>
#include <chrono>
#include <QStackedWidget>
#include <QPaintEvent>
#include <QShowEvent>
#include <QHideEvent>
#include "interop/external_inputs.hpp"
#include <QStandardItemModel>
#include <obs-module.h>
#include <obs-frontend-api.h>
#include <QApplication>
#include <QPalette>
#include <QStyle>
#include <QEvent>
#include <QComboBox>
#include <QAbstractItemView>
#include <memory>
#include <algorithm>
#include <QCheckBox>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFile>
#include <QSaveFile>
#include <QDir>
#include <QFileInfo>
#include <QFormLayout>
#include <QGraphicsView>
#include <QGraphicsScene>
#include <QGraphicsPathItem>
#include <QGraphicsEllipseItem>
#include <QResizeEvent>
#include <QFontMetrics>
#include <QGraphicsSimpleTextItem>
#include <QHeaderView>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QScrollArea>
#include <QSplitter>
#include <QTableWidget>
#include <QVBoxLayout>
#include <QSignalBlocker>
#include <QTimer>
#include <QPainter>
#include <QPointer>
#include <QMessageBox>
#include <QGraphicsSceneMouseEvent>
#include <QMouseEvent>
#include <QKeyEvent>
#include <QKeySequence>
#include <QWheelEvent>
#include <QPainterPathStroker>
#include <QMenu>
#include <functional>
#include <set>
#include <QTabWidget>
#include <QUuid>
#include <cmath>
#include <cstring>
#include <jansson.h>
namespace hyperdsp {
namespace {
class FormulaPreview final : public QWidget {
    FormulaCurve curve_;
public:
    explicit FormulaPreview(QWidget* parent=nullptr):QWidget(parent){
        setMinimumHeight(66);setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);
        setAccessibleName("Custom LFO waveform preview");
    }
    void setCurve(const FormulaCurve& c){
        curve_=c;setProperty("curveValid",c.valid);
        setAccessibleDescription(c.valid?"One interpolated cycle, range minus one to one":"Invalid formula");
        update();
    }
protected:
    void paintEvent(QPaintEvent*) override{
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
        QRectF box=QRectF(rect()).adjusted(1,1,-1,-1);
        p.setPen(palette().color(QPalette::Mid));p.setBrush(palette().color(QPalette::Base));p.drawRoundedRect(box,5,5);
        if(!curve_.valid){p.setPen(palette().color(QPalette::Text));p.drawText(box,Qt::AlignCenter,"Invalid formula");return;}
        auto r=box.adjusted(8,7,-8,-7);
        p.setPen(palette().color(QPalette::Mid));p.drawLine(r.left(),r.center().y(),r.right(),r.center().y());
        QPainterPath path;
        for(unsigned i=0;i<=FormulaCurve::size;++i){
            double x=r.left()+r.width()*i/FormulaCurve::size;
            double y=r.center().y()-curve_.points[i%FormulaCurve::size]*r.height()/2;
            if(i==0)path.moveTo(x,y);else path.lineTo(x,y);
        }
        p.setPen(QPen(palette().color(QPalette::Highlight),1.8));p.drawPath(path);
    }
};
QString qs(const std::string& s){return QString::fromUtf8(s.data(),qsizetype(s.size()));}
QJsonObject json(obs_data_t* data){return QJsonDocument::fromJson(obs_data_get_json(data)).object();}
QString effectName(const QJsonObject& item){return item.value("name").toString(item.value("id").toString());}
QPushButton* button(const QString& text,const char* name,QWidget* parent){
    auto* p=new QPushButton(text,parent);p->setObjectName(name);return p;
}
// The host palette is authoritative. Blend semantic roles, never fixed hues.
QColor blend(QColor a,QColor b,double t){
    return QColor::fromRgbF(a.redF()*(1-t)+b.redF()*t,a.greenF()*(1-t)+b.greenF()*t,a.blueF()*(1-t)+b.blueF()*t);
}
double luminance(QColor c){
    auto linear=[](double x){return x<=.04045?x/12.92:std::pow((x+.055)/1.055,2.4);};
    return .2126*linear(c.redF())+.7152*linear(c.greenF())+.0722*linear(c.blueF());
}
double contrast(QColor a,QColor b){
    double x=luminance(a),y=luminance(b);return (std::max(x,y)+.05)/(std::min(x,y)+.05);
}
QColor readable(QColor preferred,QColor bg,QColor alternative,double minimum){
    if(contrast(preferred,bg)>=minimum)return preferred;
    for(int i=1;i<=20;++i){auto candidate=blend(preferred,alternative,i/20.);if(contrast(candidate,bg)>=minimum)return candidate;}
    // If the host roles themselves have insufficient contrast, use the
    // achromatic endpoint that is readable against the actual surface.
    QColor neutral=luminance(bg)>.179?Qt::black:Qt::white;
    for(int i=1;i<=20;++i){auto candidate=blend(preferred,neutral,i/20.);if(contrast(candidate,bg)>=minimum)return candidate;}
    return neutral;
}
// QWidget palettes may be specialized by the host stylesheet, and inactive
// or disabled windows may use different semantic roles. Never sample the
// application's default when a more specific widget is being painted.
QPalette effectivePalette(const QWidget* widget){
    auto p=widget->palette();
    p.setCurrentColorGroup(!widget->isEnabled()?QPalette::Disabled:
        widget->isActiveWindow()?QPalette::Active:QPalette::Inactive);
    return p;
}
struct GraphColors {
    QColor base,text,accent,edge,outline,terminal,native,external;
    explicit GraphColors(const QPalette& p){
        base=p.color(QPalette::Base);
        text=readable(p.color(QPalette::Text),base,p.color(QPalette::WindowText),4.5);
        accent=readable(p.color(QPalette::Highlight),base,text,3);
        edge=readable(p.color(QPalette::Link),base,text,3);
        outline=readable(p.color(QPalette::Mid),base,text,3);
        terminal=blend(base,accent,.16);native=blend(base,p.color(QPalette::Button),.65);
        external=blend(base,p.color(QPalette::Link),.12);
    }
};
constexpr qreal cardRadius=9; // Colorway shape_md; custom graphics fallback
void pill(QPainter& p,const QRectF& rect){
    if(rect.width()<=0||rect.height()<=0)return;
    const qreal radius=std::min(rect.width(),rect.height())/2;
    p.drawRoundedRect(rect,radius,radius);
}
class MonitorPlot final:public QWidget {
public:
    GraphMonitorFrame frame{};
    MonitorSpectrum analyzer;
    MonitorSpectrum::Bins input{},output{};
    bool valid=false;
    explicit MonitorPlot(QWidget* parent):QWidget(parent){setProperty("hyperdspThemePlot",true);setBackgroundRole(QPalette::Base);setForegroundRole(QPalette::Text);setMinimumHeight(200);setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Expanding);}
    void setFrame(const GraphMonitorFrame& next){
        if(!valid||frame.sequence!=next.sequence||frame.epoch!=next.epoch){
            frame=next;input=analyzer.analyze(frame.input);output=analyzer.analyze(frame.output);
        }
        valid=true;update();
    }
    void clear(){valid=false;update();}
protected:
    void paintEvent(QPaintEvent*)override{
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
        GraphColors colors(effectivePalette(this));
        QColor in=colors.edge;
        QColor out=colors.accent;
        p.fillRect(rect(),colors.base);p.setPen(colors.text);
        const int left=43,right=9,top=23,bottom=19;
        const double w=width()-left-right,h=(height()-2*(top+bottom))/2.;
        if(w<20||h<20)return;
        QRectF wave(left,top,w,h),spectrum(left,top+bottom+h+top,w,h);
        auto line=[&](QRectF area,double y){p.setPen(QPen(blend(colors.base,colors.text,.19),1));p.drawLine(QPointF(area.left(),y),QPointF(area.right(),y));};
        auto label=[&](QRectF area,QString text){p.setPen(colors.text);p.drawText(QRectF(4,area.top()-20,width()-8,18),Qt::AlignLeft|Qt::AlignVCenter,text);};
        label(wave,valid?QString("Waveform · channel 1 · %1 ms").arg(1000.*monitor_samples/frame.rate,0,'f',1):QString("Waveform · channel 1"));label(spectrum,"Spectrum · dBFS peak amplitude");
        for(double value:{1.,0.,-1.}){
            double y=wave.center().y()-value*wave.height()/2;line(wave,y);
            p.setPen(colors.text);p.drawText(QRectF(1,y-8,left-5,16),Qt::AlignRight|Qt::AlignVCenter,QString::number(value));
        }
        for(int db:{0,-30,-60,-90}){
            double y=spectrum.top()+(-db/90.)*h;line(spectrum,y);
            p.setPen(colors.text);p.drawText(QRectF(1,y-8,left-5,16),Qt::AlignRight|Qt::AlignVCenter,QString::number(db));
        }
        if(!valid){
            p.setPen(colors.text);p.drawText(wave,Qt::AlignCenter,"Waiting for audio");return;
        }
        auto wavePath=[&](const auto& samples,QColor color,Qt::PenStyle style){
            QPainterPath path;
            for(unsigned i=0;i<samples.size();++i){
                QPointF point(wave.left()+w*i/(samples.size()-1),wave.center().y()-std::clamp(samples[i],-1.f,1.f)*h/2);
                if(!i)path.moveTo(point);else path.lineTo(point);
            }
            p.save();p.setClipRect(wave);p.setPen(QPen(color,1.4,style));p.drawPath(path);p.restore();
        };
        wavePath(frame.input,in,Qt::DashLine);wavePath(frame.output,out,Qt::SolidLine);
        const double low=std::max(20.,double(frame.rate)/monitor_samples),high=frame.rate/2.;
        auto x=[&](double hz){return spectrum.left()+w*std::log(hz/low)/std::log(high/low);};
        for(double hz:{100.,1000.,10000.})if(hz>low&&hz<high){
            double xx=x(hz);p.setPen(QPen(blend(colors.base,colors.text,.19),1));p.drawLine(QPointF(xx,spectrum.top()),QPointF(xx,spectrum.bottom()));
            p.setPen(colors.text);p.drawText(QRectF(xx-20,spectrum.bottom()+1,40,16),Qt::AlignHCenter,hz>=1000?QString::number(hz/1000)+"k":QString::number(hz));
        }
        auto spectrumPath=[&](const auto& bins,QColor color,Qt::PenStyle style){
            QPainterPath path;bool first=true;
            for(unsigned i=1;i<bins.size();++i){
                double hz=double(i)*frame.rate/monitor_samples;if(hz<low)continue;
                QPointF point(x(hz),spectrum.top()+h*(-std::clamp(bins[i],-90.f,0.f)/90.));
                if(first){path.moveTo(point);first=false;}else path.lineTo(point);
            }
            p.save();p.setClipRect(spectrum);p.setPen(QPen(color,1.5,style));p.drawPath(path);p.restore();
        };
        spectrumPath(input,in,Qt::DashLine);spectrumPath(output,out,Qt::SolidLine);
    }
};
class LiveAnalysisPlot final:public QWidget {
    GraphMonitorFrameV2 frame_{};
    SpectrumDifference difference_{};
    int view_=1;
    bool valid_=false;
public:
    explicit LiveAnalysisPlot(QWidget* parent):QWidget(parent){setProperty("hyperdspThemePlot",true);setBackgroundRole(QPalette::Base);setForegroundRole(QPalette::Text);setMinimumHeight(180);setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Expanding);}
    void setView(int view){view_=view;update();}
    void setFrame(const GraphMonitorFrameV2& frame,const MonitorSpectrum::Bins& input,const MonitorSpectrum::Bins& output){
        frame_=frame;difference_=spectrum_difference(input,output);valid_=true;update();
    }
    void clear(){valid_=false;update();}
protected:
    void paintEvent(QPaintEvent*)override{
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);GraphColors c(effectivePalette(this));
        p.fillRect(rect(),c.base);p.setPen(c.text);
        if(!valid_){p.drawText(rect(),Qt::AlignCenter,"Waiting for audio");return;}
        const QColor grid=blend(c.base,c.text,.19);
        if(view_==1){
            if(!frame_.stereo){p.drawText(rect(),Qt::AlignCenter,"Stereo layout required");return;}
            const double size=std::min(width()-28.,height()-46.);
            if(size<40)return;
            QRectF area((width()-size)/2,22,size,size);
            const auto center=area.center();double radius=size/2;
            p.setPen(QPen(grid,1));p.drawEllipse(area);
            p.drawEllipse(center,radius/2,radius/2);
            p.drawLine(QPointF(center.x(),area.top()),QPointF(center.x(),area.bottom()));
            p.drawLine(QPointF(area.left(),center.y()),QPointF(area.right(),center.y()));
            p.drawLine(center+QPointF(-radius*.707,-radius*.707),center+QPointF(radius*.707,radius*.707));
            p.drawLine(center+QPointF(radius*.707,-radius*.707),center+QPointF(-radius*.707,radius*.707));
            p.setPen(c.text);p.drawText(QRectF(0,2,width(),18),Qt::AlignCenter,"Mid · mono");
            p.drawText(QRectF(0,area.bottom()+2,width(),18),Qt::AlignCenter,"Side · horizontal");
            auto scatter=[&](const auto& l,const auto& r,QColor color,double thickness){
                QPolygonF points;points.reserve(monitor_samples);
                for(unsigned j=0;j<monitor_samples;++j){
                    double m=(double(l[j])+r[j])*.5,side=(double(l[j])-r[j])*.5;
                    points<<center+QPointF(std::clamp(side,-1.,1.)*radius,-std::clamp(m,-1.,1.)*radius);
                }
                p.setPen(QPen(color,thickness,Qt::SolidLine,Qt::RoundCap));p.drawPoints(points);
            };
            scatter(frame_.signal.input,frame_.input_right,c.edge,3.5);
            scatter(frame_.signal.output,frame_.output_right,c.accent,1.5);
        }else{
            QRectF area(44,22,width()-54,height()-43);
            if(area.width()<25||area.height()<25)return;
            const double low=std::max(20.,double(frame_.signal.rate)/monitor_samples),high=frame_.signal.rate/2.;
            auto x=[&](double hz){return area.left()+area.width()*std::log(hz/low)/std::log(high/low);};
            auto y=[&](double db){return area.top()+area.height()*(24-std::clamp(db,-24.,24.))/48;};
            p.drawText(QRectF(4,2,width()-8,18),Qt::AlignLeft,"Observed spectrum difference · dB");
            for(int db:{24,12,0,-12,-24}){
                p.setPen(QPen(grid,db==0?1.5:1));p.drawLine(QPointF(area.left(),y(db)),QPointF(area.right(),y(db)));
                p.setPen(c.text);p.drawText(QRectF(0,y(db)-8,39,16),Qt::AlignRight|Qt::AlignVCenter,QString::number(db));
            }
            for(double hz:{100.,1000.,10000.})if(hz>low&&hz<high){
                p.setPen(QPen(grid,1));p.drawLine(QPointF(x(hz),area.top()),QPointF(x(hz),area.bottom()));
                p.setPen(c.text);p.drawText(QRectF(x(hz)-20,area.bottom()+1,40,16),Qt::AlignCenter,hz>=1000?QString::number(hz/1000)+"k":QString::number(hz));
            }
            QPainterPath path;bool first=true,any=false;
            p.save();p.setClipRect(area.adjusted(-1,-1,1,1));p.setPen(QPen(c.accent,2));
            for(unsigned i=1;i<difference_.db.size();++i){
                double hz=double(i)*frame_.signal.rate/monitor_samples;
                if(hz<low||!difference_.valid[i]){first=true;continue;}
                QPointF pt(x(hz),y(difference_.db[i]));
                if(first){path.moveTo(pt);first=false;}else path.lineTo(pt);
                p.drawPoint(pt);any=true;
            }
            p.drawPath(path);p.restore();
            if(!any){p.setPen(c.text);p.drawText(area,Qt::AlignCenter,"No sufficiently excited bins");}
        }
    }
};
class NodeAnalysisPlot final:public QWidget {
    NodeTelemetry node_{};
    unsigned rate_=0,editRate_=0;
    NodeTelemetry configured_{};
    std::function<void(NodeTelemetry,unsigned,bool)> edit_;
    bool dragging_=false;
    QRectF eqArea()const{return QRectF(42,24,width()-51,height()-65);}
    double high(unsigned rate)const{return std::min(20000.,rate*.45);}
    QPointF point(double hz,double db,unsigned rate)const{
        auto area=eqArea();
        return {area.left()+area.width()*std::log(std::clamp(hz,20.,high(rate))/20)/std::log(high(rate)/20),
            area.top()+area.height()*(12-std::clamp(db,-24.,12.))/36};
    }
    bool handleHit(QPointF pos)const{
        return edit_&&editRate_&&QLineF(pos,point(configured_.frequency,configured_.gain_db[0],editRate_)).length()<=12;
    }
    void moveHandle(QPointF pos,bool finished){
        auto area=eqArea();if(area.width()<24||area.height()<24)return;
        double x=std::clamp((pos.x()-area.left())/area.width(),0.,1.);
        double y=std::clamp((pos.y()-area.top())/area.height(),0.,1.);
        configured_.frequency=float(std::round(20*std::pow(high(editRate_)/20,x)));
        configured_.gain_db[0]=float(std::round((12-y*36)*10)/10);
        update();edit_(configured_,3,finished);
    }
public:
    explicit NodeAnalysisPlot(QWidget* parent):QWidget(parent){setProperty("hyperdspThemePlot",true);setBackgroundRole(QPalette::Base);setForegroundRole(QPalette::Text);setMinimumHeight(170);}
    void setNode(NodeTelemetry node,unsigned rate){node_=node;rate_=rate;update();}
    void clear(){setNode({},0);}
    void setEditor(std::function<void(NodeTelemetry,unsigned,bool)> cb){edit_=std::move(cb);setMouseTracking(true);}
    void setConfigured(NodeTelemetry n,unsigned rate){configured_=n;editRate_=rate;update();}
    bool dragging()const{return dragging_;}
    void cancelDrag(){dragging_=false;unsetCursor();}

protected:
    void mousePressEvent(QMouseEvent* e)override{
        if(e->button()==Qt::LeftButton&&handleHit(e->position())){dragging_=true;setCursor(Qt::ClosedHandCursor);e->accept();return;}
        QWidget::mousePressEvent(e);
    }
    void mouseMoveEvent(QMouseEvent* e)override{
        if(dragging_){moveHandle(e->position(),false);e->accept();return;}
        if(handleHit(e->position()))setCursor(Qt::OpenHandCursor);else unsetCursor();
        QWidget::mouseMoveEvent(e);
    }
    void mouseReleaseEvent(QMouseEvent* e)override{
        if(dragging_&&e->button()==Qt::LeftButton){dragging_=false;moveHandle(e->position(),true);setCursor(Qt::OpenHandCursor);e->accept();return;}
        QWidget::mouseReleaseEvent(e);
    }
    void wheelEvent(QWheelEvent* e)override{
        if(handleHit(e->position())&&e->angleDelta().y()){
            configured_.q=float(std::round(std::clamp(configured_.q*std::pow(1.15,e->angleDelta().y()/120.),.25,12.)*100)/100);
            update();edit_(configured_,4,true);e->accept();return;
        }
        QWidget::wheelEvent(e);
    }
    void paintEvent(QPaintEvent*)override{
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);GraphColors c(effectivePalette(this));
        p.fillRect(rect(),c.base);p.setPen(c.text);
        if(node_.kind==TelemetryKind::None&&!editRate_){p.drawText(rect(),Qt::AlignCenter,"No supported node telemetry");return;}
        QColor grid=blend(c.base,c.text,.18);
        if(node_.kind==TelemetryKind::DynamicEq||editRate_){
            QRectF area=eqArea();
            if(area.width()<24||area.height()<24)return;
            p.drawText(QRectF(4,1,width()-8,20),Qt::AlignLeft,editRate_?"Limit (dashed) / live (solid) · dB":"Frozen wet EQ response · dB");
            const unsigned rate=editRate_?editRate_:rate_;
            const double high=this->high(rate);
            auto x=[&](double f){return area.left()+area.width()*std::log(f/20)/std::log(high/20);};
            auto y=[&](double db){return area.top()+area.height()*(12-std::clamp(db,-24.,12.))/36;};
            for(int db:{12,0,-12,-24}){
                p.setPen(QPen(grid,db==0?1.5:1));p.drawLine(QPointF(area.left(),y(db)),QPointF(area.right(),y(db)));
                p.setPen(c.text);p.drawText(QRectF(0,y(db)-8,37,16),Qt::AlignRight|Qt::AlignVCenter,QString::number(db));
            }
            for(double hz:{100.,1000.,10000.})if(hz<high){
                p.setPen(grid);p.drawLine(QPointF(x(hz),area.top()),QPointF(x(hz),area.bottom()));
                p.setPen(c.text);p.drawText(QRectF(x(hz)-18,area.bottom()+1,36,16),Qt::AlignCenter,hz>=1000?QString::number(hz/1000)+"k":QString::number(hz));
            }
            auto curve=[&](const NodeTelemetry& n,QColor color,Qt::PenStyle style){
                QPainterPath path;
                for(int i=0;i<=200;++i){
                    double hz=20*std::pow(high/20,i/200.);
                    QPointF pt(x(hz),y(dynamic_eq_frozen_db(n,rate,hz)));
                    if(i==0)path.moveTo(pt);else path.lineTo(pt);
                }
                p.setPen(QPen(color,2,style));p.drawPath(path);
            };
            if(node_.kind==TelemetryKind::DynamicEq&&rate_==rate){
                curve(node_,c.accent,Qt::SolidLine);
                if(node_.frequency>=20&&node_.frequency<=high)p.drawEllipse(QPointF(x(node_.frequency),y(node_.gain_db[0])),3,3);
            }
            if(editRate_){
                curve(configured_,c.edge,Qt::DashLine);
                auto handle=point(configured_.frequency,configured_.gain_db[0],rate);
                p.setPen(QPen(c.edge,2));p.setBrush(c.base);p.drawEllipse(handle,6,6);p.setBrush(Qt::NoBrush);
            }
            const auto& shown=editRate_?configured_:node_;
            p.setPen(c.text);p.drawText(QRectF(4,height()-23,width()-8,20),Qt::AlignCenter,
                QString("%1 Hz · Q %2").arg(shown.frequency,0,'f',0).arg(shown.q,0,'f',2));
            return;
        }
        bool contour=node_.kind==TelemetryKind::Transient||node_.kind==TelemetryKind::BandTransient;
        unsigned count=node_.kind==TelemetryKind::Multiband||node_.kind==TelemetryKind::BandTransient?3:1;
        const double w=width()-16.,rowHeight=(height()-8.)/count;
        const double labelHeight=std::max(18,fontMetrics().height()+2);
        if(w<60||rowHeight<labelHeight+8)return;
        const double h=std::min({14.,std::max(8.,fontMetrics().height()*.75),(rowHeight-labelHeight-6)/2});
        for(unsigned b=0;b<count;++b){
            double top=4+b*rowHeight;
            if(contour){
                double contrast=std::clamp(double(node_.peak[b]),-1.,1.),gain=node_.gain_db[b];
                QString name=count==1?"Broadband":QStringList{"Low","Mid","High"}[b];
                p.setPen(c.text);p.drawText(QRectF(8,top,w,labelHeight),Qt::AlignLeft,name);
                p.drawText(QRectF(8,top,w,labelHeight),Qt::AlignRight,QString("%1 %2%  |  %3 dB")
                    .arg(contrast>.005?"Attack":contrast<-.005?"Decay":"Neutral").arg(std::abs(contrast)*100,0,'f',0).arg(gain,0,'f',1));
                auto meter=[&](double y,double value){
                    QRectF track(8,y,w,h);p.setPen(Qt::NoPen);p.setBrush(grid);pill(p,track);
                    double amount=w*.5*std::clamp(value,-1.,1.);
                    p.setBrush(value<0?c.edge:c.accent);
                    pill(p,QRectF(track.center().x()+std::min(0.,amount),y,std::abs(amount),h));
                    p.setPen(c.text);p.drawLine(QPointF(track.center().x(),y),QPointF(track.center().x(),y+h));
                };
                meter(top+labelHeight+2,contrast);meter(top+labelHeight+4+h,gain/12);
                continue;
            }
            double peak=20*std::log10(std::max(node_.peak[b],1e-6f)),gain=node_.gain_db[b];
            QString name=count==1?"Broadband":QStringList{"Low","Mid","High"}[b];
            p.setPen(c.text);p.drawText(QRectF(8,top,w,labelHeight),Qt::AlignLeft,name);
            p.drawText(QRectF(8,top,w,labelHeight),Qt::AlignRight,QString("%1 dBFS  |  %2 dB").arg(peak,0,'f',1).arg(gain,0,'f',1));
            QRectF track(8,top+labelHeight+2,w,h);
            p.setPen(Qt::NoPen);p.setBrush(grid);pill(p,track);
            p.setBrush(c.edge);auto level=track;level.setWidth(w*std::clamp((peak+60)/60,0.,1.));pill(p,level);
            track.translate(0,h+2);p.setBrush(grid);pill(p,track);
            p.setBrush(c.accent);auto reduction=track;reduction.setWidth(w*std::clamp(-gain/30,0.,1.));reduction.moveRight(track.right());pill(p,reduction);
        }
    }
};
class CrossoverEditor final:public QWidget {
    std::array<double,2> frequencies_{250,2500};
    unsigned rate_=48000,band_=0;
    int dragging_=-1;
    std::function<void(unsigned,double)> commit_;
    std::function<void(unsigned)> select_;
    double maximum()const{return std::min(20000.,rate_*.45);}
    double x(double hz)const{return 12+(width()-24)*std::log(hz/20)/std::log(maximum()/20);}
    double frequency(double px,unsigned index)const{
        double t=std::clamp((px-12)/std::max(1,width()-24),0.,1.);
        auto& p=multiband_crossovers[index];
        return std::round(std::clamp(20*std::pow(maximum()/20,t),p.min,std::min(p.max,maximum())));
    }
    int hit(QPointF p)const{
        if(p.y()<10||p.y()>height()-18)return -1;
        for(int i=0;i<2;++i)if(std::abs(p.x()-x(frequencies_[i]))<=9)return i;
        return -1;
    }
public:
    CrossoverEditor(std::function<void(unsigned,double)> commit,std::function<void(unsigned)> select,QWidget* parent)
        :QWidget(parent),commit_(std::move(commit)),select_(std::move(select)){
        setObjectName("bandCrossover");setProperty("hyperdspThemePlot",true);setBackgroundRole(QPalette::Base);setForegroundRole(QPalette::Text);setFixedHeight(76);setMouseTracking(true);
    }
    void setConfig(double low,double high,unsigned rate){
        if(dragging_>=0)return;
        frequencies_={low,high};rate_=rate;update();
    }
    void setBand(unsigned band){band_=band;update();}
    void cancelDrag(){dragging_=-1;unsetCursor();}
protected:
    void mousePressEvent(QMouseEvent* e)override{
        if(e->button()==Qt::LeftButton){
            dragging_=hit(e->position());
            if(dragging_>=0){setCursor(Qt::SizeHorCursor);e->accept();return;}
            auto px=e->position().x();
            if(px>=12&&px<=width()-12){select_(px<x(frequencies_[0])?0:px<x(frequencies_[1])?1:2);e->accept();return;}
        }
        QWidget::mousePressEvent(e);
    }
    void mouseMoveEvent(QMouseEvent* e)override{
        if(dragging_>=0){frequencies_[dragging_]=frequency(e->position().x(),dragging_);update();e->accept();return;}
        if(hit(e->position())>=0)setCursor(Qt::SizeHorCursor);else unsetCursor();
        QWidget::mouseMoveEvent(e);
    }
    void mouseReleaseEvent(QMouseEvent* e)override{
        if(dragging_>=0&&e->button()==Qt::LeftButton){
            unsigned index=dragging_;dragging_=-1;frequencies_[index]=frequency(e->position().x(),index);
            commit_(index,frequencies_[index]);update();e->accept();return;
        }
        QWidget::mouseReleaseEvent(e);
    }
    void paintEvent(QPaintEvent*)override{
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);GraphColors c(effectivePalette(this));p.fillRect(rect(),c.base);
        std::array<double,4> boundaries{12,x(frequencies_[0]),x(frequencies_[1]),double(width()-12)};
        QRectF area(12,23,width()-24,height()-31);
        if(area.width()<40)return;
        for(unsigned i=0;i<3;++i){
            QRectF region(boundaries[i],area.top(),boundaries[i+1]-boundaries[i],area.height());
            const auto fill=blend(c.base,c.accent,i==band_?.20:.06);p.fillRect(region,fill);
            p.setPen(readable(c.text,fill,c.text,4.5));p.drawText(region.adjusted(2,0,-2,0),Qt::AlignCenter,QStringList{"Low","Mid","High"}[i]);
        }
        p.setPen(c.text);p.drawText(QRectF(4,1,width()-8,20),Qt::AlignCenter,
            QString("%1 Hz  ·  %2 Hz").arg(frequencies_[0],0,'f',0).arg(frequencies_[1],0,'f',0));
        p.setPen(QPen(blend(c.base,c.text,.23),1));p.drawRect(area);
        for(unsigned i=0;i<2;++i){
            auto px=boundaries[i+1];p.setPen(QPen(c.edge,2));p.drawLine(QPointF(px,area.top()),QPointF(px,area.bottom()));
            p.setBrush(c.base);p.drawEllipse(QPointF(px,32),4,7);p.setBrush(Qt::NoBrush);
        }
    }
};
class BandEditorBase:public QWidget {
public:
    using QWidget::QWidget;
    virtual void read(obs_source_t*)=0;
    virtual void cancel()=0;
};
template<class Settings> class BandEditor final:public BandEditorBase {
    static constexpr bool transient=std::is_same_v<Settings,BandTransientSettings>;
    static constexpr unsigned stride=transient?2:3;
    static constexpr auto& crossovers(){if constexpr(transient)return band_transient_crossovers;else return multiband_crossovers;}
    static constexpr auto& parameters(){if constexpr(transient)return band_transient_parameters;else return multiband_parameters;}
    CrossoverEditor* crossover_;
    QComboBox* band_;
    std::array<QDoubleSpinBox*,2> bounds_{};
    std::array<QDoubleSpinBox*,stride> controls_{};
    Settings config_{};
    unsigned rate_=48000,selectedBand_=0;
    std::function<void(const char*,double)> change_;
    std::function<void()> refresh_;
    static void syncSpin(QDoubleSpinBox* spin,double value){
        auto* line=spin->findChild<QLineEdit*>();
        if(spin->hasFocus()&&line&&line->isModified())return;
        QSignalBlocker block(spin);spin->setValue(value);
    }
    void sync(){
        {QSignalBlocker block(bounds_[1]);bounds_[1]->setMaximum(std::min(8000.,rate_*.45));}
        for(unsigned i=0;i<2;++i)syncSpin(bounds_[i],crossovers()[i].get(config_));
        unsigned b=selectedBand_;
        for(unsigned i=0;i<stride;++i)syncSpin(controls_[i],parameters()[b*stride+i].get(config_));
        crossover_->setConfig(config_.low_hz,config_.high_hz,rate_);crossover_->setBand(b);
    }
    void change(const FloatParameter<Settings>& p,double value){
        p.get(config_)=float(value);change_(p.key,value);sync();
    }
public:
    BandEditor(std::function<void(const char*,double)> change,std::function<void()> refresh,QWidget* parent)
        :BandEditorBase(parent),change_(std::move(change)),refresh_(std::move(refresh)){
        auto* layout=new QVBoxLayout(this);layout->setContentsMargins(0,0,0,0);layout->setSpacing(4);
        layout->setSizeConstraint(QLayout::SetMinimumSize);setSizePolicy(QSizePolicy::Preferred,QSizePolicy::Minimum);
        band_=new QComboBox;band_->setObjectName("bandSelect");band_->addItems({"Low band","Mid band","High band"});
        crossover_=new CrossoverEditor([this](unsigned i,double hz){this->change(crossovers()[i],hz);refresh_();},
            [this](unsigned b){band_->setCurrentIndex(b);},this);
        layout->addWidget(crossover_);
        auto* edges=new QHBoxLayout;auto* values=new QHBoxLayout;
        auto control=[&](QHBoxLayout* row,const char* label,const char* id,const auto& p,int decimals){
            auto* column=new QVBoxLayout;column->setSpacing(2);
            auto* caption=new QLabel(label);auto* spin=new QDoubleSpinBox;
            caption->setMinimumHeight(caption->sizeHint().height());
            spin->setObjectName(id);spin->setRange(p.min,p.max);spin->setDecimals(decimals);spin->setSingleStep(p.step);spin->setSuffix(p.unit);spin->setKeyboardTracking(false);
            spin->setMinimumHeight(spin->sizeHint().height());
            caption->setBuddy(spin);column->addWidget(caption);column->addWidget(spin);
            auto* cell=new QWidget(this);cell->setLayout(column);column->setContentsMargins(0,0,0,0);
            cell->setMinimumHeight(column->minimumSize().height());row->addWidget(cell,1);
            connect(spin,&QDoubleSpinBox::editingFinished,this,[this,spin]{
                if(auto* line=spin->findChild<QLineEdit*>())line->setModified(false);
                refresh_();sync();
            });
            return spin;
        };
        bounds_[0]=control(edges,"Low crossover","bandLowHz",crossovers()[0],0);
        bounds_[1]=control(edges,"High crossover","bandHighHz",crossovers()[1],0);
        layout->addLayout(edges);layout->addWidget(band_);
        if constexpr(transient){
            controls_[0]=control(values,"Attack","bandAttack",parameters()[0],1);
            controls_[1]=control(values,"Sustain","bandSustain",parameters()[1],1);
        }else{
            controls_[0]=control(values,"Threshold","bandThreshold",parameters()[0],1);
            controls_[1]=control(values,"Ratio","bandRatio",parameters()[1],1);
            controls_[2]=control(values,"Makeup","bandMakeup",parameters()[2],1);
        }
        layout->addLayout(values);
        auto* hint=new QLabel("Drag to preview · release to apply");hint->setToolTip("Applying a new crossover resets its DSP state.");layout->addWidget(hint);
        for(unsigned i=0;i<2;++i)connect(bounds_[i],&QDoubleSpinBox::valueChanged,this,[this,i](double value){
            this->change(crossovers()[i],value);
        });
        for(unsigned i=0;i<stride;++i)connect(controls_[i],&QDoubleSpinBox::valueChanged,this,[this,i](double value){
            this->change(parameters()[selectedBand_*stride+i],value);
        });
        connect(band_,&QComboBox::currentIndexChanged,this,[this](int index){
            if(index<0||index>2)return;
            // Commit unfinished text against the OLD band, never the new one.
            for(QDoubleSpinBox* spin:controls_){
                spin->interpretText();
                if(auto* line=spin->findChild<QLineEdit*>())line->setModified(false);
            }
            refresh_();selectedBand_=unsigned(index);sync();
        });
        sync();
    }
    void read(obs_source_t* source)override{
        obs_audio_info ai{};if(obs_get_audio_info(&ai)&&ai.samples_per_sec>=8000&&ai.samples_per_sec<=192000)rate_=ai.samples_per_sec;
        auto* settings=obs_source_get_settings(source);
        if constexpr(transient){
            bool active=obs_data_get_int(settings,"mode")==2;
            if(!active){
                if(!isHidden()){
                    cancel();
                    for(QDoubleSpinBox* spin:controls_)if(auto* line=spin->findChild<QLineEdit*>())line->setModified(false);
                    hide();
                }
                obs_data_release(settings);return;
            }
            if(isHidden())show();
        }
        for(auto& p:crossovers())p.get(config_)=float(MixSettings::bounded(obs_data_get_double(settings,p.key),p.min,std::min(p.max,rate_*.45),p.get(Settings{})));
        for(auto& p:parameters())if(p.array)p.get(config_)=float(MixSettings::bounded(obs_data_get_double(settings,p.key),p.min,p.max,p.get(Settings{})));
        obs_data_release(settings);sync();
    }
    void cancel()override{crossover_->cancelDrag();}
};
// The broadband gain row and shared timing row use the same parameter
// descriptors as native OBS properties. Never write an inactive mode's gains.
class TransientControls final:public QWidget {
    QWidget *gains_,*timing_;
    std::array<QDoubleSpinBox*,4> spins_{};
    std::function<void(const char*,double)> change_;
    std::function<void()> refresh_;
    void setRowVisible(QWidget* row,bool visible){
        if(row->isHidden()==!visible)return;
        if(!visible){
            for(auto* spin:row->findChildren<QDoubleSpinBox*>()){
                if(auto* line=spin->findChild<QLineEdit*>())line->setModified(false);
            }
        }
        row->setVisible(visible);
    }
public:
    TransientControls(std::function<void(const char*,double)> change,std::function<void()> refresh,QWidget* parent)
        :QWidget(parent),change_(std::move(change)),refresh_(std::move(refresh)){
        auto* layout=new QVBoxLayout(this);layout->setContentsMargins(0,0,0,0);layout->setSpacing(4);
        layout->setSizeConstraint(QLayout::SetMinimumSize);setSizePolicy(QSizePolicy::Preferred,QSizePolicy::Minimum);
        auto row=[&](unsigned start){
            auto* widget=new QWidget(this);auto* horizontal=new QHBoxLayout(widget);horizontal->setContentsMargins(0,0,0,0);horizontal->setSpacing(6);
            const char* labels[]={"Attack gain","Sustain gain","Attack contour","Sustain contour"};
            const char* ids[]={"transientAttack","transientSustain","transientAttackTime","transientSustainTime"};
            for(unsigned i=start;i<start+2;++i){
                auto& p=transient_parameters[i];
                auto* cell=new QWidget(widget);auto* column=new QVBoxLayout(cell);column->setContentsMargins(0,0,0,0);column->setSpacing(2);
                auto* label=new QLabel(labels[i]);label->setMinimumHeight(label->sizeHint().height());
                auto* spin=new QDoubleSpinBox;spins_[i]=spin;spin->setObjectName(ids[i]);spin->setRange(p.min,p.max);
                spin->setDecimals(i<2?1:0);spin->setSingleStep(p.step);spin->setSuffix(p.unit);spin->setKeyboardTracking(false);spin->setMinimumHeight(spin->sizeHint().height());
                label->setBuddy(spin);column->addWidget(label);column->addWidget(spin);cell->setMinimumHeight(column->minimumSize().height());horizontal->addWidget(cell,1);
                connect(spin,&QDoubleSpinBox::valueChanged,this,[this,i](double value){change_(transient_parameters[i].key,value);});
                connect(spin,&QDoubleSpinBox::editingFinished,this,[this,spin]{
                    if(auto* line=spin->findChild<QLineEdit*>())line->setModified(false);
                    refresh_();
                });
            }
            layout->addWidget(widget);return widget;
        };
        gains_=row(0);timing_=row(2);
    }
    void read(obs_source_t* source){
        auto* settings=obs_source_get_settings(source);
        auto mode=obs_data_get_int(settings,"mode");
        setRowVisible(gains_,mode==1);setRowVisible(timing_,mode==1||mode==2);
        for(unsigned i=0;i<spins_.size();++i){
            auto* spin=spins_[i];auto* line=spin->findChild<QLineEdit*>();
            if(spin->hasFocus()&&line&&line->isModified())continue;
            auto& p=transient_parameters[i];QSignalBlocker blocker(spin);
            spin->setValue(MixSettings::bounded(obs_data_get_double(settings,p.key),p.min,p.max,p.get(TransientSettings{})));
        }
        obs_data_release(settings);setVisible(mode==1||mode==2);
    }
};
class FilterAnalysisDialog final:public QDialog {
    obs_weak_source_t* weak_;
    NodeAnalysisPlot* plot_;
    QLabel* status_;
    QLabel* detail_;
    QTimer timer_,editTimer_;
    QDoubleSpinBox *frequency_=nullptr,*range_=nullptr,*q_=nullptr;
    BandEditorBase* bands_=nullptr;
    TransientControls* transientControls_=nullptr;
    unsigned pending_=0,configRate_=48000;
    bool refreshPending_=false;
    NodeTelemetry config_{};
    void syncControls(){
        if(!frequency_)return;
        QSignalBlocker f(frequency_),r(range_),q(q_);
        auto typing=[](QDoubleSpinBox* spin){
            auto* line=spin->findChild<QLineEdit*>();
            return spin->hasFocus()&&line&&line->isModified();
        };
        if(!typing(frequency_)){
            frequency_->setMaximum(std::floor(std::min(20000.,configRate_*.45)));
            frequency_->setValue(config_.frequency);
        }
        if(!typing(range_))range_->setValue(config_.gain_db[0]);
        if(!typing(q_))q_->setValue(config_.q);
        plot_->setConfigured(config_,configRate_);
    }
    void readConfig(obs_source_t* source){
        if(!frequency_||pending_||plot_->dragging())return;
        auto* settings=obs_source_get_settings(source);
        obs_audio_info ai{};if(obs_get_audio_info(&ai)&&ai.samples_per_sec>=8000&&ai.samples_per_sec<=192000)configRate_=ai.samples_per_sec;
        config_.kind=TelemetryKind::DynamicEq;
        config_.frequency=float(MixSettings::bounded(obs_data_get_double(settings,"frequency"),20,std::min(20000.,configRate_*.45),1000));
        config_.gain_db[0]=float(MixSettings::bounded(obs_data_get_double(settings,"range_db"),-24,12,-6));
        config_.q=float(MixSettings::bounded(obs_data_get_double(settings,"q"),.25,12,2));
        obs_data_release(settings);syncControls();
    }
    void flush(bool refresh){
        editTimer_.stop();
        auto* source=obs_weak_source_get_source(weak_);
        if(!source){pending_=0;return;}
        if(pending_){
            auto* changes=obs_data_create();
            auto* current=obs_source_get_settings(source);
            bool changed=false;
            auto field=[&](unsigned bit,const char* key,double value){
                if((pending_&bit)&&std::abs(obs_data_get_double(current,key)-value)>1e-5){
                    obs_data_set_double(changes,key,value);changed=true;
                }
            };
            field(1,"frequency",config_.frequency);field(2,"range_db",config_.gain_db[0]);field(4,"q",config_.q);
            obs_data_release(current);pending_=0;
            if(changed){obs_source_update(source,changes);refreshPending_=true;}
            obs_data_release(changes);
        }
        if(refresh&&refreshPending_){refreshPending_=false;obs_source_update_properties(source);}
        obs_source_release(source);
    }
    void queueEdit(NodeTelemetry n,unsigned fields,bool finished){
        if(fields&1)config_.frequency=n.frequency;
        if(fields&2)config_.gain_db[0]=n.gain_db[0];
        if(fields&4)config_.q=n.q;
        pending_|=fields;syncControls();
        if(finished)flush(true);else if(!editTimer_.isActive())editTimer_.start(33);
    }

    void clear(){plot_->clear();status_->setText("Waiting for active filter audio");detail_->clear();}
    void poll(){
        auto* source=obs_weak_source_get_source(weak_);
        if(!source){close();return;}
        FilterTelemetryFrame frame{};
        calldata_t d;calldata_init(&d);calldata_set_ptr(&d,"frame",&frame);
        bool ready=proc_handler_call(obs_source_get_proc_handler(source),"hyperdsp_filter_telemetry_v1",&d)&&calldata_bool(&d,"available");
        calldata_free(&d);
        setWindowTitle(QString("HyperDSP · %1").arg(QString::fromUtf8(obs_source_get_name(source))));
        readConfig(source);if(bands_)bands_->read(source);if(transientControls_)transientControls_->read(source);obs_source_release(source);
        if(!ready||frame.rate<8000||frame.rate>192000||frame.node.kind==TelemetryKind::None){clear();return;}
        const auto& n=frame.node;plot_->setNode(n,frame.rate);
        status_->setText(QString("Live · %1 kHz").arg(frame.rate/1000.,0,'g',4));
        if(n.kind==TelemetryKind::DynamicEq)detail_->setText(QString("Dynamic gain %1 dB · detector %2 dBFS · frozen wet response, excludes mix/trim")
            .arg(n.gain_db[0],0,'f',1).arg(20*std::log10(std::max(n.peak[0],1e-6f)),0,'f',1));
        else if(n.kind==TelemetryKind::Transient||n.kind==TelemetryKind::BandTransient)detail_->setText("Upper: decay ← contour → attack\nLower: cut ← wet gain → boost");
        else if(n.kind==TelemetryKind::Multiband)detail_->setText(QString("Crossovers %1 / %2 Hz\nDetector / reduction · before makeup and mix")
            .arg(n.low_hz,0,'f',0).arg(n.high_hz,0,'f',0));
        else detail_->setText(QString("Smoothed gain %1 dB · detector (upper) / gain reduction (lower), before makeup and mix").arg(n.gain_db[0],0,'f',1));
    }
public:
    FilterAnalysisDialog(obs_source_t* source,QWidget* parent):QDialog(parent),weak_(obs_source_get_weak_source(source)){
        setObjectName("hyperdspFilterAnalysis");setAttribute(Qt::WA_DeleteOnClose);setModal(false);
        auto* layout=new QVBoxLayout(this);layout->setContentsMargins(8,8,8,8);layout->setSpacing(5);layout->setSizeConstraint(QLayout::SetMinimumSize);
        status_=new QLabel;status_->setObjectName("filterAnalysisStatus");status_->setTextFormat(Qt::PlainText);layout->addWidget(status_);
        plot_=new NodeAnalysisPlot(this);plot_->setObjectName("filterAnalysisPlot");layout->addWidget(plot_,1);
        if(std::string_view(obs_source_get_id(source))=="hyperdsp_dynamic_eq_filter"){
            auto* row=new QHBoxLayout;row->setSpacing(6);
            auto control=[&](const char* label,const char* id,double lo,double hi,double step,int decimals,const char* suffix){
                auto* column=new QVBoxLayout;column->setSpacing(2);
                auto* caption=new QLabel(label);auto* spin=new QDoubleSpinBox;
                spin->setObjectName(id);spin->setRange(lo,hi);spin->setDecimals(decimals);spin->setSingleStep(step);spin->setSuffix(suffix);spin->setKeyboardTracking(false);
                caption->setBuddy(spin);column->addWidget(caption);column->addWidget(spin);row->addLayout(column,1);return spin;
            };
            frequency_=control("Frequency","eqFrequency",20,20000,1,0," Hz");
            range_=control("Gain limit","eqRange",-24,12,.1,1," dB");
            q_=control("Bandwidth Q","eqQ",.25,12,.05,2,"");
            layout->addLayout(row);
            auto* hint=new QLabel("Drag the hollow handle · scroll over it to change Q");hint->setWordWrap(true);layout->addWidget(hint);
            plot_->setMinimumHeight(190);
            plot_->setEditor([this](NodeTelemetry n,unsigned fields,bool finished){queueEdit(n,fields,finished);});
            editTimer_.setSingleShot(true);connect(&editTimer_,&QTimer::timeout,this,[this]{flush(false);});
            readConfig(source);
            connect(frequency_,&QDoubleSpinBox::valueChanged,this,[this](double v){auto n=config_;n.frequency=float(std::min(v,configRate_*.45));queueEdit(n,1,false);});
            connect(range_,&QDoubleSpinBox::valueChanged,this,[this](double v){auto n=config_;n.gain_db[0]=float(v);queueEdit(n,2,false);});
            connect(q_,&QDoubleSpinBox::valueChanged,this,[this](double v){auto n=config_;n.q=float(v);queueEdit(n,4,false);});
            for(auto* spin:{frequency_,range_,q_})connect(spin,&QDoubleSpinBox::editingFinished,this,[this,spin]{
                if(auto* line=spin->findChild<QLineEdit*>())line->setModified(false);
                flush(true);syncControls();
            });
        }
        auto filterId=std::string_view(obs_source_get_id(source));
        if(filterId=="hyperdsp_multiband_filter"||filterId=="hyperdsp_transient_filter"){
            bool transient=filterId=="hyperdsp_transient_filter";
            auto change=[this,transient](const char* key,double value){
                auto* source=obs_weak_source_get_source(weak_);if(!source)return;
                auto* settings=obs_source_get_settings(source);
                if((!transient||obs_data_get_int(settings,"mode")==2)&&std::abs(obs_data_get_double(settings,key)-value)>1e-5){
                    auto* patch=obs_data_create();obs_data_set_double(patch,key,value);
                    obs_source_update(source,patch);obs_data_release(patch);refreshPending_=true;
                }
                obs_data_release(settings);obs_source_release(source);
            };
            auto refresh=[this]{flush(true);};
            if(transient)bands_=new BandEditor<BandTransientSettings>(change,refresh,this);
            else bands_=new BandEditor<MultibandSettings>(change,refresh,this);
            layout->addWidget(bands_);bands_->read(source);
            if(transient){
                auto changeContour=[this](const char* key,double value){
                    auto* source=obs_weak_source_get_source(weak_);if(!source)return;
                    auto* settings=obs_source_get_settings(source);
                    const auto mode=obs_data_get_int(settings,"mode");
                    const bool shared=std::string_view(key)=="attack_ms"||std::string_view(key)=="sustain_ms";
                    if((mode==1||(mode==2&&shared))&&std::abs(obs_data_get_double(settings,key)-value)>1e-5){
                        auto* patch=obs_data_create();obs_data_set_double(patch,key,value);
                        obs_source_update(source,patch);obs_data_release(patch);refreshPending_=true;
                    }
                    obs_data_release(settings);obs_source_release(source);
                };
                transientControls_=new TransientControls(changeContour,refresh,this);
                layout->addWidget(transientControls_);transientControls_->read(source);
            }
        }
        detail_=new QLabel;detail_->setObjectName("filterAnalysisDetail");detail_->setTextFormat(Qt::PlainText);detail_->setWordWrap(!bands_);layout->addWidget(detail_);
        auto* closeButton=new QPushButton("Close",this);closeButton->setAutoDefault(false);closeButton->setDefault(false);connect(closeButton,&QPushButton::clicked,this,&QDialog::close);layout->addWidget(closeButton);
        clear();resize(480,transientControls_?580:bands_?530:frequency_?390:320);
        timer_.setInterval(50);connect(&timer_,&QTimer::timeout,this,[this]{poll();});
    }
    ~FilterAnalysisDialog()override{timer_.stop();editTimer_.stop();obs_weak_source_release(weak_);}
    bool matches(obs_source_t* source)const{return obs_weak_source_references_source(weak_,source);}
protected:
    void showEvent(QShowEvent* event)override{QDialog::showEvent(event);timer_.start();poll();}
    void hideEvent(QHideEvent* event)override{timer_.stop();if(pending_||refreshPending_)flush(true);plot_->cancelDrag();if(bands_)bands_->cancel();clear();QDialog::hideEvent(event);}
};
std::vector<QPointer<FilterAnalysisDialog>> filterDialogs;
class MonitorPanel final:public QWidget {
    MonitorPlot* plot_;
    LiveAnalysisPlot* analysis_;
    QStackedWidget* stack_;
    QComboBox* view_;
    QComboBox* node_;
    NodeAnalysisPlot* nodePlot_;
    QLabel* detail_;
    GraphMonitorFrameV3 frame_{};
    bool valid_=false;
    QLabel *status_,*controls_;
    QTimer timer_;
    std::function<bool(GraphMonitorFrameV3&)> read_;
public:
    MonitorPanel(std::function<bool(GraphMonitorFrameV3&)> read,QWidget* parent=nullptr):QWidget(parent),read_(std::move(read)){
        setObjectName("graphMonitor");setProperty("hasFrame",false);
        auto* layout=new QVBoxLayout(this);layout->setContentsMargins(3,3,3,3);layout->setSpacing(3);
        status_=new QLabel("Waiting for applied graph audio");status_->setObjectName("monitorStatus");status_->setTextFormat(Qt::PlainText);status_->setWordWrap(true);
        layout->addWidget(status_);
        view_=new QComboBox;view_->setObjectName("monitorView");view_->addItems({"Waveform / spectrum","Stereo vectorscope","Spectrum difference","Node activity"});layout->addWidget(view_);
        node_=new QComboBox;node_->setObjectName("monitorNode");node_->hide();layout->addWidget(node_);
        stack_=new QStackedWidget;plot_=new MonitorPlot(this);analysis_=new LiveAnalysisPlot(this);
        stack_->addWidget(plot_);stack_->addWidget(analysis_);nodePlot_=new NodeAnalysisPlot(this);stack_->addWidget(nodePlot_);layout->addWidget(stack_,1);
        detail_=new QLabel;detail_->setObjectName("monitorDetail");detail_->setWordWrap(true);detail_->setTextFormat(Qt::PlainText);layout->addWidget(detail_);
        auto* legend=new QLabel("Input — dashed   Output — solid · applied graph, not draft");legend->setWordWrap(true);layout->addWidget(legend);
        connect(view_,&QComboBox::currentIndexChanged,this,[this,legend](int i){
            stack_->setCurrentIndex(i==0?0:i==3?2:1);node_->setVisible(i==3);analysis_->setView(i);updateDetail();
            legend->setText(i==0?"Input — dashed   Output — solid · applied graph, not draft":
                i==1?"Input — larger dots   Output — smaller dots · applied graph":
                i==2?"Positive = greater output magnitude · negative = less · applied graph":
                "Engine detector / contour and gain · before mix");
        });
        connect(node_,&QComboBox::currentIndexChanged,this,[this]{updateDetail();});
        controls_=new QLabel;controls_->setTextFormat(Qt::PlainText);controls_->setWordWrap(true);layout->addWidget(controls_);
        timer_.setInterval(50);connect(&timer_,&QTimer::timeout,this,[this]{poll();});
    }
    void refreshNodes(){
        QSignalBlocker block(node_);
        int selected=node_->currentData().toInt();QStringList labels;QList<int> ids;
        for(unsigned i=0;i<frame_.node_count;++i){
            const auto& n=frame_.nodes[i];QString name;
            if(n.kind==TelemetryKind::DynamicEq)name="Dynamic EQ";
            else if(n.kind==TelemetryKind::Multiband)name="Multiband compressor";
            else if(n.kind==TelemetryKind::Transient)name="Transient shaper";
            else if(n.kind==TelemetryKind::BandTransient)name="Three-band transient";
            else if(n.kind==TelemetryKind::Dynamics)name=QStringList{"Dynamics","Compressor","Expander","Gate","Limiter"}.value(n.mode,"Dynamics");
            else if(n.process_us>0.f)name=QString("Node %1").arg(i+1);
            else continue;
            QString label=QString("%1 · %2").arg(i+1).arg(name);
            if(n.process_us>0.f)label+=QString(" · %1 µs").arg(n.process_us,0,'f',1);
            labels<<label;ids<<int(i);
        }
        bool same=node_->count()==labels.size();
        for(int i=0;same&&i<labels.size();++i)same=node_->itemText(i)==labels[i]&&node_->itemData(i).toInt()==ids[i];
        if(same)return;
        node_->clear();for(int i=0;i<labels.size();++i)node_->addItem(labels[i],ids[i]);
        auto index=node_->findData(selected);node_->setCurrentIndex(index>=0?index:0);
    }
    void updateDetail(){
        if(!valid_||view_->currentIndex()==0){detail_->clear();return;}
        if(view_->currentIndex()==3){
            if(node_->currentIndex()<0){nodePlot_->clear();detail_->setText("No supported telemetry nodes in applied graph.");return;}
            const auto idx=node_->currentData().toUInt();
            const auto& n=frame_.nodes[idx];
            if(n.kind==TelemetryKind::None){
                nodePlot_->clear();
                detail_->setText(QString("Node %1 · CPU %2 µs").arg(idx+1).arg(n.process_us,0,'f',1));
                return;
            }
            nodePlot_->setNode(n,frame_.audio.signal.rate);
            if(n.kind==TelemetryKind::DynamicEq)detail_->setText(QString("Dynamic gain %1 dB · detector %2 dBFS · frozen wet response, excludes mix/trim").arg(n.gain_db[0],0,'f',1).arg(20*std::log10(std::max(n.peak[0],1e-6f)),0,'f',1));
            else if(n.kind==TelemetryKind::Transient||n.kind==TelemetryKind::BandTransient)detail_->setText("Upper: decay ← contour → attack · lower: cut ← wet gain → boost");
            else if(n.kind==TelemetryKind::Multiband)detail_->setText(QString("Crossovers %1 / %2 Hz · detector peaks and gain reduction").arg(n.low_hz,0,'f',0).arg(n.high_hz,0,'f',0));
            else detail_->setText(QString("Smoothed gain %1 dB · detector peak and gain reduction").arg(n.gain_db[0],0,'f',1));
            if(n.process_us>0.f)detail_->setText(detail_->text()+QString(" · CPU %1 µs").arg(n.process_us,0,'f',1));
            return;
        }
        if(view_->currentIndex()==2){detail_->setText("Observed channel 1 output minus input spectrum; masked quiet bins, not a transfer function.");return;}
        if(!frame_.audio.stereo){detail_->setText("Stereo analysis requires two channels.");return;}
        auto metrics=window_stereo(frame_.audio.signal.output,frame_.audio.output_right);
        if(!metrics.valid){detail_->setText("Output silent · input and output vectors shown");return;}
        detail_->setText(QString("Output · correlation %1 · mono fold %2 dB · side %3%")
            .arg(metrics.correlation_valid?QString::number(metrics.correlation,'f',3):QString("undefined"))
            .arg(metrics.mono_loss_db,0,'f',1).arg(metrics.side_fraction*100,0,'f',1));
    }
    void reset(){
        plot_->clear();analysis_->clear();nodePlot_->clear();valid_=false;{QSignalBlocker block(node_);node_->clear();}detail_->clear();setProperty("hasFrame",false);status_->setText("Waiting for applied graph audio");controls_->clear();
    }
    void poll(){
        GraphMonitorFrameV3 next{};
        if(!read_(next)){reset();return;}
        const auto& frame=next.audio.signal;
        if(frame.rate<8000||frame.rate>192000||frame.control_count>8||next.node_count>16){reset();return;}
        if(plot_->valid&&plot_->frame.sequence==frame.sequence&&plot_->frame.epoch==frame.epoch)return;
        frame_=next;valid_=true;plot_->setFrame(frame);analysis_->setFrame(next.audio,plot_->input,plot_->output);refreshNodes();updateDetail();setProperty("hasFrame",true);
        auto peak=[](const auto& samples){float max=0;for(float v:samples)max=std::max(max,std::abs(v));return 20*std::log10(std::max(max,1e-6f));};
        status_->setText(QString("Live · %1 kHz · Ch 1 peak: in %2 / out %3 dBFS").arg(frame.rate/1000.,0,'g',4).arg(peak(frame.input),0,'f',1).arg(peak(frame.output),0,'f',1));
        QStringList values;
        for(unsigned i=0;i<frame.control_count;++i){auto& c=frame.controls[i];values<<QString("%1: %2 → %3").arg(QString::fromUtf8(c.name.data(),strnlen(c.name.data(),c.name.size()))).arg(c.base,0,'f',2).arg(c.effective,0,'f',2);}
        controls_->setText(values.isEmpty()?QString():QString("Controls · base → effective\n")+values.join("   |   "));
    }
protected:
    void showEvent(QShowEvent* event)override{QWidget::showEvent(event);poll();timer_.start();}
    void hideEvent(QHideEvent* event)override{timer_.stop();reset();QWidget::hideEvent(event);}
};
class ResponsePlot final:public QWidget {
    std::vector<PreviewPoint> points_;
public:
    explicit ResponsePlot(QWidget* parent):QWidget(parent){setProperty("hyperdspThemePlot",true);setBackgroundRole(QPalette::Base);setForegroundRole(QPalette::Text);setMinimumHeight(170);}
    void setResponse(const std::vector<PreviewPoint>& points){points_=points;update();}
protected:
    void paintEvent(QPaintEvent*)override{
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);GraphColors c(effectivePalette(this));
        p.fillRect(rect(),c.base);p.setPen(c.text);
        QRectF area(45,23,width()-54,height()-46);
        p.drawText(QRectF(4,2,width()-8,18),Qt::AlignLeft,"Measured magnitude · dB");
        if(points_.empty()||area.width()<20||area.height()<20)return;
        double lo=-60,hi=12;
        for(auto v:points_){lo=std::min(lo,std::max(-120.,v.db));hi=std::max(hi,v.db);}
        lo=std::floor(lo/12)*12;hi=std::ceil(hi/12)*12;
        double step=(hi-lo)>108?24:12;
        auto x=[&](double hz){return area.left()+area.width()*std::log(hz/points_.front().hz)/std::log(points_.back().hz/points_.front().hz);};
        auto y=[&](double db){return area.top()+area.height()*(hi-std::clamp(db,lo,hi))/(hi-lo);};
        for(double db=std::ceil(lo/step)*step;db<=hi;db+=step){
            p.setPen(QPen(blend(c.base,c.text,.20),db==0?1.5:1));p.drawLine(QPointF(area.left(),y(db)),QPointF(area.right(),y(db)));
            p.setPen(c.text);p.drawText(QRectF(0,y(db)-8,40,16),Qt::AlignRight|Qt::AlignVCenter,QString::number(db));
        }
        for(double hz:{20.,100.,1000.,10000.})if(hz>=points_.front().hz&&hz<=points_.back().hz){
            double xx=x(hz);p.setPen(QPen(blend(c.base,c.text,.20),1));p.drawLine(QPointF(xx,area.top()),QPointF(xx,area.bottom()));
            p.setPen(c.text);p.drawText(QRectF(xx-20,area.bottom()+1,40,16),Qt::AlignHCenter,hz>=1000?QString::number(hz/1000)+"k":QString::number(hz));
        }
        QPainterPath path;bool first=true;
        for(auto v:points_){QPointF pt(x(v.hz),y(v.db));if(first){path.moveTo(pt);first=false;}else path.lineTo(pt);}
        p.save();p.setClipRect(area.adjusted(-1,-1,1,1));p.setPen(QPen(c.accent,2));p.drawPath(path);p.restore();
    }
};
class PreviewPanel final:public QWidget {
    std::function<QByteArray()> draft_;
    QByteArray captured_;
    std::shared_future<GraphPreview> future_;
    GraphPreview result_;
    QTimer timer_;
    QPushButton* run_;
    QComboBox* mode_;
    QDoubleSpinBox *hz_,*level_;
    QLabel *status_,*detail_;
    QStackedWidget* plots_;
    ResponsePlot* response_;
    MonitorPlot* tone_;
    bool completed_=false;
    unsigned rate_=0,channels_=0;
    double frequency_=0,level_db_=0;
    bool matches()const{
        obs_audio_info ai{};
        return draft_()==captured_&&hz_->value()==frequency_&&level_->value()==level_db_&&
            obs_get_audio_info(&ai)&&ai.samples_per_sec==rate_&&get_audio_channels(ai.speakers)==channels_;
    }
    void clearPlots(){response_->setResponse({});tone_->clear();detail_->clear();}
    void poll(){
        if(future_.valid()){
            if(future_.wait_for(std::chrono::seconds(0))!=std::future_status::ready)return;
            try{result_=future_.get();}catch(const std::exception& e){result_={};result_.error=e.what();}
            future_ = {};run_->setEnabled(true);completed_=true;
            if(!matches()){clearPlots();status_->setText("Draft or signal changed — run Preview again.");return;}
            if(!result_.ok){clearPlots();status_->setText("Error: "+qs(result_.error));return;}
            response_->setResponse(result_.response);tone_->clear();tone_->setFrame(result_.frame);
            mode_->clear();if(result_.linear)mode_->addItem("Response",0);mode_->addItem("Test tone",1);
            mode_->setCurrentIndex(0);
            status_->setText(result_.linear?"Response · isolated draft":"Tone · response not classified");
            QString detail=QString("Ch 1 RMS: %1 → %2 dBFS · peak %3 dBFS · %4 samples known latency")
                .arg(result_.input_rms_db,0,'f',1).arg(result_.output_rms_db,0,'f',1).arg(result_.output_peak_db,0,'f',1).arg(result_.latency);
            if(result_.tail_warning)detail+=" · IR tail may be truncated";
            if(!result_.latency_known)detail+=" · additional external latency unknown";
            if(result_.external_routes)detail+=" · external modulation held at zero";
            if(result_.timeline_tempo)detail+=" · manual delay fallback (isolated preview)";
            detail_->setText(detail);return;
        }
        if(completed_&&!matches()){clearPlots();completed_=false;status_->setText("Draft or signal changed — run Preview again.");}
    }
    void run(){
        if(!ui::ui_futures_accepting()||future_.valid())return;
        obs_audio_info ai{};
        if(!obs_get_audio_info(&ai)){clearPlots();completed_=false;status_->setText("Error: OBS audio format unavailable");return;}
        rate_=ai.samples_per_sec;channels_=get_audio_channels(ai.speakers);
        captured_=draft_();frequency_=hz_->value();level_db_=level_->value();completed_=false;
        clearPlots();run_->setEnabled(false);status_->setText("Rendering isolated draft…");
        try{
            future_=std::async(std::launch::async,[raw=captured_.toStdString(),rate=rate_,channels=channels_,hz=frequency_,level=level_db_]{
                return preview_graph(raw,rate,channels,hz,level,
                    draft_external_allowlist(raw));
            });
            ui::retain_ui_future(future_);
        }catch(const std::exception& e){run_->setEnabled(true);status_->setText("Error: "+QString::fromUtf8(e.what()));}
    }
public:
    explicit PreviewPanel(std::function<QByteArray()> draft,QWidget* parent=nullptr):QWidget(parent),draft_(std::move(draft)){
        auto* layout=new QVBoxLayout(this);layout->setContentsMargins(3,3,3,3);layout->setSpacing(4);
        auto* row=new QHBoxLayout;
        hz_=new QDoubleSpinBox;hz_->setObjectName("previewFrequency");hz_->setRange(20,20000);hz_->setValue(1000);hz_->setSuffix(" Hz");hz_->setDecimals(1);hz_->setToolTip("Synthetic test-tone frequency");
        level_=new QDoubleSpinBox;level_->setObjectName("previewLevel");level_->setRange(-60,0);level_->setValue(-12);level_->setSuffix(" dBFS");level_->setDecimals(1);level_->setToolTip("Synthetic sine peak amplitude");
        run_=button("Preview","runPreview",this);row->addWidget(hz_,1);row->addWidget(level_,1);row->addWidget(run_);layout->addLayout(row);
        auto* view=new QHBoxLayout;mode_=new QComboBox;mode_->setObjectName("previewMode");mode_->addItem("Test tone",1);
        status_=new QLabel("Preview uses draft defaults; no live audio changes.");status_->setObjectName("previewStatus");status_->setTextFormat(Qt::PlainText);status_->setWordWrap(true);
        view->addWidget(mode_);view->addWidget(status_,1);layout->addLayout(view);
        plots_=new QStackedWidget;response_=new ResponsePlot(this);tone_=new MonitorPlot(this);
        plots_->addWidget(response_);plots_->addWidget(tone_);plots_->setCurrentIndex(1);layout->addWidget(plots_,1);
        detail_=new QLabel;detail_->setTextFormat(Qt::PlainText);detail_->setWordWrap(true);layout->addWidget(detail_);
        auto* hint=new QLabel("Synthetic 0.5 s tone · draft defaults · native + scanned CLAP / qualified LV2 (Linux) · silent preview. Separate instance, not a crash sandbox.");hint->setWordWrap(true);layout->addWidget(hint);
        connect(mode_,&QComboBox::currentIndexChanged,this,[this]{if(mode_->currentIndex()>=0)plots_->setCurrentIndex(mode_->currentData().toInt());});
        connect(run_,&QPushButton::clicked,this,[this]{run();});
        timer_.setInterval(50);connect(&timer_,&QTimer::timeout,this,[this]{poll();});
    }
    ~PreviewPanel()override{timer_.stop();future_ = {};}
protected:
    void showEvent(QShowEvent* e)override{QWidget::showEvent(e);poll();timer_.start();}
    void hideEvent(QHideEvent* e)override{timer_.stop();QWidget::hideEvent(e);}
};
// Scene item identities are UI-only; the DSP graph still uses schema-1 indices.
constexpr int input_id=-1,output_id=-2;
QPainterPath cablePath(QPointF a,QPointF b,double laneHint=-10000){
    QPainterPath path(a);const double gap=b.x()-a.x();
    if(gap>65||gap<0){
        const double lane=std::max(std::max(a.y(),b.y())+48,laneHint);
        path.cubicTo(a+QPointF(23,0),QPointF(a.x()+18,lane),QPointF(a.x()+40,lane));
        path.lineTo(QPointF(b.x()-40,lane));
        path.cubicTo(QPointF(b.x()-18,lane),b-QPointF(23,0),b);
    }else{
        double dx=std::clamp(gap*.45,8.,40.);
        path.cubicTo(a+QPointF(dx,0),b-QPointF(dx,0),b);
    }
    return path;
}
class NodeItem final:public QGraphicsPathItem {
public:
    explicit NodeItem(const QPainterPath& path):QGraphicsPathItem(path){}
    void paint(QPainter* painter,const QStyleOptionGraphicsItem*,QWidget*)override{
        painter->setPen(pen());painter->setBrush(brush());painter->drawPath(path());
    }
};
class CableItem final:public QGraphicsPathItem {
public:
    explicit CableItem(QPainterPath path):QGraphicsPathItem(path){}
    QPainterPath shape()const override{
        QPainterPathStroker stroke;stroke.setWidth(12);return stroke.createStroke(path());
    }
    QRectF boundingRect()const override{return QGraphicsPathItem::boundingRect().adjusted(-6,-6,6,6);}
    void paint(QPainter* painter,const QStyleOptionGraphicsItem*,QWidget*)override{
        auto stroke=pen();if(isSelected()){stroke.setColor(data(4).value<QColor>());stroke.setWidthF(3);}
        painter->setPen(stroke);painter->setBrush(Qt::NoBrush);painter->drawPath(path());
    }
};
class Canvas final:public QGraphicsView {
public:
    explicit Canvas(QGraphicsScene* scene):QGraphicsView(scene){
        setFocusPolicy(Qt::StrongFocus);setMouseTracking(true);
        setTransformationAnchor(QGraphicsView::AnchorUnderMouse);
    }
    std::function<void(int,int)> connectPorts,disconnectCable;
    std::function<void(int)> removeNode,expandRack;
    std::function<void()> insertEffect;
    std::function<void(int,QPointF)> moved;
    std::function<void()> startedMove,finishedMove,themeChanged;
    std::function<void(bool)> history;
protected:
    bool event(QEvent* e)override{
        const auto type=e->type();
        const bool result=QGraphicsView::event(e);
        if(themeChanged&&(type==QEvent::PaletteChange||type==QEvent::ApplicationPaletteChange||type==QEvent::StyleChange||type==QEvent::EnabledChange||type==QEvent::WindowActivate||type==QEvent::WindowDeactivate||type==QEvent::FontChange||type==QEvent::Polish))themeChanged();
        return result;
    }
    QGraphicsItem* hit(QPoint point,const QString& role)const{
        for(auto* i:items(point))if(i->data(1).toString()==role)return i;
        return nullptr;
    }
    void mousePressEvent(QMouseEvent* e)override{
        if(e->button()==Qt::LeftButton){
            cablePressed_=false;setFocus();auto p=e->position().toPoint();
            if(auto* port=hit(p,"out")){
                origin_=port->data(0).toInt();start_=port->sceneBoundingRect().center();
                preview_=scene()->addPath(cablePath(start_,start_),QPen(GraphColors(effectivePalette(this)).accent,2,Qt::DashLine));
                preview_->setData(1,"preview");preview_->setZValue(5);viewport()->setCursor(Qt::CrossCursor);e->accept();return;
            }
            if(auto* node=hit(p,"node")){
                if(node->flags()&QGraphicsItem::ItemIsSelectable){
                    scene()->clearSelection();node->setSelected(true);
                }
                moving_=node;moveRecorded_=false;offset_=mapToScene(p)-node->pos();viewport()->setCursor(Qt::ClosedHandCursor);e->accept();return;
            }
        }
        if(e->button()==Qt::LeftButton)if(auto* cable=hit(e->position().toPoint(),"cable")){
            scene()->clearSelection();cable->setSelected(true);cablePressed_=true;e->accept();return;
        }
        QGraphicsView::mousePressEvent(e);
    }
    void mouseDoubleClickEvent(QMouseEvent* e)override{
        if(e->button()==Qt::LeftButton)if(auto* rack=hit(e->position().toPoint(),"rack")){
            if(expandRack)expandRack(rack->data(0).toInt());e->accept();return;
        }
        QGraphicsView::mouseDoubleClickEvent(e);
    }
    void mouseMoveEvent(QMouseEvent* e)override{
        auto p=e->position().toPoint();
        if(preview_){
            auto* target=hit(p,"in");
            preview_->setPath(cablePath(start_,target?target->sceneBoundingRect().center():mapToScene(p)));
            e->accept();return;
        }
        if(moving_){
            auto pos=mapToScene(p)-offset_;
            pos.setX(std::clamp(pos.x(),-5000.,5000.));pos.setY(std::clamp(pos.y(),-5000.,5000.));
            if(pos!=moving_->pos()){
                if(!moveRecorded_){moveRecorded_=true;if(startedMove)startedMove();}
                moving_->setPos(pos);if(moved)moved(moving_->data(0).toInt(),pos);
            }
            e->accept();return;
        }
        QGraphicsView::mouseMoveEvent(e);
    }
    void mouseReleaseEvent(QMouseEvent* e)override{
        // A cable press is handled here, not by QGraphicsView. Forwarding
        // its unmatched release lets the default scene/hand-drag path clear
        // the selection, making the subsequent Delete action unreliable.
        if(e->button()==Qt::LeftButton&&cablePressed_){cablePressed_=false;e->accept();return;}
        if(e->button()==Qt::LeftButton&&preview_){
            auto* target=hit(e->position().toPoint(),"in");
            const int to=target?target->data(0).toInt():-3;
            cancel();if(to!=-3&&connectPorts)connectPorts(origin_,to);
            e->accept();return;
        }
        if(e->button()==Qt::LeftButton&&moving_){
            moving_=nullptr;viewport()->unsetCursor();if(finishedMove)finishedMove();e->accept();return;
        }
        QGraphicsView::mouseReleaseEvent(e);
    }
    void keyPressEvent(QKeyEvent* e)override{
        if(history&&(e->matches(QKeySequence::Undo)||e->matches(QKeySequence::Redo))){
            history(e->matches(QKeySequence::Redo));e->accept();return;
        }
        if(e->key()==Qt::Key_Escape&&preview_){cancel();e->accept();return;}
        if(e->key()==Qt::Key_Delete||e->key()==Qt::Key_Backspace){
            for(auto* i:scene()->selectedItems())if(i->data(1).toString()=="cable"){
                int to=i->data(0).toInt(),row=i->data(2).toInt();
                if(disconnectCable)disconnectCable(to,row);e->accept();return;
            }
            for(auto* i:scene()->selectedItems())if(i->data(1).toString()=="node"&&i->data(0).toInt()>=0){
                if(removeNode)removeNode(i->data(0).toInt());e->accept();return;
            }
        }
        QGraphicsView::keyPressEvent(e);
    }
    void contextMenuEvent(QContextMenuEvent* e)override{
        const auto pos=e->pos();
        if(auto* node=hit(pos,"node")){
            const int id=node->data(0).toInt();
            if(id>=0){
                QMenu menu(this);auto* remove=menu.addAction("Remove node and reconnect");
                if(menu.exec(e->globalPos())==remove&&removeNode)removeNode(id);
            }
            return;
        }
        auto* cable=hit(pos,"cable");
        if(!cable)return QGraphicsView::contextMenuEvent(e);
        const int to=cable->data(0).toInt(),row=cable->data(2).toInt();
        QMenu menu(this);auto* insert=menu.addAction("Insert selected effect");
        auto* remove=menu.addAction("Disconnect cable");remove->setEnabled(to>=0);
        auto* action=menu.exec(e->globalPos());
        if(action==remove&&disconnectCable)disconnectCable(to,row);
        else if(action==insert&&insertEffect){
            scene()->clearSelection();cable->setSelected(true);insertEffect();
        }
    }
    void focusOutEvent(QFocusEvent* e)override{
        cablePressed_=false;
        if(preview_||moving_)cancel();
        QGraphicsView::focusOutEvent(e);
    }
    void wheelEvent(QWheelEvent* e)override{
        if(e->modifiers()&Qt::ControlModifier){
            const double current=transform().m11();
            const double factor=std::clamp(current*std::pow(1.0015,e->angleDelta().y()),.35,2.5)/current;
            scale(factor,factor);e->accept();return;
        }
        QGraphicsView::wheelEvent(e);
    }
public:
    void refreshAnchor(){
        if(!preview_)return;
        const auto end=preview_->path().currentPosition();
        for(auto* item:scene()->items())
            if(item->data(1).toString()=="out"&&item->data(0).toInt()==origin_){
                start_=item->sceneBoundingRect().center();
                preview_->setPath(cablePath(start_,end));break;
            }
    }
    void cancel(){
        if(preview_){delete preview_;preview_=nullptr;}
        moving_=nullptr;viewport()->unsetCursor();
    }
private:
    bool cablePressed_=false,moveRecorded_=false;
    QGraphicsPathItem* preview_=nullptr;
    QGraphicsItem* moving_=nullptr;
    int origin_=-3;
    QPointF start_,offset_;
};
struct Target {QString parent,filter,label;};
void collect_filter(obs_source_t* parent,obs_source_t* filter,void* data){
    if(std::string_view(obs_source_get_id(filter))!="hyperdsp_graph_filter"||obs_source_removed(filter))return;
    static_cast<std::vector<Target>*>(data)->push_back({QString::fromUtf8(obs_source_get_uuid(parent)),QString::fromUtf8(obs_source_get_uuid(filter)),
        QString::fromUtf8(obs_source_get_name(parent))+" / "+QString::fromUtf8(obs_source_get_name(filter))});
}
bool collect_source(void* data,obs_source_t* source){
    if(!obs_source_removed(source))obs_source_enum_filters(source,collect_filter,data);
    return true;
}
obs_source_t* find_target(QComboBox* combo){
    auto parent=combo->currentData().toStringList();
    if(parent.size()!=2)return nullptr;
    auto* source=obs_get_source_by_uuid(parent[0].toUtf8().constData());if(!source)return nullptr;
    if(obs_source_removed(source)){obs_source_release(source);return nullptr;}
    struct Find {QString id;obs_source_t* found=nullptr;};Find find{parent[1]};
    obs_source_enum_filters(source,[](obs_source_t*,obs_source_t* f,void* p){
        auto& target=*static_cast<Find*>(p);
        if(!target.found&&!obs_source_removed(f)&&target.id==QString::fromUtf8(obs_source_get_uuid(f))&&
            std::string_view(obs_source_get_id(f))=="hyperdsp_graph_filter")target.found=obs_source_get_ref(f);
    },&find);
    obs_source_release(source);return find.found;
}
QJsonObject empty(){return {{"schema",1},{"nodes",QJsonArray{}},{"output",-1}};}
}
namespace {
QString storage_path(const QString& supplied,bool bundled){
    if(!supplied.isEmpty())return supplied;
    char* path=bundled?obs_module_file("graphs"):obs_module_config_path("effect-builder");
    if(!path)return {};
    auto result=QString::fromUtf8(path);bfree(path);return result;
}
}
EffectBuilder::EffectBuilder(QWidget* parent,QString storagePath,QString bundledPath):QWidget(parent),draft_(empty()),
    storage_(storage_path(storagePath,false)),bundledPath_(storage_path(bundledPath,true)){
    setObjectName("hyperdspEffectBuilder");
    // Let OBS provide all widget styling, including custom theme QSS.
    auto* root=new QVBoxLayout(this);root->setContentsMargins(6,6,6,6);root->setSpacing(5);
    auto* targetRow=new QHBoxLayout;
    target_=new QComboBox;target_->setObjectName("target");target_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);target_->setMinimumContentsLength(12);
    auto* refresh=button("Refresh","refreshTargets",this),*load=button("Load","loadTarget",this);
    target_->setPlaceholderText("Select graph filter");
    auto* attach=button("Attach graph","attachGraph",this);
    attach->setToolTip("Attach an empty Graph filter to an audio source; the draft stays unapplied. Remove through OBS Filters if needed.");
    auto* attachMenu=new QMenu(attach);attach->setMenu(attachMenu);
    connect(attachMenu,&QMenu::aboutToShow,this,[this,attachMenu]{
        attachMenu->clear();
        QList<QPair<QString,QString>> sources;
        obs_enum_sources([](void* data,obs_source_t* source){
            if(!obs_source_removed(source)&&obs_source_get_type(source)==OBS_SOURCE_TYPE_INPUT&&
                (obs_source_get_output_flags(source)&OBS_SOURCE_AUDIO))
                static_cast<QList<QPair<QString,QString>>*>(data)->append({
                    QString::fromUtf8(obs_source_get_name(source)),QString::fromUtf8(obs_source_get_uuid(source))});
            return true;
        },&sources);
        std::sort(sources.begin(),sources.end(),[](const auto& a,const auto& b){return a.first.localeAwareCompare(b.first)<0;});
        for(const auto& source:sources){
            auto* action=attachMenu->addAction(source.first);
            connect(action,&QAction::triggered,this,[this,id=source.second]{attachGraph(id);});
        }
        if(sources.isEmpty())attachMenu->addAction("Add an audio source in OBS first")->setEnabled(false);
    });
    targetRow->addWidget(target_,1);targetRow->addWidget(attach);targetRow->addWidget(refresh);targetRow->addWidget(load);root->addLayout(targetRow);
    appliedStatus_=new QLabel("No graph filter selected",this);
    appliedStatus_->setObjectName("appliedGraphStatus");
    appliedStatus_->setTextFormat(Qt::PlainText);
    appliedStatus_->setWordWrap(true);
    root->addWidget(appliedStatus_);
    connect(target_,&QComboBox::currentIndexChanged,this,[this]{rejectedDraft_.clear();rejectedTarget_.clear();refreshAppliedStatus();});
    auto* tools=new QHBoxLayout;
    auto* open=button("Import","importGraph",this),*save=button("Export","exportGraph",this),*validate=button("Validate","validateGraph",this),*applyBtn=button("Apply","applyGraph",this);
    undoDraft_=button("Undo","undoDraft",this);redoDraft_=button("Redo","redoDraft",this);
    undoDraft_->setToolTip("Undo draft edit (Ctrl+Z on canvas)");redoDraft_->setToolTip("Redo draft edit");
    connect(undoDraft_,&QPushButton::clicked,this,[this]{stepHistory(false);});
    connect(redoDraft_,&QPushButton::clicked,this,[this]{stepHistory(true);});refreshHistory();
    tools->addWidget(open);tools->addWidget(save);tools->addWidget(undoDraft_);tools->addWidget(redoDraft_);tools->addStretch();tools->addWidget(validate);tools->addWidget(applyBtn);root->addLayout(tools);
    applyBtn->setDefault(true);
    auto* split=new QSplitter(Qt::Vertical);
    auto* viewPanel=new QWidget;auto* viewLayout=new QVBoxLayout(viewPanel);viewLayout->setContentsMargins(0,0,0,0);
    scene_=new QGraphicsScene(this);auto* canvas=new Canvas(scene_);graph_=canvas;
    canvas->themeChanged=[this]{scheduleThemeRefresh();};
    canvas->connectPorts=[this](int from,int to){connectPorts(from,to);};
    canvas->disconnectCable=[this](int to,int row){disconnectCable(to,row);};
    canvas->startedMove=[this]{rememberDraft();};
    canvas->removeNode=[this](int id){selected_=id;removeNode();};
    canvas->expandRack=[this](int i){if(i>=0&&i<int(groups_.size())&&groups_[i].collapsed)toggleRackGroup(i);};
    canvas->insertEffect=[this]{insertNode();};
    canvas->history=[this](bool redo){stepHistory(redo);};
    canvas->moved=[this](int id,QPointF pos){updateNodePosition(id,pos);};
    canvas->finishedMove=[this]{scene_->setSceneRect(scene_->itemsBoundingRect().adjusted(-30,-30,30,30));};graph_->setObjectName("graph");graph_->setRenderHint(QPainter::Antialiasing);
    graph_->setBackgroundBrush(effectivePalette(graph_).color(QPalette::Base));graph_->setDragMode(QGraphicsView::ScrollHandDrag);graph_->setMinimumHeight(160);
    viewLayout->addWidget(graph_,1);
    auto* outputRow=new QHBoxLayout;outputRow->addWidget(new QLabel("Output"));
    output_=new QComboBox;output_->setObjectName("outputNode");outputRow->addWidget(output_,1);
    auto* fit=button("Fit","fitCanvas",this),*layout=button("Layout","autoLayout",this);fitButton_=fit;
    fit->setToolTip("Fit graph · Ctrl+wheel to zoom");layout->setToolTip("Arrange nodes by signal dependency");
    outputRow->addWidget(fit);outputRow->addWidget(layout);
    connect(fit,&QPushButton::clicked,this,[this]{fitCanvas();});
    connect(layout,&QPushButton::clicked,this,[this]{autoLayout();});
    auto* remove=button("Remove node","removeNode",this);outputRow->addWidget(remove);viewLayout->addLayout(outputRow);
    split->addWidget(viewPanel);
    auto* tabs=new QTabWidget;tabs->setObjectName("builderTabs");auto* libraryPanel=new QWidget;auto* libLayout=new QVBoxLayout(libraryPanel);libLayout->setContentsMargins(3,3,3,3);
    search_=new QLineEdit;search_->setObjectName("search");search_->setPlaceholderText("Search effects, makers, categories…");
    library_=new QListWidget;library_->setObjectName("library");library_->setAlternatingRowColors(true);
    auto* add=button("Add selected effect","addNode",this);auto* scan=button("Scan LADSPA","scanEffects",this);auto* reload=button("Reload","reloadEffects",this);
    auto* insert=button("Insert on cable","insertNode",this);
    insert->setToolTip("Select a cable and an effect to insert without changing live audio");
    auto* libButtons=new QHBoxLayout;libButtons->addWidget(add,1);libButtons->addWidget(insert);
    auto* scanButtons=new QHBoxLayout;scanButtons->addWidget(scan);
#ifdef __linux__
    auto* scanClap=button("Scan CLAP","scanClapEffects",this);scanButtons->addWidget(scanClap);
    auto* scanLv2=button("Scan LV2","scanLv2Effects",this);scanButtons->addWidget(scanLv2);
    scanLv2->setToolTip("Qualify installed LV2 effects in isolated processes");
    connect(scanLv2,&QPushButton::clicked,this,[this]{message(qs(CatalogScan::start_lv2()));});
    scanClap->setToolTip("Inspect installed CLAP effects in isolated processes");
    connect(scanClap,&QPushButton::clicked,this,[this]{message(qs(CatalogScan::start_clap()));});
#endif
    scanButtons->addWidget(reload);
    libLayout->addWidget(search_);libLayout->addWidget(library_,1);libLayout->addLayout(libButtons);libLayout->addLayout(scanButtons);
    tabs->addTab(libraryPanel,"Effects");
    auto* inspector=new QWidget;auto* inspectorLayout=new QVBoxLayout(inspector);inspectorLayout->setContentsMargins(3,3,3,3);
    liveEdit_=new QCheckBox("Live parameters",this);
    liveEdit_->setObjectName("liveParameters");
    liveEdit_->setToolTip("Opt in after Apply or Load. Compatible numeric edits preserve running DSP history. Other draft changes disarm live editing.");
    root->insertWidget(2,liveEdit_); // visible regardless of the active editor tab
    refreshLiveMode();
    liveEditTimer_.setSingleShot(true);liveEditTimer_.setInterval(75);
    connect(liveEdit_,&QCheckBox::toggled,this,[this](bool on){armLiveEdit(on);});
    connect(&liveEditTimer_,&QTimer::timeout,this,[this]{publishLiveEdit();});
    connect(target_,&QComboBox::currentIndexChanged,this,[this]{disarmLiveEdit();});
    auto* scroll=new QScrollArea;scroll->setWidgetResizable(true);auto* paramPanel=new QWidget;
    parameters_=new QFormLayout(paramPanel);parameters_->setContentsMargins(4,4,4,4);parameters_->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    scroll->setWidget(paramPanel);inspectorLayout->addWidget(scroll,1);
    edges_=new QTableWidget(0,2);edges_->setObjectName("inputs");edges_->setHorizontalHeaderLabels({"Input","Weight"});
    edges_->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);edges_->verticalHeader()->hide();edges_->setSelectionBehavior(QAbstractItemView::SelectRows);edges_->setMaximumHeight(120);
    inspectorLayout->addWidget(edges_);
    auto* edgeButtons=new QHBoxLayout;auto* addInput=button("+ Input","addInput",this),*removeInput=button("− Input","removeInput",this);
    edgeButtons->addWidget(addInput);edgeButtons->addWidget(removeInput);inspectorLayout->addLayout(edgeButtons);
    tabs->addTab(inspector,"Inspector");
    auto* macroPanel=new QWidget;auto* macroLayout=new QVBoxLayout(macroPanel);macroLayout->setContentsMargins(3,3,3,3);
    auto* macroRow=new QHBoxLayout;macros_=new QComboBox;macros_->setObjectName("macros");
    addMacro_=button("+ Control","addMacro",this);removeMacro_=button("Remove","removeMacro",this);
    macroRow->addWidget(macros_,1);macroRow->addWidget(addMacro_);macroRow->addWidget(removeMacro_);macroLayout->addLayout(macroRow);
    auto* macroForm=new QFormLayout;macroName_=new QLineEdit;macroName_->setObjectName("macroName");macroName_->setMaxLength(80);
    macroDefault_=new QDoubleSpinBox;macroDefault_->setObjectName("macroDefault");macroDefault_->setRange(0,1);macroDefault_->setDecimals(3);macroDefault_->setSingleStep(.05);
    macroForm->addRow("Name",macroName_);macroForm->addRow("Default (0–1)",macroDefault_);macroLayout->addLayout(macroForm);
    macroBindings_=new QTableWidget(0,3);macroBindings_->setObjectName("macroBindings");macroBindings_->setHorizontalHeaderLabels({"Target","At 0","At 1"});
    macroBindings_->horizontalHeader()->setSectionResizeMode(0,QHeaderView::Stretch);
    macroBindings_->horizontalHeader()->setSectionResizeMode(1,QHeaderView::ResizeToContents);
    macroBindings_->horizontalHeader()->setSectionResizeMode(2,QHeaderView::ResizeToContents);
    macroBindings_->verticalHeader()->hide();macroBindings_->setSelectionBehavior(QAbstractItemView::SelectRows);macroLayout->addWidget(macroBindings_,1);
    auto* bindingRow=new QHBoxLayout;macroTarget_=new QComboBox;macroTarget_->setObjectName("macroTarget");
    macroTarget_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);macroTarget_->setMinimumContentsLength(12);
    addBinding_=button("+ Bind","addBinding",this);removeBinding_=button("− Bind","removeBinding",this);
    bindingRow->addWidget(macroTarget_,1);bindingRow->addWidget(addBinding_);bindingRow->addWidget(removeBinding_);macroLayout->addLayout(bindingRow);
    tabs->addTab(macroPanel,"Controls");
    connect(macros_,&QComboBox::currentIndexChanged,this,[this]{inspectMacro();});
    connect(addMacro_,&QPushButton::clicked,this,[this]{addMacro();});
    connect(removeMacro_,&QPushButton::clicked,this,[this]{removeMacro();});
    connect(macroName_,&QLineEdit::editingFinished,this,[this]{
        auto name=macroName_->text().trimmed();
        if(name.isEmpty()||name.toUtf8().size()>80){message("Control name must be 1–80 UTF-8 bytes.",true);inspectMacro();return;}
        changeMacro("name",name);if(macros_->currentIndex()>=0)macros_->setItemText(macros_->currentIndex(),name);refreshRoutes();
    });
    connect(macroDefault_,&QDoubleSpinBox::valueChanged,this,[this](double v){changeMacro("default",v);});
    connect(addBinding_,&QPushButton::clicked,this,[this]{addBinding();});
    connect(removeBinding_,&QPushButton::clicked,this,[this]{removeBinding();});
    tabs->addTab(makeRoutePanel(),"Modulation");
    auto* monitor=new MonitorPanel([this](GraphMonitorFrameV3& frame){
        auto* source=find_target(target_);if(!source)return false;
        calldata_t d;calldata_init(&d);calldata_set_ptr(&d,"frame",&frame);
        bool ready=proc_handler_call(obs_source_get_proc_handler(source),"hyperdsp_graph_monitor_v3",&d)&&calldata_bool(&d,"available");
        calldata_free(&d);obs_source_release(source);return ready;
    });
    tabs->addTab(monitor,"Monitor");
    tabs->addTab(new PreviewPanel([this]{return QJsonDocument(draft_).toJson(QJsonDocument::Compact);}),"Preview");
    tabs->addTab(new AuditionPanel([this]{return QJsonDocument(draft_).toJson(QJsonDocument::Compact);}),"Audition");
    tabs->addTab(makePresetPanel(),"Presets");
    tabs->addTab(makeRackPanel(),"Racks");
    connect(target_,&QComboBox::currentIndexChanged,monitor,[monitor]{monitor->reset();if(monitor->isVisible())monitor->poll();});

    connect(tabs,&QTabWidget::currentChanged,this,[this](int index){if(index==3)refreshRoutes();});
    split->addWidget(tabs);split->setStretchFactor(0,1);split->setStretchFactor(1,1);root->addWidget(split,1);
    status_=new QLabel;status_->setObjectName("builderStatus");status_->setTextFormat(Qt::PlainText);status_->setWordWrap(true);root->addWidget(status_);
    connect(refresh,&QPushButton::clicked,this,[this]{refreshTargets();});
    connect(load,&QPushButton::clicked,this,[this]{loadTarget();});
    connect(search_,&QLineEdit::textChanged,this,[this]{refreshLibrary();});
    connect(insert,&QPushButton::clicked,this,[this,tabs]{insertNode();if(selected_>=0)tabs->setCurrentIndex(1);});
    connect(add,&QPushButton::clicked,this,[this,tabs]{addNode();if(selected_>=0)tabs->setCurrentIndex(1);});
    connect(library_,&QListWidget::itemDoubleClicked,this,[this,tabs]{addNode();if(selected_>=0)tabs->setCurrentIndex(1);});
    connect(scan,&QPushButton::clicked,this,[this]{message(qs(CatalogScan::start()));});
    connect(reload,&QPushButton::clicked,this,[this]{inventory_=inventory();refreshLibrary();inspect();refreshMacros();message(qs(CatalogScan::status()));});
    connect(scene_,&QGraphicsScene::selectionChanged,this,[this,tabs]{
        scheduleThemeRefresh();
        auto items=scene_->selectedItems();if(items.isEmpty())return;
        auto* item=items.first();
        if(item->data(1).toString()=="node")selected_=item->data(0).toInt();
        else if(item->data(1).toString()=="cable"&&item->data(0).toInt()>=0)selected_=item->data(0).toInt();
        else return;
        inspect();tabs->setCurrentIndex(1);
    });
    connect(output_,&QComboBox::currentIndexChanged,this,[this]{if(draft_.value("output")==output_->currentData().toInt())return;if(!topologyEditable()){QSignalBlocker b(output_);output_->setCurrentIndex(output_->findData(draft_.value("output").toInt()));return;}rememberDraft();draft_["output"]=output_->currentData().toInt();redraw();});
    connect(remove,&QPushButton::clicked,this,[this]{
        for(auto* item:scene_->selectedItems())if(item->data(1)=="node"&&item->data(0).toInt()>=0){
            selected_=item->data(0).toInt();removeNode();return;
        }
        message("Select a node to remove, rather than a cable.",true);
    });
    connect(addInput,&QPushButton::clicked,this,[this]{addEdge();});
    connect(removeInput,&QPushButton::clicked,this,[this]{removeEdge();});
    connect(validate,&QPushButton::clicked,this,[this]{apply(true);});
    connect(applyBtn,&QPushButton::clicked,this,[this]{apply(false);});
    connect(open,&QPushButton::clicked,this,[this]{
        auto path=QFileDialog::getOpenFileName(this,"Import graph",{},"HyperDSP graph (*.json)");
        if(path.isEmpty())return;
        BuilderDocument d;QString error;
        if(!BuilderStorage::readGraph(path,d,error)){message(error,true);return;}
        if(replaceDocument(d))message("Imported draft. Validate or apply explicitly.");
    });
    connect(save,&QPushButton::clicked,this,[this]{
        auto path=QFileDialog::getSaveFileName(this,"Export graph","effect.json","HyperDSP graph (*.json)");
        if(path.isEmpty())return;QSaveFile file(path);
        auto bytes=QJsonDocument(draft_).toJson();if(file.open(QIODevice::WriteOnly)&&file.write(bytes)==bytes.size()&&file.commit())message("Draft exported.");else message("Export failed.",true);
    });
    refreshTargets();inventory_=inventory();refreshLibrary();redraw();inspect();
    message("Select a Graph filter or use Attach graph. Edits are drafts until Apply.");
    recoverAtStartup();refreshPresets();
    autosave_.setInterval(500);connect(&autosave_,&QTimer::timeout,this,[this]{saveRecovery();});autosave_.start();
    catalogRevision_=CatalogScan::snapshot().revision;
    targetRefresh_.setInterval(1000);
    connect(&targetRefresh_,&QTimer::timeout,this,[this]{
        if(isVisible()&&!target_->view()->isVisible()){
            refreshTargets();refreshAppliedStatus();
            auto scan=CatalogScan::snapshot();
            if(catalogRevision_!=scan.revision){
                catalogRevision_=scan.revision;inventory_=inventory();refreshLibrary();inspect();refreshMacros();message(qs(scan.status),scan.status.starts_with("Scan failed"));
            }
        }
    });
    targetRefresh_.start();
}
EffectBuilder::~EffectBuilder(){
    targetRefresh_.stop();liveEditTimer_.stop();autosave_.stop();saveRecovery();
    disconnect(scene_,nullptr,this,nullptr);
    static_cast<Canvas*>(graph_)->themeChanged={};
    status_=nullptr;
}
BuilderDocument EffectBuilder::document()const{return {draft_,positions_,{},groups_};}
void EffectBuilder::refreshHistory(){
    if(undoDraft_)undoDraft_->setEnabled(!undoHistory_.empty());
    if(redoDraft_)redoDraft_->setEnabled(!redoHistory_.empty());
}
void EffectBuilder::refreshLiveMode(){
    if(!liveEdit_)return;
    QSignalBlocker block(liveEdit_);
    const bool armed=!liveExpected_.isEmpty();
    liveEdit_->setChecked(armed||resumeLiveAfterApply_);
    liveEdit_->setText(resumeLiveAfterApply_?"Live paused · resume on Apply":armed?"Live parameters · armed":"Live parameters · draft only");
    liveEdit_->setToolTip(resumeLiveAfterApply_?
        "All edits are draft-only until you explicitly Apply. Uncheck to stay in draft mode after Apply.":
        armed?"Compatible numeric edits update the selected filter. Other edits pause live updates until Apply.":
        "Enable after loading or applying the accepted graph. Only compatible numeric edits are sent live.");
}
void EffectBuilder::disarmLiveEdit(){
    liveEditTimer_.stop();liveExpected_.clear();resumeLiveAfterApply_=false;
    refreshLiveMode();
}
bool EffectBuilder::sendLiveEdit(const QByteArray& next,QString& status){
    auto* target=find_target(target_);
    if(!target){status="Live target unavailable. Select and Load or Apply first.";return false;}
    calldata_t data{};calldata_set_string(&data,"expected_graph",liveExpected_.constData());
    calldata_set_string(&data,"graph",next.constData());
    const bool called=proc_handler_call(obs_source_get_proc_handler(target),"hyperdsp_graph_patch_v1",&data);
    const bool ok=called&&calldata_bool(&data,"ok");
    const char* detail=calldata_string(&data,"status");
    status=detail?QString::fromUtf8(detail):QString("Live parameter transaction unavailable");
    calldata_free(&data);obs_source_release(target);
    if(ok)liveExpected_=next;
    return ok;
}
void EffectBuilder::armLiveEdit(bool checked){
    if(!checked){disarmLiveEdit();return;}
    auto* target=find_target(target_);
    if(!target){disarmLiveEdit();message("Select a target, then Load or Apply before enabling Live parameters.",true);return;}
    auto* settings=obs_source_get_settings(target);
    const QByteArray raw=settings?QByteArray(obs_data_get_string(settings,"graph_json")):QByteArray{};
    if(settings)obs_data_release(settings);obs_source_release(target);
    const auto applied=QJsonDocument::fromJson(raw);
    if(!applied.isObject()||applied.object()!=draft_){
        disarmLiveEdit();message("Draft differs from the target. Load or Apply before enabling Live parameters.",true);return;
    }
    liveExpected_=raw;QString status;
    if(!sendLiveEdit(raw,status)){disarmLiveEdit();message(status,true);return;}
    resumeLiveAfterApply_=false;refreshLiveMode();
    message("Live parameters armed. Compatible numeric edits update audio; structural edits remain drafts.");
}
void EffectBuilder::publishLiveEdit(){
    if(!liveEdit_||!liveEdit_->isChecked()||liveExpected_.isEmpty())return;
    auto next=QJsonDocument(draft_).toJson(QJsonDocument::Compact);QString status;
    if(!sendLiveEdit(next,status)){disarmLiveEdit();message(status+" · Live editing stopped; draft retained.",true);return;}
    message(status);
}
void EffectBuilder::rememberDraft(bool liveParameter){
    liveEditTimer_.stop();
    if(!liveParameter){
        // Retain the existing explicit opt-in, but discard the pending
        // patch and baseline. Only a successful Apply may arm again.
        resumeLiveAfterApply_=resumeLiveAfterApply_||!liveExpected_.isEmpty();
        liveExpected_.clear();refreshLiveMode();
    }
    auto current=document();
    if(undoHistory_.empty()||undoHistory_.back().graph!=current.graph||undoHistory_.back().positions!=current.positions||undoHistory_.back().groups!=current.groups){
        if(undoHistory_.size()>=64)undoHistory_.erase(undoHistory_.begin());
        undoHistory_.push_back(std::move(current));
    }
    redoHistory_.clear();refreshHistory();
}
void EffectBuilder::stepHistory(bool redo){
    auto& from=redo?redoHistory_:undoHistory_;auto& to=redo?undoHistory_:redoHistory_;
    if(from.empty())return;
    auto current=document();
    auto next=std::move(from.back());from.pop_back();
    if(to.size()>=64)to.erase(to.begin());
    to.push_back(std::move(current));
    restoreDocument(next);refreshHistory();
    message(redo?"Draft edit redone. Live filter unchanged.":"Draft edit undone. Live filter unchanged.");
}
void EffectBuilder::autoLayout(){
    auto next=document();QString error;
    if(!builder_edit::layout(next,error)){message(error,true);return;}
    if(next.positions==positions_){fitCanvas();return;}
    rememberDraft();positions_=std::move(next.positions);redraw();fitCanvas();message("Arranged by signal flow.");
}
void EffectBuilder::insertNode(){
    if(!topologyEditable())return;
    auto* effect=library_->currentItem();
    if(!effect||!(effect->flags()&Qt::ItemIsEnabled)){message("Select an effect first.",true);return;}
    int to=-3,row=-1;
    for(auto* item:scene_->selectedItems())if(item->data(1)=="cable"){
        to=item->data(0).toInt();row=item->data(2).toInt();break;
    }
    if(to==-3){message("Select a cable, then choose an effect to insert.",true);return;}
    QString effectId=effect->data(Qt::UserRole).toString();
#ifdef HYPERDSP_FAUST_GRAPH
    if(effectId=="faust:"){
        const auto path=QFileDialog::getOpenFileName(this,"Select Faust DSP script",{},"Faust DSP (*.dsp);;All files (*)");
        if(path.isEmpty())return;
        effectId="faust:"+path;
    }
#endif
#ifdef HYPERDSP_CSOUND_GRAPH
    if(effectId=="csound:"){
        const auto path=QFileDialog::getOpenFileName(this,"Select Csound CSD script",{},"Csound CSD (*.csd);;All files (*)");
        if(path.isEmpty())return;
        effectId="csound:"+path;
    }
#endif
    auto next=document();QString error;
    if(!builder_edit::splice(next,to,row,effectId,error)){message(error,true);return;}
    rememberDraft();draft_=std::move(next.graph);positions_=std::move(next.positions);groups_=std::move(next.groups);
    selected_=draft_.value("nodes").toArray().size()-1;
    redraw();inspect();message("Effect inserted on cable. Original weight retained before it. Live filter unchanged.");
}

void EffectBuilder::restoreDocument(const BuilderDocument& d){
    auto recovered=d;recover_bypass_groups(recovered);
    disarmLiveEdit();draft_=d.graph;positions_=d.positions;groups_=std::move(recovered.groups);
    {QSignalBlocker b(macros_);macros_->clear();}
    selected_=draft_.value("output").toInt(-1);redraw();inspect();fitCanvas();
}
void EffectBuilder::recoverAtStartup(){
    if(storage_.hasRecovery()){
        requireExplicitTarget_=true;
        BuilderDocument d;QString error;
        if(storage_.readRecovery(d,error)){
            restoreDocument(d);target_->setCurrentIndex(-1);
            message("Recovered local draft and layout. Select a target explicitly before Apply.");
            recoveryStatus_->setText("Recovered previous session.");
        }else{
            recoveryWritable_=false;target_->setCurrentIndex(-1);
            recoveryStatus_->setText("Recovery unreadable; preserved on disk. New draft archives it and re-enables autosave.");
            message("Recovery unreadable: "+error,true);
        }
    }
    lastSaved_=QJsonDocument(builder_document_json(document())).toJson(QJsonDocument::Compact);
    previousDraft_->setEnabled(storage_.hasPrevious());
}
bool EffectBuilder::saveRecovery(){
    if(!recoveryWritable_)return false;
    auto d=document();auto bytes=QJsonDocument(builder_document_json(d)).toJson(QJsonDocument::Compact);
    if(bytes==lastSaved_)return true;
    QString error;
    if(!storage_.saveRecovery(d,error)){
        recoveryStatus_->setText("Draft not saved: "+error);return false;
    }
    lastSaved_=bytes;recoveryStatus_->setText("Draft and layout saved locally.");return true;
}
bool EffectBuilder::replaceDocument(const BuilderDocument& incoming){
    auto d=incoming;
    QString error;
    if(!recover_bypass_groups(d)){message("Invalid rack bypass membership.",true);return false;}
    if(!recoveryWritable_){message("Recovery is unreadable and preserved; choose New draft to archive it before replacing the draft.",true);return false;}
    auto old=document();
    if(old.graph!=d.graph||old.positions!=d.positions||old.groups!=d.groups){
        if(!storage_.savePrevious(old,error)){message("Cannot preserve current draft: "+error,true);return false;}
        // Commit the new recovery before changing editor state, so an interrupted
        // transition never loses both copies.
        if(!storage_.saveRecovery(d,error)){message("Cannot save replacement draft: "+error,true);return false;}
        rememberDraft();restoreDocument(d);lastSaved_=QJsonDocument(builder_document_json(d)).toJson(QJsonDocument::Compact);
        saveRecovery();previousDraft_->setEnabled(true);
    }
    return true;
}
QWidget* EffectBuilder::makeRackPanel(){
    auto* panel=new QWidget;auto* layout=new QVBoxLayout(panel);layout->setContentsMargins(3,3,3,3);
    auto* hint=new QLabel("Collapse racks to simplify the canvas. Bypass replaces the rack with its latency-aligned dry input after Apply. Removing or inserting nodes remaps rack bypass indices.");
    hint->setWordWrap(true);layout->addWidget(hint);
    rackGroups_=new QListWidget;rackGroups_->setObjectName("rackGroupList");layout->addWidget(rackGroups_,1);
    auto* row=new QHBoxLayout;auto* toggle=button("Collapse / expand","toggleRackGroup",panel);
    auto* all=button("Expand all","expandAllRacks",panel);row->addWidget(toggle,1);row->addWidget(all);layout->addLayout(row);
    auto* bypass=button("Bypass / enable rack","bypassRackGroup",panel);layout->addWidget(bypass);
    bypass->setToolTip("Toggle dry rack bypass in the draft; Apply changes audio. Requires a single input signal and output node with known latency.");
    auto* name=new QLineEdit;name->setObjectName("rackGroupName");name->setPlaceholderText("Rack name");name->setMaxLength(80);
    auto* rename=button("Rename","renameRackGroup",panel);auto* names=new QHBoxLayout;names->addWidget(name,1);names->addWidget(rename);layout->addLayout(names);
    auto* wrap=button("Group entire graph","groupEntireGraph",panel),*ungroup=button("Ungroup","ungroupRack",panel);
    auto* edit=new QHBoxLayout;edit->addWidget(wrap,1);edit->addWidget(ungroup);layout->addLayout(edit);
    auto index=[this]{auto* item=rackGroups_->currentItem();return item?item->data(Qt::UserRole).toInt():-1;};
    connect(rackGroups_,&QListWidget::currentItemChanged,this,[this,name,index]{int i=index();if(i>=0&&i<int(groups_.size()))name->setText(groups_[i].name);});
    connect(toggle,&QPushButton::clicked,this,[this,index]{toggleRackGroup(index());});
    connect(bypass,&QPushButton::clicked,this,[this,index]{
        int i=index();if(i<0||i>=int(groups_.size())){message("Select a rack first.",true);return;}
        auto next=draft_;auto active=next.value("bypass_racks").toArray();
        auto members=rack_members_json(groups_[i].members);
        bool enabling=false;
        for(int j=0;j<active.size();++j)if(active.at(j).toArray()==members){active.removeAt(j);enabling=true;break;}
        if(!enabling)active.append(members);
        if(active.isEmpty())next.remove("bypass_racks");else next["bypass_racks"]=active;
        if(!enabling){
            GraphSpec spec;std::vector<RackBypassPlan> plans;std::string error;
            if(!graph_json::parse(QJsonDocument(next).toJson(QJsonDocument::Compact).toStdString(),spec,error)||
               !resolve_rack_bypass(spec,plans,error)){message(QString::fromStdString(error),true);return;}
        }
        rememberDraft();draft_=std::move(next);redraw();inspect();
        message(enabling?"Rack enabled in draft. Apply to restore processing.":"Rack bypassed in draft. Apply for latency-aligned dry audio.");
    });
    connect(rackGroups_,&QListWidget::itemDoubleClicked,this,[this,index]{toggleRackGroup(index());});
    connect(all,&QPushButton::clicked,this,[this]{
        if(std::none_of(groups_.begin(),groups_.end(),[](auto& g){return g.collapsed;}))return;
        rememberDraft();for(auto& g:groups_)g.collapsed=false;redraw();inspect();message("All racks expanded. Audio unchanged.");
    });
    connect(rename,&QPushButton::clicked,this,[this,name,index]{
        int i=index();auto value=name->text().trimmed();
        if(i<0||i>=int(groups_.size())||value.isEmpty()||value.toUtf8().size()>160){message("Select a rack and enter a valid name.",true);return;}
        if(groups_[i].name==value)return;rememberDraft();groups_[i].name=value;redraw();inspect();
    });
    connect(wrap,&QPushButton::clicked,this,[this]{
        RackGroup group{"Graph rack",{},false};int count=int(draft_.value("nodes").toArray().size());
        for(int i=0;i<count;++i)group.members.push_back(i);
        auto next=groups_;next.push_back(group);
        if(!valid_rack_groups(next,count)){message("Graph is empty, already grouped, or exceeds rack limits.",true);return;}
        rememberDraft();groups_=std::move(next);redraw();inspect();message("Graph grouped. Audio unchanged.");
    });
    connect(ungroup,&QPushButton::clicked,this,[this,index]{
        int i=index();if(i<0||i>=int(groups_.size()))return;
        if(rack_bypassed(draft_,groups_[i])){message("Enable the rack before ungrouping.",true);return;}
        rememberDraft();groups_.erase(groups_.begin()+i);redraw();inspect();message("Rack ungrouped; effects retained.");
    });
    return panel;
}
void EffectBuilder::refreshRackGroups(){
    if(!rackGroups_)return;
    int selected=rackGroups_->currentItem()?rackGroups_->currentItem()->data(Qt::UserRole).toInt():-1;
    QSignalBlocker block(rackGroups_);rackGroups_->clear();
    std::function<void(int,int)> add=[&](int parent,int depth){
        for(int i=0;i<int(groups_.size());++i){
            const auto& g=groups_[i];int closest=-1;
            for(int j=0;j<int(groups_.size());++j)if(groups_[j].members.size()>g.members.size()&&
                std::includes(groups_[j].members.begin(),groups_[j].members.end(),g.members.begin(),g.members.end())&&
                (closest<0||groups_[j].members.size()<groups_[closest].members.size()))closest=j;
            if(closest!=parent)continue;
            auto* item=new QListWidgetItem(QString(depth*3,' ')+(g.collapsed?"▸ ":"▾ ")+g.name+
                QString(" · %1 effects").arg(g.members.size())+(rack_bypassed(draft_,g)?" · BYPASSED":""),rackGroups_);
            item->setData(Qt::UserRole,i);if(i==selected)rackGroups_->setCurrentItem(item);
            add(i,depth+1);
        }
    };
    add(-1,0);if(rackGroups_->currentRow()<0&&rackGroups_->count())rackGroups_->setCurrentRow(0);
    block.unblock();
    // Current item signals were blocked during reconstruction; update the rename field.
    if(auto* name=findChild<QLineEdit*>("rackGroupName")){
        auto* item=rackGroups_->currentItem();name->setText(item?groups_[item->data(Qt::UserRole).toInt()].name:QString());
    }
}
void EffectBuilder::toggleRackGroup(int index){
    if(index<0||index>=int(groups_.size()))return;
    rememberDraft();groups_[index].collapsed=!groups_[index].collapsed;
    redraw();inspect();message("Rack display changed. Audio unchanged.");
}
int EffectBuilder::visibleAnchor(int node)const{
    int i=builder_edit::collapsedGroup(groups_,node);
    return i<0?node:groups_[i].members.front();
}
QWidget* EffectBuilder::makePresetPanel(){
    auto* panel=new QWidget;auto* layout=new QVBoxLayout(panel);layout->setContentsMargins(3,3,3,3);layout->setSpacing(4);
    auto* recoveryRow=new QHBoxLayout;
    auto* fresh=button("New draft","newDraft",panel);previousDraft_=button("Restore previous","previousDraft",panel);
    recoveryRow->addWidget(fresh);recoveryRow->addWidget(previousDraft_);layout->addLayout(recoveryRow);
    recoveryStatus_=new QLabel("Draft autosave · local only");recoveryStatus_->setWordWrap(true);recoveryStatus_->setTextFormat(Qt::PlainText);layout->addWidget(recoveryStatus_);
    presets_=new QListWidget;presets_->setObjectName("presetList");presets_->setAlternatingRowColors(true);layout->addWidget(presets_,1);
    auto* row=new QHBoxLayout;
    presetName_=new QLineEdit;presetName_->setObjectName("presetName");presetName_->setPlaceholderText("Name a new preset");presetName_->setMaxLength(80);
    auto* save=button("Save as preset","savePreset",panel);row->addWidget(presetName_,1);row->addWidget(save);layout->addLayout(row);
    auto* buttons=new QHBoxLayout;auto* load=button("Load selected","loadPreset",panel),*refresh=button("Refresh","refreshPresets",panel);
    buttons->addWidget(load,1);buttons->addWidget(refresh);layout->addLayout(buttons);
    auto* racks=new QHBoxLayout;
    auto* appendRack=button("Append rack","appendRack",panel),*insertRack=button("Insert on cable","insertRack",panel);
    racks->addWidget(appendRack,1);racks->addWidget(insertRack,1);layout->addLayout(racks);
    auto* hint=new QLabel("Load replaces the draft. Append or Insert copies a preset's effects, controls and routes into the draft, then arranges the graph. Select a cable before opening Presets to insert. Undo restores the previous layout; Apply changes live audio.");hint->setWordWrap(true);layout->addWidget(hint);
    connect(fresh,&QPushButton::clicked,this,[this]{
        if(!recoveryWritable_){
            QString error;if(!storage_.archiveRecovery(error)){message(error,true);return;}
            recoveryWritable_=true;lastSaved_.clear();
        }
        if(replaceDocument({empty(),{}, {}})&&saveRecovery())message("New draft. Previous draft retained.");
    });
    connect(previousDraft_,&QPushButton::clicked,this,[this]{
        BuilderDocument d;QString error;if(!storage_.readPrevious(d,error)){message(error,true);return;}
        if(replaceDocument(d))message("Previous draft restored. Live filter unchanged.");
    });
    connect(refresh,&QPushButton::clicked,this,[this]{refreshPresets();});
    connect(save,&QPushButton::clicked,this,[this]{
        QString error;auto id=storage_.savePreset(presetName_->text(),document(),error);
        if(id.isEmpty()){message(error,true);return;}
        refreshPresets();for(int i=0;i<presets_->count();++i)if(presets_->item(i)->data(Qt::UserRole).toString()==id){presets_->setCurrentRow(i);break;}
        message("Saved a new local preset.");
    });
    auto readSelected=[this](BuilderDocument& d,QString& error){
        auto* item=presets_->currentItem();if(!item){error="Select a preset first.";return false;}
        return item->data(Qt::UserRole+1).toBool()?BuilderStorage::readGraph(item->data(Qt::UserRole).toString(),d,error):
            storage_.readPreset(item->data(Qt::UserRole).toString(),d,error);
    };
    auto addRack=[this,readSelected](bool onCable){
        int to=-2,row=-1;
        if(onCable){
            bool found=false;
            for(auto* item:scene_->selectedItems())if(item->data(1)=="cable"){
                if(found){message("Select exactly one cable.",true);return;}
                to=item->data(0).toInt();row=item->data(2).toInt();found=true;
            }
            if(!found){message("Select a cable on the canvas, then open Presets.",true);return;}
        }
        BuilderDocument rack;QString error;
        if(!readSelected(rack,error)){message(error,true);return;}
        if(rack.name.isEmpty())rack.name=presets_->currentItem()->text();
        auto next=document();
        if(!builder_edit::insertRack(next,rack,to,row,error)){message(error,true);return;}
        rememberDraft();restoreDocument(next);
        message("Rack copied into draft and arranged. Apply to process audio; Undo restores layout.");
    };
    connect(appendRack,&QPushButton::clicked,this,[addRack]{addRack(false);});
    connect(insertRack,&QPushButton::clicked,this,[addRack]{addRack(true);});
    auto loadSelected=[this]{
        auto* item=presets_->currentItem();if(!item){message("Select a preset first.",true);return;}
        BuilderDocument d;QString error;
        bool ok=item->data(Qt::UserRole+1).toBool()?BuilderStorage::readGraph(item->data(Qt::UserRole).toString(),d,error):
            storage_.readPreset(item->data(Qt::UserRole).toString(),d,error);
        if(!ok){message(error,true);return;}
        if(replaceDocument(d))message("Preset loaded into draft. Live filter unchanged.");
    };
    connect(load,&QPushButton::clicked,this,loadSelected);connect(presets_,&QListWidget::itemDoubleClicked,this,[loadSelected]{loadSelected();});
    return panel;
}
void EffectBuilder::refreshPresets(){
    presets_->clear();
    if(!bundledPath_.isEmpty())for(auto& f:QDir(bundledPath_).entryInfoList({"*.json"},QDir::Files|QDir::NoSymLinks,QDir::Name)){
        BuilderDocument d;QString error;if(!BuilderStorage::readGraph(f.absoluteFilePath(),d,error))continue;
        auto words=f.completeBaseName().split('-');
        for(auto& word:words)if(!word.isEmpty())word[0]=word[0].toUpper();
        auto* item=new QListWidgetItem(words.join(" ")+" · Bundled",presets_);
        auto controls=d.graph.value("controls").toArray();
        QStringList names;for(auto c:controls)names<<c.toObject().value("name").toString();
        item->setToolTip(QString("%1 effects · %2 modulation routes\n%3").arg(d.graph.value("nodes").toArray().size()).arg(d.graph.value("routes").toArray().size()).arg(names.join(" · ")));
        item->setData(Qt::UserRole,f.absoluteFilePath());item->setData(Qt::UserRole+1,true);
    }
    for(auto& p:storage_.presets()){
        auto* item=new QListWidgetItem(p.name+" · Local",presets_);item->setData(Qt::UserRole,p.id);item->setData(Qt::UserRole+1,false);
    }
}
void EffectBuilder::refreshAppliedStatus(){
    if(!appliedStatus_)return;
    using Ref=std::unique_ptr<obs_source_t,decltype(&obs_source_release)>;
    Ref target(find_target(target_),obs_source_release);
    QString text,detail;
    if(!target)text="No graph filter selected";
    else{
        calldata_t d{};calldata_init(&d);
        if(!proc_handler_call(obs_source_get_proc_handler(target.get()),"hyperdsp_graph_status_v1",&d)||!calldata_bool(&d,"available"))
            text="Accepted graph status unavailable · retrying";
        else{
            const bool has=calldata_bool(&d,"has_graph");
            const auto bytes=QJsonDocument(draft_).toJson(QJsonDocument::Compact);
            const bool rejected=!rejectedDraft_.isEmpty()&&bytes==rejectedDraft_&&target_->currentData().toStringList()==rejectedTarget_;
            if(rejected)text="Draft rejected";
            else if(has&&QJsonDocument::fromJson(calldata_string(&d,"accepted_graph")).object()==draft_)text="Draft matches accepted graph";
            else text="Draft not applied";
            if(!has)text+=" · No accepted graph";
            else{
                const auto latency=calldata_int(&d,"latency_samples"),rate=calldata_int(&d,"sample_rate");
                text+=QString(" · Accepted: %1 ms (%2 samples)").arg(rate>0?1000.*latency/rate:0.,0,'f',1).arg(latency);
                if(!calldata_bool(&d,"latency_known"))text+=" + unknown external delay";
                if(calldata_bool(&d,"saved_differs"))text+=" · Saved draft differs";
                if(!calldata_bool(&d,"enabled"))text+=" · Disabled";
                else if(!calldata_bool(&d,"format_matches"))text+=" · Audio format mismatch (bypass)";
                else if(!calldata_bool(&d,"audio_adopted"))text+=" · Awaiting audio adoption";
                else if(calldata_bool(&d,"crossfade_pending"))text+=" · Crossfade pending";
            }
            const char* error=calldata_string(&d,"last_error");
            if(error&&*error){text+=" · Filter error";detail=QString::fromUtf8(error)+"\n";}
            detail+="Accepted graph metadata, not a live signal or end-to-end latency measurement. Audio adoption refers to the structural graph; use Monitor for fresh audio.";
        }
        calldata_free(&d);
    }
    if(appliedStatus_->text()!=text)appliedStatus_->setText(text);
    appliedStatus_->setToolTip(detail);
}
void EffectBuilder::message(const QString& s,bool error){
    statusError_=error;status_->setText(error?"Error: "+s:s);refreshAppliedStatus();refreshTheme();
}
void EffectBuilder::scheduleThemeRefresh(){
    if(!status_||themeRefreshPending_)return;
    themeRefreshPending_=true;
    // Qt propagates palette/style changes to children after the parent event.
    // Coalesce that burst, then sample the final styled graph palette.
    QTimer::singleShot(0,this,[this]{themeRefreshPending_=false;refreshTheme();});
}
void EffectBuilder::changeEvent(QEvent* event){
    QWidget::changeEvent(event);
    const auto type=event->type();
    if(type==QEvent::PaletteChange||type==QEvent::ApplicationPaletteChange||type==QEvent::StyleChange||type==QEvent::EnabledChange||type==QEvent::ActivationChange||type==QEvent::FontChange)
        scheduleThemeRefresh();
}
void EffectBuilder::refreshTheme(){
    if(!status_)return;
    const GraphColors c(effectivePalette(graph_));
    // Use the native, polished control height as the density reference.
    // Bound canvas cards to the existing 110-unit row spacing; do not move
    // saved nodes or scale the user's view during a theme change.
    const int height=std::clamp(std::max(fitButton_->sizeHint().height(),graph_->fontMetrics().height())+12,36,86);
    const int port=std::clamp(graph_->style()->pixelMetric(QStyle::PM_SmallIconSize,nullptr,graph_)-4,10,18);
    const bool geometryChanged=height!=cardHeight_||port!=portSize_;
    cardHeight_=height;portSize_=port;
    graph_->setBackgroundBrush(c.base);
    for(auto* item:scene_->items()){
        auto role=item->data(1).toString();
        if(role=="node"||role=="rack"){
            auto* node=static_cast<QGraphicsPathItem*>(item);
            auto kind=item->data(3).toString();
            const auto width=node->path().boundingRect().width();
            if(geometryChanged){
                QPainterPath shape;shape.addRoundedRect(QRectF(0,0,width,cardHeight_),cardRadius,cardRadius);
                node->setPath(shape);
                for(auto* child:node->childItems()){
                    const auto childRole=child->data(1).toString();
                    if(childRole=="in"||childRole=="out")
                        static_cast<QGraphicsEllipseItem*>(child)->setRect((childRole=="out"?width:0)-portSize_/2.,(cardHeight_-portSize_)/2.,portSize_,portSize_);
                }
            }
            QColor fill=kind=="terminal"||kind=="rack"?c.terminal:kind=="ladspa"?c.external:c.native;
            node->setBrush(fill);
            node->setPen(QPen(readable(node->isSelected()?c.accent:c.outline,fill,c.text,3),node->isSelected()?2.5:1.0));
            for(auto* child:node->childItems())if(child->data(1).toString()=="label"){
                auto* label=static_cast<QGraphicsSimpleTextItem*>(child);
                auto font=graph_->font();
                // Keep the fixed-size card readable even with oversized host fonts.
                while(QFontMetricsF(font).height()>cardHeight_-12&&font.pointSizeF()>6)font.setPointSizeF(font.pointSizeF()-1);
                label->setFont(font);
                label->setText(QFontMetrics(font).elidedText(child->data(5).toString(),Qt::ElideRight,int(node->path().boundingRect().width())-20));
                label->setPos(10,(cardHeight_-label->boundingRect().height())/2);
                label->setBrush(readable(c.text,fill,c.text,4.5));
            }
        }else if(role=="in"||role=="out"){
            auto* port=static_cast<QGraphicsEllipseItem*>(item);port->setPen(QPen(readable(c.text,c.accent,c.base,3),1.2));port->setBrush(c.accent);
        }else if(role=="cable"||role=="rackCable"){
            auto* wire=static_cast<QGraphicsPathItem*>(item);
            bool inverted=item->data(3).toBool();wire->setPen(QPen(inverted?c.edge:c.accent,2,inverted?Qt::DashLine:Qt::SolidLine));
            wire->setData(4,c.text);
        }else if(role=="preview"){
            static_cast<QGraphicsPathItem*>(item)->setPen(QPen(c.accent,2,Qt::DashLine));
        }else if(role=="weight"||role=="rackWeight"){
            auto* label=static_cast<QGraphicsSimpleTextItem*>(item);label->setFont(graph_->font());label->setBrush(c.text);
        }
    }
    if(geometryChanged){
        updateWireGeometry();
        static_cast<Canvas*>(graph_)->refreshAnchor();
        scene_->setSceneRect(scene_->itemsBoundingRect().adjusted(-30,-30,30,30));
    }
    // Textual error status remains distinguishable even in monochrome themes.
    auto font=status_->font();font.setBold(statusError_);status_->setFont(font);
    graph_->viewport()->update();
    // Ordinary widgets repaint themselves on Qt palette/style events.
    // Explicitly invalidate only custom-painted plot surfaces.
    for(auto* child:findChildren<QWidget*>())if(child->property("hyperdspThemePlot").toBool())child->update();
}
void EffectBuilder::refreshTargets(){
    auto old=target_->currentData();std::vector<Target> targets;obs_enum_sources(collect_source,&targets);
    std::sort(targets.begin(),targets.end(),[](const auto& a,const auto& b){
        if(a.label!=b.label)return a.label.localeAwareCompare(b.label)<0;
        return a.filter<b.filter;
    });
    bool same=target_->count()==int(targets.size());
    for(int i=0;same&&i<target_->count();++i)
        same=target_->itemText(i)==targets[i].label&&target_->itemData(i).toStringList()==QStringList{targets[i].parent,targets[i].filter};
    if(same)return;
    {
        QSignalBlocker block(target_);
        target_->clear();for(auto& t:targets)target_->addItem(t.label,QStringList{t.parent,t.filter});
        int index=target_->findData(old);
        if(index>=0)target_->setCurrentIndex(index);
        else{
            if(old.isValid())requireExplicitTarget_=true;
            target_->setCurrentIndex(!requireExplicitTarget_&&targets.size()==1?0:-1);
        }
    }
    if(target_->currentData()!=old)emit target_->currentIndexChanged(target_->currentIndex());
    else updateRouteFlow();
}
bool EffectBuilder::selectFilter(obs_source* source){
    if(!source||obs_source_removed(source))return false;
    auto* parent=obs_filter_get_parent(source);
    if(!parent)return false;
    const QStringList ids{QString::fromUtf8(obs_source_get_uuid(parent)),QString::fromUtf8(obs_source_get_uuid(source))};
    disarmLiveEdit();
    refreshTargets();
    const auto index=target_->findData(ids);
    if(index<0){
        requireExplicitTarget_=true;target_->setCurrentIndex(-1);
        message("Graph filter is not attached to an available audio source.",true);return false;
    }
    target_->setCurrentIndex(index);
    message("Filter selected. Load target to edit its accepted graph, or Apply your current draft explicitly.");
    return true;
}
void EffectBuilder::attachGraph(const QString& parentId){
    using Ref=std::unique_ptr<obs_source_t,decltype(&obs_source_release)>;
    Ref parent(obs_get_source_by_uuid(parentId.toUtf8().constData()),obs_source_release);
    if(!parent||obs_source_removed(parent.get())||obs_source_get_type(parent.get())!=OBS_SOURCE_TYPE_INPUT||
        !(obs_source_get_output_flags(parent.get())&OBS_SOURCE_AUDIO)){
        message("Audio source is no longer available. Open Attach graph again.",true);return;
    }
    QString name="HyperDSP Graph";
    for(int i=2;;++i){
        Ref existing(obs_source_get_filter_by_name(parent.get(),name.toUtf8().constData()),obs_source_release);
        if(!existing)break;
        name="HyperDSP Graph "+QString::number(i);
    }
    // Default graph is unity with zero latency. Never instantiate the
    // authored draft or change existing filter settings during attachment.
    Ref filter(obs_source_create_private("hyperdsp_graph_filter",name.toUtf8().constData(),nullptr),obs_source_release);
    if(!filter){message("Could not create Graph filter.",true);return;}
    disarmLiveEdit();
    obs_source_filter_add(parent.get(),filter.get());
    const auto id=QString::fromUtf8(obs_source_get_uuid(filter.get()));
    refreshTargets();
    const auto index=target_->findData(QStringList{parentId,id});
    if(index<0){message("Could not find the attached Graph filter. Check OBS Filters.",true);return;}
    target_->setCurrentIndex(index);
    message("Empty Graph attached. Draft unchanged; Apply explicitly to process audio. Remove through OBS Filters if needed.");
}
QJsonArray EffectBuilder::inventory()const{
    obs_audio_info ai{};unsigned rate=48000,channels=2;
    if(obs_get_audio_info(&ai)){rate=ai.samples_per_sec;channels=get_audio_channels(ai.speakers);}
    QJsonArray out;
    auto entries=effect_library(read_catalog(),channels);
    append_graph_effects(entries,channels);
    append_clap_effects(entries,read_clap_catalog(),channels);
    append_lv2_effects(entries,read_lv2_catalog(),channels);
    for(auto& e:entries){
        auto* item=obs_data_create();obs_data_set_string(item,"id",e.id.c_str());obs_data_set_string(item,"name",e.name.c_str());
        obs_data_set_string(item,"category",e.category.c_str());obs_data_set_string(item,"format",e.format.c_str());
        obs_data_set_string(item,"maker",e.maker.c_str());obs_data_set_bool(item,"compatible",e.compatible);
        graph_metadata(item,e,rate);out.append(json(item));obs_data_release(item);
    }
    auto* gain=obs_data_create();auto* params=obs_data_array_create();
    obs_data_set_string(gain,"id","gain");obs_data_set_string(gain,"name","Gain / weighted sum");obs_data_set_string(gain,"category","Utility");obs_data_set_string(gain,"format","native");obs_data_set_bool(gain,"compatible",true);
    number_parameter(params,gain_key,"Gain",gain_min,gain_max,gain_step,0," dB");
    obs_data_set_array(gain,"parameters",params);obs_data_array_release(params);out.append(json(gain));obs_data_release(gain);
    return out;
}
void EffectBuilder::refreshLibrary(){
    library_->clear();
    for(auto value:inventory_){
        auto e=value.toObject();auto name=effectName(e),category=e.value("category").toString(),format=e.value("format").toString();
        if(!match_words((name+" "+category+" "+format+" "+e.value("maker").toString()+" "+e.value("id").toString()).toStdString(),search_->text().toStdString()))continue;
        auto* item=new QListWidgetItem(name+"  ·  "+category+" / "+format,library_);
        item->setData(Qt::UserRole,e.value("id").toString());item->setToolTip(e.value("id").toString());
        if(!e.value("compatible").toBool())item->setFlags(item->flags()&~Qt::ItemIsEnabled);
    }
}
QJsonObject EffectBuilder::metadata(const QString& id)const{
    for(auto e:inventory_)if(e.toObject().value("id").toString()==id)return e.toObject();
#ifdef HYPERDSP_FAUST_GRAPH
    if(id.startsWith("faust:")&&id.size()>6){
        const auto file=QFileInfo(id.mid(6)).fileName();
        return {{"id",id},{"name","Faust · "+(file.isEmpty()?id.mid(6):file)},{"category","External effects"},{"format","faust"},{"graph_supported",true}};
    }
#endif
#ifdef HYPERDSP_CSOUND_GRAPH
    if(id.startsWith("csound:")&&id.size()>7){
        const auto file=QFileInfo(id.mid(7)).fileName();
        return {{"id",id},{"name","Csound · "+(file.isEmpty()?id.mid(7):file)},{"category","External effects"},{"format","csound"},{"graph_supported",true}};
    }
#endif
    return {{"id",id},{"name",id}};
}
void EffectBuilder::setDraft(const QJsonObject& d){disarmLiveEdit();undoHistory_.clear();redoHistory_.clear();refreshHistory();draft_=d;positions_.clear();groups_.clear();BuilderDocument recovered{d,{}, {}};if(recover_bypass_groups(recovered))groups_=std::move(recovered.groups);{QSignalBlocker b(macros_);macros_->clear();}selected_=d.value("output").toInt(-1);redraw();inspect();fitCanvas();refreshAppliedStatus();}
void EffectBuilder::fitCanvas(){
    graph_->resetTransform();
    const auto bounds=scene_->sceneRect();
    const double factor=std::clamp(std::min(graph_->viewport()->width()/bounds.width(),graph_->viewport()->height()/bounds.height()),.35,1.2);
    graph_->scale(factor,factor);graph_->centerOn(bounds.center());
}
void EffectBuilder::redraw(){
    static_cast<Canvas*>(graph_)->cancel();
    QSignalBlocker block(scene_),outBlock(output_);
    scene_->clear();output_->clear();
    auto nodes=draft_.value("nodes").toArray();auto out=draft_.value("output").toInt(-1);
    int count=std::min<qsizetype>(nodes.size(),16);
    if(nodes.isEmpty())output_->addItem("Direct input",-1);
    if(builder_edit::collapsedGroup(groups_,selected_)>=0)selected_=-1;
    positions_.try_emplace(input_id,10,28);
    positions_.try_emplace(output_id,142+std::min(count,3)*188,28);
    for(int i=0;i<count;++i)positions_.try_emplace(i,142+(i%3)*188,28+(i/3)*110);
    auto card=[this](QString text,int id,int width,QString kind){
        const GraphColors c(effectivePalette(graph_));
        QPainterPath shape;shape.addRoundedRect(QRectF(0,0,width,cardHeight_),cardRadius,cardRadius);
        auto* box=new NodeItem(shape);scene_->addItem(box);
        box->setPen(QPen(c.outline));box->setBrush(kind=="terminal"?c.terminal:kind=="ladspa"?c.external:c.native);
        box->setData(0,id);box->setData(1,"node");box->setData(3,kind);box->setPos(positions_.at(id));box->setZValue(2);
        box->setToolTip(text+" · Drag to move");
        if(id>=0){box->setFlag(QGraphicsItem::ItemIsSelectable);box->setSelected(id==selected_);}
        auto* label=new QGraphicsSimpleTextItem(QFontMetrics(QApplication::font()).elidedText(text,Qt::ElideRight,width-20),box);
        label->setData(1,"label");label->setData(5,text);label->setBrush(c.text);label->setPos(10,16);
        for(bool outgoing:{false,true}){
            if((id==input_id&&!outgoing)||(id==output_id&&outgoing))continue;
            auto* port=new QGraphicsEllipseItem((outgoing?width:0)-portSize_/2.,(cardHeight_-portSize_)/2.,portSize_,portSize_,box);
            port->setData(0,id);port->setData(1,outgoing?"out":"in");
            port->setZValue(3);port->setPen(QPen(c.text,1.2));port->setBrush(c.accent);
            port->setToolTip(outgoing?"Drag to an input port":"Connect an output here");
            port->setAcceptHoverEvents(true);
        }
    };
    card("INPUT",input_id,100,"terminal");
    for(int i=0;i<count;++i){
        auto e=metadata(nodes[i].toObject().value("effect").toString());
        QString title=QString::number(i+1)+" · "+effectName(e);
        if(nodes[i].toObject().value("bypass").toBool(false)||std::any_of(groups_.begin(),groups_.end(),[&](const auto& g){return builder_edit::member(g,i)&&rack_bypassed(draft_,g);}))title="Bypassed · "+title;
        output_->addItem(title,i);
        if(builder_edit::collapsedGroup(groups_,i)<0)card(title,i,156,e.value("format").toString()=="native"?"native":"ladspa");
    }
    for(int i=0;i<int(groups_.size());++i){
        auto& g=groups_[i];
        if(!g.collapsed||builder_edit::collapsedGroup(groups_,g.members.front())!=i)continue;
        const GraphColors c(effectivePalette(graph_));
        QPainterPath shape;shape.addRoundedRect(QRectF(0,0,156,cardHeight_),cardRadius,cardRadius);
        auto* box=new NodeItem(shape);scene_->addItem(box);box->setPos(positions_.at(g.members.front()));box->setZValue(2);
        box->setData(0,i);box->setData(1,"rack");box->setData(3,"rack");
        box->setPen(QPen(c.outline));box->setBrush(c.terminal);
        auto title=QString("▸ %1 · %2").arg(g.name).arg(g.members.size())+(rack_bypassed(draft_,g)?" · BYPASSED":"");
        auto* label=new QGraphicsSimpleTextItem(title,box);label->setData(1,"label");label->setData(5,title);
        box->setToolTip(g.name+" · Double-click to expand. Connections are read-only while collapsed.");
        box->setAcceptedMouseButtons(Qt::NoButton);label->setAcceptedMouseButtons(Qt::NoButton);
    }
    card("OUTPUT",output_id,100,"terminal");
    output_->setCurrentIndex(output_->findData(out));
    redrawWires();refreshTheme();refreshMacros();refreshRackGroups();scene_->setSceneRect(scene_->itemsBoundingRect().adjusted(-30,-30,30,30));
    fitCanvas();
}
QPainterPath EffectBuilder::wirePath(int from,int to)const{
    from=visibleAnchor(from);to=visibleAnchor(to);
    auto a=positions_.at(from)+QPointF(from==input_id?100:156,cardHeight_/2.),
         b=positions_.at(to)+QPointF(0,cardHeight_/2.);
    double lane=std::max(a.y(),b.y())+std::max(48.,cardHeight_/2.+22.);
    for(auto& [id,pos]:positions_){
        if(visibleAnchor(id)==id&&id!=from&&id!=to&&pos.x()<std::max(a.x(),b.x())&&pos.x()+156>std::min(a.x(),b.x()))
            lane=std::max(lane,pos.y()+cardHeight_+22.);
    }
    return cablePath(a,b,lane);
}
void EffectBuilder::updateWireGeometry(){
    for(auto* item:scene_->items()){
        const auto role=item->data(1).toString();
        if(role!="cable"&&role!="weight"&&role!="rackCable"&&role!="rackWeight")continue;
        const auto path=wirePath(item->data(6).toInt(),item->data(0).toInt());
        if(role=="cable"||role=="rackCable")static_cast<QGraphicsPathItem*>(item)->setPath(path);
        else {
            auto midpoint=path.pointAtPercent(.5);
            item->setPos(midpoint.x()-item->boundingRect().width()/2,midpoint.y()+2);
        }
    }
}
void EffectBuilder::redrawWires(){
    QSignalBlocker block(scene_);
    for(auto* i:scene_->items())if(i->data(1).toString()=="cable"||i->data(1).toString()=="weight"||i->data(1).toString()=="rackCable"||i->data(1).toString()=="rackWeight")delete i;
    auto nodes=draft_.value("nodes").toArray();int count=std::min<qsizetype>(nodes.size(),16);
    auto draw=[this](int from,int to,int row,double weight){
        int fromGroup=builder_edit::collapsedGroup(groups_,from),toGroup=builder_edit::collapsedGroup(groups_,to);
        if(fromGroup>=0&&fromGroup==toGroup)return;
        const bool boundary=fromGroup>=0||toGroup>=0;
        auto path=wirePath(from,to);const GraphColors c(effectivePalette(graph_));const QColor color=weight<0?c.edge:c.accent;
        auto* item=new CableItem(path);item->setData(0,to);item->setData(1,boundary?"rackCable":"cable");item->setData(2,row);
        item->setData(3,weight<0);item->setData(4,c.text);item->setData(6,from);item->setPen(QPen(color,2,weight<0?Qt::DashLine:Qt::SolidLine));item->setZValue(0);item->setFlag(QGraphicsItem::ItemIsSelectable,!boundary);
        item->setToolTip(boundary?"Collapsed rack boundary · expand to edit":to>=0?"Select and Delete, or right-click to disconnect":"Drag another output to the Output port to reroute");
        scene_->addItem(item);
        if(std::abs(weight-1)>1e-6){
            auto* text=scene_->addSimpleText(QString::number(weight,'g',3)+"×");text->setData(1,boundary?"rackWeight":"weight");text->setData(0,to);text->setData(2,row);text->setData(6,from);text->setBrush(c.text);
            auto midpoint=path.pointAtPercent(.5);text->setPos(midpoint.x()-text->boundingRect().width()/2,midpoint.y()+2);
            text->setAcceptedMouseButtons(Qt::NoButton);
        }
    };
    for(int i=0;i<count;++i){
        auto inputs=nodes[i].toObject().value("inputs").toArray();
        for(int row=0;row<std::min<qsizetype>(inputs.size(),8);++row){
            auto e=inputs[row].toObject();int from=e.value("source").toInt(-3);
            if(from==input_id||(from>=0&&from<count))draw(from,i,row,e.value("weight").toDouble());
        }
    }
    int out=draft_.value("output").toInt(-3);
    if(out==input_id||(out>=0&&out<count))draw(out,output_id,-1,1);
}
void EffectBuilder::updateNodePosition(int id,QPointF pos){positions_[id]=pos;redrawWires();}
bool EffectBuilder::acceptsEdge(int from,int to,int ignoreRow)const{
    auto nodes=draft_.value("nodes").toArray();int count=nodes.size();
    if(count>16||to<0||to>=count||from<-1||from>=count||from==to)return false;
    auto inputs=nodes[to].toObject().value("inputs").toArray();
    for(int i=0;i<inputs.size();++i)if(i!=ignoreRow&&inputs[i].toObject().value("source").toInt(-3)==from)return false;
    std::set<int> visited;
    std::function<bool(int)> reaches=[&](int index){
        if(index==to)return true;
        if(index<0||index>=count||!visited.insert(index).second)return false;
        for(auto e:nodes[index].toObject().value("inputs").toArray())
            if(reaches(e.toObject().value("source").toInt(-3)))return true;
        return false;
    };
    return !reaches(from);
}
bool EffectBuilder::topologyEditable(){
    return true;
}
void EffectBuilder::connectPorts(int from,int to){
    if(!topologyEditable())return;
    auto nodes=draft_.value("nodes").toArray();
    if(to==output_id){
        if((from<0&&!nodes.isEmpty())||from<-1||from>=nodes.size()){message("Select an effect as output.",true);return;}
        if(draft_.value("output")==from)return;rememberDraft();draft_["output"]=from;redraw();message("Output rerouted in draft.");return;
    }
    if(!acceptsEdge(from,to)){message("Connection rejected: duplicate, cycle or invalid port.",true);return;}
    auto node=nodes[to].toObject();auto inputs=node.value("inputs").toArray();
    int total=0;for(auto n:nodes)total+=n.toObject().value("inputs").toArray().size();
    if(inputs.size()>=8||total>=32){message("Connection limit reached.",true);return;}
    inputs.append(QJsonObject{{"source",from},{"weight",1}});node["inputs"]=inputs;nodes[to]=node;rememberDraft();draft_["nodes"]=nodes;
    selected_=to;redraw();inspect();message("Cable connected in draft. Live filter unchanged.");
}
void EffectBuilder::disconnectCable(int to,int row){
    if(!topologyEditable())return;
    auto nodes=draft_.value("nodes").toArray();
    if(to<0||to>=nodes.size()){message("Reroute the output by dragging a new cable to it.",true);return;}
    auto node=nodes[to].toObject();auto inputs=node.value("inputs").toArray();
    if(row<0||row>=inputs.size())return;
    if(inputs.size()<=1){message("Connect another input before removing the last cable.",true);return;}
    inputs.removeAt(row);node["inputs"]=inputs;nodes[to]=node;rememberDraft();draft_["nodes"]=nodes;
    selected_=to;redraw();inspect();message("Cable disconnected in draft.");
}
void EffectBuilder::replaceNode(const QJsonObject& n,bool liveParameter){
    auto nodes=draft_.value("nodes").toArray();if(selected_<0||selected_>=nodes.size())return;
    if(nodes[selected_]==n)return;rememberDraft(liveParameter);nodes[selected_]=n;draft_["nodes"]=nodes;
    if(liveParameter&&!liveExpected_.isEmpty())liveEditTimer_.start();
}
void EffectBuilder::inspect(){
    while(parameters_->rowCount())parameters_->removeRow(0);
    edges_->clearContents();edges_->setRowCount(0);
    auto nodes=draft_.value("nodes").toArray();
    if(selected_<0||selected_>=nodes.size()){parameters_->addRow(new QLabel("Select a node to edit its parameters."));return;}
    auto n=nodes[selected_].toObject();auto meta=metadata(n.value("effect").toString());
    auto* heading=new QLabel(effectName(meta));heading->setTextFormat(Qt::PlainText);parameters_->addRow(heading);
    auto* bypass=new QCheckBox("Bypass (soft crossfade)");bypass->setObjectName("nodeSoftBypass");
    bypass->setChecked(n.value("bypass").toBool(false));
    bypass->setToolTip("Smoothly crossfade to dry pass-through without rebuilding the graph.");
    connect(bypass,&QCheckBox::toggled,this,[this](bool checked){
        auto nodes=draft_.value("nodes").toArray();if(selected_<0||selected_>=nodes.size())return;
        auto node=nodes[selected_].toObject();
        if(checked)node["bypass"]=true;else node.remove("bypass");
        replaceNode(node,true);redraw();
    });
    parameters_->addRow(bypass);
    const QString nodeEffect=n.value("effect").toString();
    if(nodeEffect.startsWith("faust:")||nodeEffect.startsWith("csound:")){
        auto* trust=new QCheckBox("Allow trusted local DSP code (not sandboxed)");
        trust->setObjectName("nodeTrustedScript");
        trust->setChecked(n.value("trusted").toBool(false));
        trust->setToolTip("Only enable for your own or reviewed scripts. Compilation and execution can consume resources or access local files.");
        connect(trust,&QCheckBox::toggled,this,[this](bool checked){
            auto nodes=draft_.value("nodes").toArray();if(selected_<0||selected_>=nodes.size())return;
            auto node=nodes[selected_].toObject();
            if(checked)node["trusted"]=true;else node.remove("trusted");
            replaceNode(node);message("Script trust changed in draft. Apply to use it.");
        });
        parameters_->addRow(trust);
    }
    auto params=n.value("params").toObject();
#if defined(HYPERDSP_FAUST_GRAPH) || defined(HYPERDSP_CSOUND_GRAPH)
    bool isScript=false;QString scriptPrefix,scriptFilter,scriptKind;
#ifdef HYPERDSP_FAUST_GRAPH
    if(nodeEffect.startsWith("faust:")){isScript=true;scriptPrefix="faust:";scriptFilter="Faust DSP (*.dsp);;All files (*)";scriptKind="Faust DSP";}
#endif
#ifdef HYPERDSP_CSOUND_GRAPH
    if(!isScript&&nodeEffect.startsWith("csound:")){isScript=true;scriptPrefix="csound:";scriptFilter="Csound CSD (*.csd);;All files (*)";scriptKind="Csound CSD";}
#endif
    if(isScript){
        auto* pathEdit=new QLineEdit(nodeEffect.mid(scriptPrefix.size()));pathEdit->setObjectName("scriptPath");pathEdit->setReadOnly(true);
        auto* browse=button("Browse…","browseScript",this);
        auto* pathRow=new QHBoxLayout;pathRow->addWidget(pathEdit,1);pathRow->addWidget(browse);
        parameters_->addRow(scriptKind,pathRow);
        connect(browse,&QPushButton::clicked,this,[this,scriptPrefix,scriptFilter,scriptKind]{
            auto nodes=draft_.value("nodes").toArray();if(selected_<0||selected_>=nodes.size())return;
            auto cur=nodes[selected_].toObject();
            const auto chosen=QFileDialog::getOpenFileName(this,"Select "+scriptKind+" script",cur.value("effect").toString().mid(scriptPrefix.size()),scriptFilter);
            if(chosen.isEmpty())return;
            builder_edit::replaceScriptIdentity(cur,scriptPrefix+chosen);
            replaceNode(cur);redraw();inspect();
        });
        auto* note=new QLabel("Control labels/names and ranges are validated on Validate/Apply. Live parameters stay draft-only until compiled control metadata is exposed.");
        note->setWordWrap(true);parameters_->addRow(note);
        for(auto it=params.begin();it!=params.end();++it){
            if(!it.value().isDouble())continue;
            const QString key=it.key();
            auto* spin=new QDoubleSpinBox;spin->setObjectName("param_"+key);spin->setDecimals(4);spin->setRange(-1e6,1e6);spin->setSingleStep(.01);spin->setValue(it.value().toDouble());
            connect(spin,&QDoubleSpinBox::valueChanged,this,[this,key](double v){
                auto nodes=draft_.value("nodes").toArray();if(selected_<0||selected_>=nodes.size())return;
                auto cur=nodes[selected_].toObject();auto p=cur.value("params").toObject();p[key]=v;cur["params"]=p;replaceNode(cur,false);
            });
            auto* rm=button("−","removeScriptParam",this);rm->setObjectName("removeScriptParam_"+key);
            connect(rm,&QPushButton::clicked,this,[this,key]{
                auto nodes=draft_.value("nodes").toArray();if(selected_<0||selected_>=nodes.size())return;
                auto cur=nodes[selected_].toObject();auto p=cur.value("params").toObject();p.remove(key);cur["params"]=p;replaceNode(cur,false);inspect();
            });
            auto* row=new QHBoxLayout;row->addWidget(spin,1);row->addWidget(rm);
            parameters_->addRow(key,row);
        }
        auto* newKey=new QLineEdit;newKey->setObjectName("scriptParamKey");newKey->setPlaceholderText("Control name");
        auto* newVal=new QDoubleSpinBox;newVal->setObjectName("scriptParamValue");newVal->setDecimals(4);newVal->setRange(-1e6,1e6);newVal->setSingleStep(.01);
        auto* addP=button("+ Param","addScriptParam",this);
        connect(addP,&QPushButton::clicked,this,[this,newKey,newVal]{
            const QString key=newKey->text().trimmed();
            if(key.isEmpty()){message("Enter a control label/name.",true);return;}
            auto nodes=draft_.value("nodes").toArray();if(selected_<0||selected_>=nodes.size())return;
            auto cur=nodes[selected_].toObject();auto p=cur.value("params").toObject();p[key]=newVal->value();cur["params"]=p;replaceNode(cur,false);inspect();
        });
        auto* addRow=new QHBoxLayout;addRow->addWidget(newKey,1);addRow->addWidget(newVal);addRow->addWidget(addP);
        parameters_->addRow("Add override",addRow);
    }
#endif
    const bool frozen=n.contains("clap_state");
    if(n.value("effect").toString().startsWith("clap:")){
        auto* native=button("Open native plugin editor","clapNativeEffectEditor",this);parameters_->addRow(native);
        native->setToolTip("Open a separate draft instance and capture its native state. Running audio is unchanged until Apply.");
#ifdef __linux__
        native->setEnabled(!findChild<QObject*>("clapNativeEditorJob"));
        connect(native,&QPushButton::clicked,this,[this,native]{
            if(findChild<QObject*>("clapNativeEditorJob"))return;
            auto before=draft_;int index=selected_;auto nodes=before.value("nodes").toArray();
            if(index<0||index>=nodes.size())return;
            auto n=nodes[index].toObject();ClapState state;
            if(n.contains("clap_state")){
                state=decode_clap_state(n.value("clap_state").toString().toStdString());
                if(!state){message("Invalid native snapshot.",true);return;}
            }
            auto* job=new ui::ClapEditorJob(this,graph_clap_state_limit,[this,before,index](ClapState captured,QString error){
                if(draft_!=before||selected_!=index){inspect();message("Draft changed; native edit discarded.",true);return;}
                if(!captured){inspect();message(error,true);return;}
                auto nodes=before.value("nodes").toArray();auto n=nodes[index].toObject();
                n["clap_state"]=QString::fromStdString(encode_clap_state(*captured));n["params"]=QJsonObject{};
                nodes[index]=n;auto candidate=before;candidate["nodes"]=nodes;
                if(QJsonDocument(candidate).toJson(QJsonDocument::Compact).size()>65536){inspect();message("Native state exceeds graph limit.",true);return;}
                replaceNode(n);inspect();message("Native editor state captured. Apply to use it.");
            });
            QString error;
            if(!job->start(n.value("effect").toString().toStdString(),n.value("params").toObject(),state,false,error)){delete job;message(error,true);return;}
            native->setEnabled(false);message("Native editor open in a separate process.");
        });
#else
        native->setEnabled(false);
#endif
        if(frozen){
            auto* note=new QLabel("Native snapshot · "+QString::number(n.value("clap_state").toString().size()/2)+" bytes. Macros still apply; clear snapshot to edit base parameters.");
            note->setWordWrap(true);parameters_->addRow(note);
            auto* clear=button("Clear snapshot (reset defaults)","clearClapEffectState",this);
            parameters_->addRow(clear);
            connect(clear,&QPushButton::clicked,this,[this]{
                auto nodes=draft_.value("nodes").toArray();if(selected_<0||selected_>=nodes.size())return;
                auto n=nodes[selected_].toObject();n.remove("clap_state");n["params"]=QJsonObject{};
                replaceNode(n);inspect();message("Native snapshot cleared; Apply to reset the effect.");
            });
        }else{
            auto* capture=button("Capture native snapshot","captureClapEffectState",this);
            capture->setToolTip("Capture the selected draft's base parameter values in a separate CLAP instance. Does not capture the running filter or macro modulation. 24 KiB per node, 64 KiB total graph JSON.");
            parameters_->addRow(capture);
#ifdef __linux__
            capture->setEnabled(!findChild<QTimer*>("clapEffectCaptureTimer"));
            connect(capture,&QPushButton::clicked,this,[this,capture]{
                if(!ui::ui_futures_accepting())return;
                if(findChild<QTimer*>("clapEffectCaptureTimer"))return;
                obs_audio_info ai{};
                if(!obs_get_audio_info(&ai)){message("OBS audio format unavailable",true);return;}
                auto before=draft_;int index=selected_;
                auto nodes=before.value("nodes").toArray();
                if(index<0||index>=nodes.size())return;
                auto n=nodes[index].toObject();Parameters params;
                auto values=n.value("params").toObject();
                for(auto it=values.begin();it!=values.end();++it){
                    if(!it.value().isDouble()){message("Invalid effect parameter",true);return;}
                    params.emplace(it.key().toStdString(),it.value().toDouble());
                }
                using Result=std::pair<ClapState,std::string>;
                std::shared_ptr<std::shared_future<Result>> future;
                try{
                    future=std::make_shared<std::shared_future<Result>>(std::async(std::launch::async,
                        [id=n.value("effect").toString().toStdString(),params=std::move(params),rate=ai.samples_per_sec,channels=get_audio_channels(ai.speakers)]{
                            Result result;
                            capture_clap_effect_state(id,params,rate,channels,clap_effect_allowlist(),result.first,result.second);
                            return result;
                        }));
                    ui::retain_ui_future(*future);
                }catch(const std::exception& e){message(QString::fromUtf8(e.what()),true);return;}
                auto* timer=new QTimer(this);timer->setObjectName("clapEffectCaptureTimer");
                capture->setEnabled(false);message("Capturing a separate draft effect instance…");
                connect(timer,&QTimer::timeout,this,[this,timer,future,before,index]() mutable{
                    if(future->wait_for(std::chrono::seconds(0))!=std::future_status::ready)return;
                    timer->stop();timer->setObjectName("");timer->deleteLater();
                    Result result;
                    try{result=future->get();}catch(const std::exception& e){result.second=e.what();}
                    future.reset();
                    if(draft_!=before||selected_!=index){inspect();message("Draft changed; snapshot discarded.",true);return;}
                    if(!result.first){inspect();message(QString::fromStdString(result.second),true);return;}
                    auto nodes=before.value("nodes").toArray();auto n=nodes[index].toObject();
                    n["clap_state"]=QString::fromStdString(encode_clap_state(*result.first));n["params"]=QJsonObject{};
                    nodes[index]=n;auto candidate=before;candidate["nodes"]=nodes;
                    if(QJsonDocument(candidate).toJson(QJsonDocument::Compact).size()>65536){
                        inspect();message("Snapshot would exceed the 64 KiB graph limit.",true);return;
                    }
                    replaceNode(n);inspect();message("Native snapshot captured in draft. Apply to use it.");
                });
                timer->start(40);
            });
#else
            capture->setEnabled(false);
#endif
        }
    }
    if(n.value("effect").toString().startsWith("lv2:")){
        if(n.contains("lv2_state")){
            auto* note=new QLabel("LV2 snapshot · "+QString::number(n.value("lv2_state").toString().size()/2)+" bytes. Numeric controls and macros remain editable.");
            note->setWordWrap(true);parameters_->addRow(note);
            auto* clear=button("Clear LV2 snapshot","clearLv2EffectState",this);parameters_->addRow(clear);
            connect(clear,&QPushButton::clicked,this,[this]{
                auto nodes=draft_.value("nodes").toArray();if(selected_<0||selected_>=nodes.size())return;
                auto n=nodes[selected_].toObject();n.remove("lv2_state");
                replaceNode(n);inspect();message("LV2 snapshot cleared; numeric settings retained.");
            });
        }else if(meta.value("state_interface").toBool()){
            auto* capture=button("Capture LV2 snapshot","captureLv2EffectState",this);parameters_->addRow(capture);
            capture->setToolTip("Capture bounded self-contained plugin properties from a separate draft instance, not the running filter. File-backed state is unsupported.");
#ifdef __linux__
            capture->setEnabled(!findChild<QTimer*>("lv2EffectCaptureTimer"));
            connect(capture,&QPushButton::clicked,this,[this,capture]{
                if(!ui::ui_futures_accepting())return;
                if(findChild<QTimer*>("lv2EffectCaptureTimer"))return;
                obs_audio_info ai{};if(!obs_get_audio_info(&ai)){message("OBS audio format unavailable",true);return;}
                auto before=draft_;int index=selected_;auto nodes=before.value("nodes").toArray();
                if(index<0||index>=nodes.size())return;
                auto n=nodes[index].toObject();Parameters params;
                auto values=n.value("params").toObject();
                for(auto it=values.begin();it!=values.end();++it){
                    if(!it.value().isDouble()){message("Invalid LV2 parameter",true);return;}
                    params.emplace(it.key().toStdString(),it.value().toDouble());
                }
                using Result=std::pair<Lv2State,std::string>;
                std::shared_ptr<std::shared_future<Result>> future;
                try{
                    future=std::make_shared<std::shared_future<Result>>(std::async(std::launch::async,
                        [id=n.value("effect").toString().toStdString(),params=std::move(params),rate=ai.samples_per_sec,channels=get_audio_channels(ai.speakers)]{
                            Result result;capture_lv2_effect_state(id,params,rate,channels,lv2_effect_allowlist(),result.first,result.second);return result;
                        }));
                    ui::retain_ui_future(*future);
                }catch(const std::exception& e){message(QString::fromUtf8(e.what()),true);return;}
                auto* timer=new QTimer(this);timer->setObjectName("lv2EffectCaptureTimer");
                capture->setEnabled(false);message("Capturing separate LV2 draft instance…");
                connect(timer,&QTimer::timeout,this,[this,timer,future,before,index]() mutable{
                    if(future->wait_for(std::chrono::seconds(0))!=std::future_status::ready)return;
                    timer->stop();timer->setObjectName("");timer->deleteLater();
                    Result result;try{result=future->get();}catch(const std::exception& e){result.second=e.what();}future.reset();
                    if(draft_!=before||selected_!=index){inspect();message("Draft changed; snapshot discarded.",true);return;}
                    if(!result.first){inspect();message(QString::fromStdString(result.second),true);return;}
                    auto nodes=before.value("nodes").toArray();auto n=nodes[index].toObject();
                    n["lv2_state"]=QString::fromStdString(encode_clap_state(*result.first));nodes[index]=n;
                    auto candidate=before;candidate["nodes"]=nodes;
                    if(QJsonDocument(candidate).toJson(QJsonDocument::Compact).size()>65536){inspect();message("Snapshot exceeds graph limit.",true);return;}
                    replaceNode(n);inspect();message("LV2 snapshot captured in draft. Apply to use it.");
                });
                timer->start(40);
            });
#else
            capture->setEnabled(false);
#endif
        }
    }
    if(!frozen)for(auto value:meta.value("parameters").toArray()){
        auto p=value.toObject();auto key=p.value("key").toString(),label=p.value("name").toString();
        const bool liveParameter=(meta.value("format")=="native"||meta.value("format")=="ladspa")&&p.value("type")=="number"&&p.value("bindable").toBool();
        auto set=[this,key,liveParameter](double v){auto nodes=draft_.value("nodes").toArray();if(selected_<0||selected_>=nodes.size())return;auto n=nodes[selected_].toObject();auto params=n.value("params").toObject();params[key]=v;n["params"]=params;replaceNode(n,liveParameter);};
        auto initial=params.value(key).toDouble(p.value("default").toDouble());
        if(p.value("type")=="choice"){
            auto* choice=new QComboBox;choice->setObjectName("param_"+key);
            for(auto c:p.value("choices").toArray()){double v=c.toObject().value("value").toDouble();choice->addItem(c.toObject().value("label").toString(QString::number(v)),v);}
            choice->setCurrentIndex(choice->findData(initial));
            connect(choice,&QComboBox::currentIndexChanged,this,[choice,set]{if(choice->currentIndex()>=0)set(choice->currentData().toDouble());});parameters_->addRow(label,choice);
        }else{
            auto* spin=new QDoubleSpinBox;spin->setObjectName("param_"+key);spin->setDecimals(4);
            const double scale=p.value("display_scale").toDouble(1);
            const double step=p.value("step").toDouble()*scale;
            spin->setDecimals(scale!=1?6:std::clamp(int(std::ceil(-std::log10(std::max(.0001,step)))),0,4));
            spin->setRange(p.value("min").toDouble()*scale,p.value("max").toDouble()*scale);spin->setSingleStep(std::max(.0001,step));spin->setSuffix(p.value("unit").toString());spin->setValue(initial*scale);
            if(scale!=1)spin->setToolTip("Displayed at the current sample rate; saved as a sample-rate multiple.");
            connect(spin,&QDoubleSpinBox::valueChanged,this,[set,scale](double v){set(v/scale);});parameters_->addRow(label,spin);
        }
    }
    auto inputs=n.value("inputs").toArray();edges_->setRowCount(std::min<qsizetype>(inputs.size(),8));
    for(int row=0;row<edges_->rowCount();++row){
        auto e=inputs[row].toObject();auto* from=new QComboBox;if(e.value("source").toInt(-3)==-1||acceptsEdge(-1,selected_,row))from->addItem("Input",-1);
        for(int i=0;i<std::min<qsizetype>(nodes.size(),16);++i)if(i==e.value("source").toInt(-3)||acceptsEdge(i,selected_,row))from->addItem(QString::number(i+1)+" · "+effectName(metadata(nodes[i].toObject().value("effect").toString())),i);
        from->setCurrentIndex(from->findData(e.value("source").toInt(-2)));
        auto* weight=new QDoubleSpinBox;weight->setRange(-4,4);weight->setSingleStep(.1);weight->setValue(e.value("weight").toDouble());
        auto change=[this,row,from,weight]{
            if(!topologyEditable())return;
            auto nodes=draft_.value("nodes").toArray();if(selected_<0||selected_>=nodes.size()||from->currentIndex()<0)return;
            auto n=nodes[selected_].toObject();auto inputs=n.value("inputs").toArray();if(row>=inputs.size())return;
            const int previous=inputs[row].toObject().value("source").toInt(-3),next=from->currentData().toInt();
            if(next!=previous&&!acceptsEdge(next,selected_,row)){
                QSignalBlocker block(from);from->setCurrentIndex(from->findData(previous));
                message("Connection rejected: duplicate or cycle.",true);return;
            }
            inputs[row]=QJsonObject{{"source",next},{"weight",weight->value()}};
            n["inputs"]=inputs;replaceNode(n);redraw();
        };
        connect(from,&QComboBox::currentIndexChanged,this,change);connect(weight,&QDoubleSpinBox::valueChanged,this,change);
        edges_->setCellWidget(row,0,from);edges_->setCellWidget(row,1,weight);
    }
}
QJsonObject EffectBuilder::bindingMetadata(int node,const QString& key)const{
    auto nodes=draft_.value("nodes").toArray();
    if(node<0||node>=nodes.size())return {};
    for(auto value:metadata(nodes[node].toObject().value("effect").toString()).value("parameters").toArray()){
        auto p=value.toObject();
        if(p.value("key").toString()==key&&p.value("type")=="number"&&p.value("bindable").toBool(false))return p;
    }
    return {};
}
void EffectBuilder::refreshMacros(){
    if(!macros_)return;
    auto old=macros_->currentData().toString();
    auto controls=draft_.value("controls").toArray();
    {QSignalBlocker block(macros_);macros_->clear();
        for(int i=0;i<std::min<qsizetype>(controls.size(),8);++i){
            auto c=controls[i].toObject();macros_->addItem(c.value("name").toString(),c.value("id").toString());
        }
        int index=macros_->findData(old);if(index>=0)macros_->setCurrentIndex(index);
    }
    inspectMacro();refreshRoutes();
}
void EffectBuilder::changeMacro(const QString& key,const QJsonValue& value){
    auto controls=draft_.value("controls").toArray();int index=macros_->currentIndex();
    if(index<0||index>=controls.size())return;
    auto c=controls[index].toObject();if(c.value(key)==value)return;rememberDraft();c[key]=value;controls[index]=c;draft_["controls"]=controls;
    updateRouteFlow();
}
void EffectBuilder::inspectMacro(){
    const QSignalBlocker blockName(macroName_),blockDefault(macroDefault_),blockTargets(macroTarget_);
    auto controls=draft_.value("controls").toArray();int index=macros_->currentIndex();
    bool active=index>=0&&index<controls.size();
    macroName_->setEnabled(active);macroDefault_->setEnabled(active);removeMacro_->setEnabled(active);
    addMacro_->setEnabled(controls.size()<8);
    macroBindings_->clearContents();macroBindings_->setRowCount(0);macroTarget_->clear();
    addBinding_->setEnabled(false);removeBinding_->setEnabled(false);
    macroName_->clear();macroDefault_->setValue(0);
    if(!active)return;
    auto c=controls[index].toObject();macroName_->setText(c.value("name").toString());macroDefault_->setValue(c.value("default").toDouble());
    auto bindings=c.value("bindings").toArray();auto nodes=draft_.value("nodes").toArray();
    macroBindings_->setRowCount(std::min<qsizetype>(bindings.size(),16));
    for(int row=0;row<macroBindings_->rowCount();++row){
        auto b=bindings[row].toObject();int node=b.value("node").toInt(-1);auto key=b.value("parameter").toString();
        auto p=bindingMetadata(node,key);
        auto* label=new QTableWidgetItem(QString::number(node+1)+" · "+p.value("name").toString(key));
        label->setFlags(label->flags()&~Qt::ItemIsEditable);macroBindings_->setItem(row,0,label);
        for(int col=1;col<3;++col){
            auto field=col==1?QString("low"):QString("high");auto* spin=new QDoubleSpinBox;
            const double scale=p.value("display_scale").toDouble(1);
            const auto step=p.value("step").toDouble(.01)*scale;
            spin->setDecimals(scale!=1?6:std::clamp(int(std::ceil(-std::log10(std::max(.000001,step)))),2,6));
            spin->setRange(p.value("min").toDouble(-1e9)*scale,p.value("max").toDouble(1e9)*scale);
            spin->setSingleStep(std::max(.000001,step));spin->setSuffix(p.value("unit").toString());
            spin->setValue(b.value(field).toDouble()*scale);spin->setEnabled(!p.isEmpty());
            connect(spin,&QDoubleSpinBox::valueChanged,this,[this,row,field,scale](double v){
                auto controls=draft_.value("controls").toArray();int i=macros_->currentIndex();
                if(i<0||i>=controls.size())return;auto bindings=controls[i].toObject().value("bindings").toArray();
                if(row>=bindings.size())return;auto b=bindings[row].toObject();b[field]=v/scale;bindings[row]=b;
                changeMacro("bindings",bindings);
            });
            macroBindings_->setCellWidget(row,col,spin);
        }
    }
    std::set<std::pair<int,QString>> used;int total=0;
    for(auto control:controls)for(auto binding:control.toObject().value("bindings").toArray()){
        auto b=binding.toObject();used.emplace(b.value("node").toInt(-1),b.value("parameter").toString());++total;
    }
    for(int node=0;node<std::min<qsizetype>(nodes.size(),16);++node){
        auto meta=metadata(nodes[node].toObject().value("effect").toString());
        for(auto value:meta.value("parameters").toArray()){
            auto p=value.toObject();auto key=p.value("key").toString();
            if(p.value("type")!="number"||!p.value("bindable").toBool()||used.contains({node,key}))continue;
            macroTarget_->addItem(QString::number(node+1)+" · "+effectName(meta)+" / "+p.value("name").toString(),QStringList{QString::number(node),key});
        }
    }
    addBinding_->setEnabled(macroTarget_->count()>0&&bindings.size()<16&&total<32);
    removeBinding_->setEnabled(!bindings.isEmpty());
}
void EffectBuilder::addMacro(){
    auto controls=draft_.value("controls").toArray();if(controls.size()>=8)return;
    // New IDs are never recycled into unrelated saved scene control values.
    auto id=QString("c_")+QUuid::createUuid().toString(QUuid::Id128).left(30);
    controls.append(QJsonObject{{"id",id},{"name",QString("Control %1").arg(controls.size()+1)},{"default",.5},{"bindings",QJsonArray{}}});
    rememberDraft();draft_["controls"]=controls;refreshMacros();macros_->setCurrentIndex(macros_->findData(id));
    message("Control added to draft. Bind at least one parameter before Apply.");
}
void EffectBuilder::removeMacro(){
    auto controls=draft_.value("controls").toArray();int i=macros_->currentIndex();if(i<0||i>=controls.size())return;
    auto id=controls[i].toObject().value("id");
    for(auto route:draft_.value("routes").toArray())if(route.toObject().value("control")==id){
        message("This control has a modulation route. Remove the route in Modulation first.",true);return;
    }
    controls.removeAt(i);rememberDraft();draft_["controls"]=controls;refreshMacros();message("Control removed from draft.");
}
void EffectBuilder::addBinding(){
    if(!addBinding_->isEnabled())return;
    auto target=macroTarget_->currentData().toStringList();if(target.size()!=2)return;
    int node=target[0].toInt();auto key=target[1];auto p=bindingMetadata(node,key);if(p.isEmpty())return;
    auto controls=draft_.value("controls").toArray();int i=macros_->currentIndex();if(i<0||i>=controls.size())return;
    auto bindings=controls[i].toObject().value("bindings").toArray();
    bindings.append(QJsonObject{{"node",node},{"parameter",key},{"low",p.value("min")},{"high",p.value("max")}});
    changeMacro("bindings",bindings);inspectMacro();message("Binding added. Edit its endpoints to set the control response.");
}
void EffectBuilder::removeBinding(){
    auto controls=draft_.value("controls").toArray();int i=macros_->currentIndex();if(i<0||i>=controls.size())return;
    auto bindings=controls[i].toObject().value("bindings").toArray();int row=macroBindings_->currentRow();
    if(row<0||row>=bindings.size())return;bindings.removeAt(row);changeMacro("bindings",bindings);inspectMacro();
}
namespace {
constexpr const char* routeSources[]={"","LFO","Input envelope","Bass energy","Mid energy","Treble energy",
    "Sound category / pitch","Sight motion energy","Sight hand X","Sight hand Y","Sight pinch closeness","Sidechain audio peak","Audience participation (Synapse)","Music · beat","Music · accent","Music · vocal phrase","Music · lyric emphasis","Music · chorus power","Music · breakdown relief","Music · transition fill","Music · silence tension"};
QString routeSourceName(int id){return id>=1&&id<=hyperdsp::music_source_last?QString::fromUtf8(routeSources[id]):QString("Unknown source (%1)").arg(id);}
int channelDomain(int source){return source==6?6:source==7?7:source>=8&&source<=10?8:source==11?11:0;}
}
QWidget* EffectBuilder::makeRoutePanel(){
    auto* panel=new QWidget;auto* layout=new QVBoxLayout(panel);layout->setContentsMargins(3,3,3,3);layout->setSpacing(4);
    auto* row=new QHBoxLayout;routeList_=new QComboBox;routeList_->setObjectName("routeList");
    routeList_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);routeList_->setMinimumContentsLength(12);
    addRoute_=button("+ Route","addRoute",panel);removeRoute_=button("Remove","removeRoute",panel);
    row->addWidget(routeList_,1);row->addWidget(addRoute_);row->addWidget(removeRoute_);layout->addLayout(row);
    addSidechainRoute_=button("+ Sidechain","addSidechainRoute",panel);
    addSidechainRoute_->setToolTip("Choose which audio controls an existing exposed control. No changes to live audio until Apply.");
    auto* shortcuts=new QHBoxLayout;
    addDucking_=button("Lower volume when…","addDucking",panel);
    addDucking_->setToolTip("Append an editable gain stage driven by another audio source. Existing nodes and routes are preserved.");
    shortcuts->addWidget(addDucking_,1);shortcuts->addWidget(addSidechainRoute_,1);
    layout->addLayout(shortcuts);
    auto* scroll=new QScrollArea;scroll->setWidgetResizable(true);scroll->setFrameShape(QFrame::NoFrame);
    auto* content=new QWidget;routeForm_=new QVBoxLayout(content);routeForm_->setContentsMargins(4,3,4,3);routeForm_->setSpacing(4);
    auto field=[&](const char* label,QWidget* widget){
        auto* line=new QWidget;auto* row=new QHBoxLayout(line);row->setContentsMargins(0,0,0,0);
        auto* text=new QLabel(label);text->setMinimumWidth(100);text->setBuddy(widget);
        row->addWidget(text);row->addWidget(widget,1);routeForm_->addWidget(line);routeRows_[widget]=line;
    };
    auto combo=[&](const char* id,const char* label){
        auto* c=new QComboBox;c->setObjectName(id);c->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);c->setMinimumContentsLength(12);
        field(label,c);return c;
    };
    auto spin=[&](const char* id,const char* label,double lo,double hi,double step,int decimals,const char* suffix=""){
        auto* s=new QDoubleSpinBox;s->setObjectName(id);s->setDecimals(decimals);s->setRange(lo,hi);s->setSingleStep(step);s->setSuffix(suffix);
        field(label,s);return s;
    };
    routeFlow_=new QLabel;routeFlow_->setObjectName("routeFlow");
    routeFlow_->setTextFormat(Qt::PlainText);routeFlow_->setWordWrap(true);
    routeFlow_->setProperty("class","frame-notice");
    routeFlow_->setFrameShape(QFrame::StyledPanel);
    // Colorway's existing notice selector supplies its own padding and radius.
    // Other themes still provide a native styled frame.
    auto flowFont=routeFlow_->font();flowFont.setBold(true);routeFlow_->setFont(flowFont);
    routeForm_->addWidget(routeFlow_);
    routeDirection_=new QLabel;routeDirection_->setObjectName("routeDirection");
    routeDirection_->setTextFormat(Qt::PlainText);routeDirection_->setWordWrap(true);
    routeSource_=combo("routeSource","Driven by");
    for(int i=1;i<=hyperdsp::music_source_last;++i)routeSource_->addItem(routeSourceName(i),i);
    routeChannel_=combo("routeChannel","Controlling input");
    refreshChannels_=button("Refresh inputs","refreshRouteChannels",panel);routeForm_->addWidget(refreshChannels_);routeRows_[refreshChannels_]=refreshChannels_;
    routeTarget_=combo("routeTarget","Changes control");
    routeDuckingDepth_=spin("routeDuckingDepth","Gain reduction range",0,24,.5,1," dB");
    routeDuckingDepth_->setToolTip("Gain at macro zero is minus this value; gain at macro one is 0 dB. Actual reduction also depends on the input peak, base and amount.");
    routeAmount_=spin("routeAmount","Amount",-1,1,.05,3);
    routeAmount_->setToolTip("Signed contribution to the normalized macro. Added to its manual base, then clamped to 0–1.");
    routeShape_=combo("routeShape","Waveform");
    for(const auto* shape:{"Sine","Triangle","Square","Saw","Custom formula"})routeShape_->addItem(shape,routeShape_->count());
    routeFormula_=new QLineEdit;routeFormula_->setObjectName("routeFormula");
    routeFormula_->setMaxLength(256);routeFormula_->setPlaceholderText("sin(2*pi*p)");
    routeFormula_->setToolTip("p is cycle phase (0–1). Formula is sampled into 256 points, clamped to ±1. Invalid formulas prevent Apply; the accepted graph remains active.");
    field("Formula",routeFormula_);
    routeWaveform_=new FormulaPreview;routeWaveform_->setObjectName("routeWaveform");field("Cycle",routeWaveform_);
    routeRate_=spin("routeRate","Rate",.05,20,.05,2," Hz");
    routeAttack_=spin("routeAttack","Attack",1,200,1,1," ms");
    routeRelease_=spin("routeRelease","Release",10,2000,10,1," ms");
    routeSensitivity_=spin("routeSensitivity","Band sensitivity",-24,24,.1,1," dB");
    routeCategory_=new QLineEdit;routeCategory_->setObjectName("routeCategory");routeCategory_->setPlaceholderText("Exact label, e.g. Speech");routeCategory_->setMaxLength(256);
    field("Sound metric",routeCategory_);routeForm_->addWidget(routeDirection_);routeForm_->addStretch(1);
    scroll->setWidget(content);layout->addWidget(scroll,1);
    auto* hint=new QLabel("Routes add to exposed controls. Missing external signals fall back to the manual value. Apply to activate.");
    hint->setWordWrap(true);layout->addWidget(hint);
    connect(routeList_,&QComboBox::currentIndexChanged,this,[this]{inspectRoute();});
    connect(addRoute_,&QPushButton::clicked,this,[this]{addRoute();});
    connect(addSidechainRoute_,&QPushButton::clicked,this,[this]{addRoute(11);});
    connect(addDucking_,&QPushButton::clicked,this,[this]{addDucking();});
    connect(routeDuckingDepth_,&QDoubleSpinBox::valueChanged,this,[this](double v){changeDuckingDepth(v);});
    connect(target_,&QComboBox::currentIndexChanged,this,[this]{updateRouteFlow();});
    connect(removeRoute_,&QPushButton::clicked,this,[this]{removeRoute();});
    connect(refreshChannels_,&QPushButton::clicked,this,[this]{refreshRouteChannels();});
    connect(routeSource_,&QComboBox::currentIndexChanged,this,[this]{
        int i=routeList_->currentIndex();auto routes=draft_.value("routes").toArray();
        if(i<0||i>=routes.size()||routeSource_->currentIndex()<0)return;
        auto r=routes[i].toObject();int old=r.value("source").toInt(),next=routeSource_->currentData().toInt();
        if(channelDomain(old)!=channelDomain(next)){r.remove("channel");r.remove("category");}
        if(old==next)return;rememberDraft();r["source"]=next;routes[i]=r;draft_["routes"]=routes;refreshRoutes();
    });
    connect(routeTarget_,&QComboBox::currentIndexChanged,this,[this]{
        if(routeTarget_->currentIndex()>=0){changeRoute("control",routeTarget_->currentData().toString());refreshRoutes();}
    });
    connect(routeShape_,&QComboBox::currentIndexChanged,this,[this]{
        int i=routeList_->currentIndex();auto routes=draft_.value("routes").toArray();
        if(i<0||i>=routes.size()||routeShape_->currentIndex()<0)return;
        auto r=routes[i].toObject();int shape=routeShape_->currentData().toInt();
        if(r.value("shape").toInt()==shape)return;
        rememberDraft();r["shape"]=shape;
        if(shape==formula_wave_shape&&!r.contains("formula"))r["formula"]="sin(2*pi*p)";
        routes[i]=r;draft_["routes"]=routes;inspectRoute();
    });
    connect(routeFormula_,&QLineEdit::textChanged,this,[this](const QString& value){changeRoute("formula",value);updateRouteWaveform();});
    connect(routeChannel_,&QComboBox::currentIndexChanged,this,[this]{if(routeChannel_->currentIndex()>=0)changeRoute("channel",routeChannel_->currentData().toString());});
    connect(routeCategory_,&QLineEdit::textChanged,this,[this](const QString& value){changeRoute("category",value);});
    for(auto [widget,key]:std::initializer_list<std::pair<QDoubleSpinBox*,const char*>>{
        {routeAmount_,"amount"},{routeRate_,"rate"},{routeAttack_,"attack"},{routeRelease_,"release"},{routeSensitivity_,"sensitivity"}})
        connect(widget,&QDoubleSpinBox::valueChanged,this,[this,key](double v){changeRoute(key,v);});
    return panel;
}
void EffectBuilder::refreshRoutes(){
    if(!routeList_)return;
    auto routes=draft_.value("routes").toArray(),controls=draft_.value("controls").toArray();
    int old=routeList_->currentIndex();
    {QSignalBlocker block(routeList_);routeList_->clear();
        for(int i=0;i<routes.size();++i){
            routeList_->addItem(QString::number(i+1)+" · "+routeLabel(routes[i].toObject()));
        }
        if(!routes.isEmpty())routeList_->setCurrentIndex(std::clamp(old,0,int(routes.size())-1));
    }
    addRoute_->setEnabled(routes.size()<modulation_slots&&!controls.isEmpty());
    addSidechainRoute_->setEnabled(addRoute_->isEnabled());
    addDucking_->setEnabled(canAddDucking());
    addDucking_->setToolTip(canAddDucking()?"Append a gain stage, control and sidechain route without replacing your draft.":"Needs room for one node, edge, control, binding and route, and a valid output.");
    addRoute_->setToolTip(controls.isEmpty()?"Create an exposed control first.":routes.size()>=modulation_slots?"All four modulation slots are in use.":"Add a modulation route to an exposed control.");
    inspectRoute();
}
void EffectBuilder::inspectRoute(){
    int i=routeList_->currentIndex();auto routes=draft_.value("routes").toArray();bool active=i>=0&&i<routes.size();
    removeRoute_->setEnabled(active);
    const QSignalBlocker a(routeSource_),b(routeTarget_),c(routeAmount_),d(routeShape_),e(routeRate_),f(routeAttack_),g(routeRelease_),h(routeSensitivity_),j(routeCategory_),k(routeFormula_);
    auto r=active?routes[i].toObject():QJsonObject{};
    int source=r.value("source").toInt();
    routeSource_->setCurrentIndex(routeSource_->findData(source));routeTarget_->clear();
    auto id=r.value("control").toString();
    for(auto v:draft_.value("controls").toArray()){auto c=v.toObject();routeTarget_->addItem(c.value("name").toString(),c.value("id").toString());}
    if(!id.isEmpty()&&routeTarget_->findData(id)<0)routeTarget_->addItem("Missing saved control",id);
    routeTarget_->setCurrentIndex(routeTarget_->findData(id));
    routeAmount_->setValue(r.value("amount").toDouble());routeShape_->setCurrentIndex(routeShape_->findData(r.value("shape").toInt()));
    routeRate_->setValue(r.value("rate").toDouble(1));routeAttack_->setValue(r.value("attack").toDouble(10));
    routeRelease_->setValue(r.value("release").toDouble(100));routeSensitivity_->setValue(r.value("sensitivity").toDouble());
    routeCategory_->setText(r.value("category").toString());
    routeFormula_->setText(r.value("formula").toString());
    updateRouteWaveform();
    for(QWidget* w:std::initializer_list<QWidget*>{routeSource_,routeTarget_,routeAmount_})w->setEnabled(active);
    auto show=[this](QWidget* field,bool visible){
        routeRows_.at(field)->setVisible(visible);
    };
    show(routeShape_,active&&source==1);show(routeRate_,active&&source==1);
    show(routeAttack_,active&&((source>=2&&source<=5)||(source>=11&&source<=hyperdsp::music_source_last)));
    show(routeRelease_,active&&((source>=2&&source<=5)||(source>=11&&source<=hyperdsp::music_source_last)));
    const int duck=active?duckingControl(r):-1;
    show(routeDuckingDepth_,duck>=0);
    if(duck>=0){
        QSignalBlocker block(routeDuckingDepth_);
        routeDuckingDepth_->setValue(-draft_.value("controls").toArray()[duck].toObject().value("bindings").toArray()[0].toObject().value("low").toDouble());
    }
    routeAttack_->setToolTip(source>=11?"Time to ramp to a higher signal.":"Detector attack time constant.");
    routeRelease_->setToolTip(source>=11?"Time to ramp to a lower signal (including expiry).":"Detector release time constant.");
    show(routeSensitivity_,active&&source>=3&&source<=5);
    show(routeChannel_,active&&channelDomain(source)!=0);show(refreshChannels_,active&&channelDomain(source)!=0);
    show(routeCategory_,active&&source==6);
    routeForm_->invalidate();routeForm_->activate();
    if(routeList_->isVisible())refreshRouteChannels();
    updateRouteFlow();
}
void EffectBuilder::updateRouteWaveform(){
    const auto routes=draft_.value("routes").toArray();int i=routeList_->currentIndex();
    const auto r=i>=0&&i<routes.size()?routes[i].toObject():QJsonObject{};
    const bool custom=r.value("source").toInt()==1&&r.value("shape").toInt()==formula_wave_shape;
    routeRows_.at(routeFormula_)->setVisible(custom);
    routeRows_.at(routeWaveform_)->setVisible(custom);
    if(custom)static_cast<FormulaPreview*>(routeWaveform_)->setCurve(compile_formula_curve(routeFormula_->text().toStdString()));
}
void EffectBuilder::refreshRouteChannels(){
    const QSignalBlocker block(routeChannel_);routeChannel_->clear();
    auto routes=draft_.value("routes").toArray();int i=routeList_->currentIndex();if(i<0||i>=routes.size())return;
    auto r=routes[i].toObject();int source=r.value("source").toInt();
    if(!channelDomain(source))return;
    auto saved=r.value("channel").toString();auto bytes=saved.toUtf8();
    auto* props=obs_properties_create();auto* prop=obs_properties_add_list(props,"channel","Channel",OBS_COMBO_TYPE_LIST,OBS_COMBO_FORMAT_STRING);
    if(source==11)audio_source_choices(prop,bytes.constData());else if(source==6)sound_channel_choices(prop,bytes.constData());else sight_channel_choices(prop,bytes.constData(),source);
    for(size_t n=0;n<obs_property_list_item_count(prop);++n){
        routeChannel_->addItem(QString::fromUtf8(obs_property_list_item_name(prop,n)),QString::fromUtf8(obs_property_list_item_string(prop,n)));
        if(obs_property_list_item_disabled(prop,n))if(auto* m=qobject_cast<QStandardItemModel*>(routeChannel_->model()))m->item(int(n))->setEnabled(false);
    }
    obs_properties_destroy(props);routeChannel_->setCurrentIndex(routeChannel_->findData(saved));
    updateRouteFlow();
}
void EffectBuilder::changeRoute(const QString& key,const QJsonValue& value){
    int i=routeList_->currentIndex();auto routes=draft_.value("routes").toArray();if(i<0||i>=routes.size())return;
    auto r=routes[i].toObject();if(r.value(key)==value)return;rememberDraft();r[key]=value;routes[i]=r;draft_["routes"]=routes;
    updateRouteFlow();
}
QString EffectBuilder::routeLabel(const QJsonObject& r)const{
    const int source=r.value("source").toInt();
    QString from=routeSourceName(source),name="Missing control";
    if(source==11){
        const auto channel=r.value("channel").toString();
        from="Choose controlling audio";
        if(!channel.isEmpty()){
            auto bytes=channel.toUtf8();
            auto* ref=obs_get_source_by_uuid(bytes.constData());
            from=ref&&!obs_source_removed(ref)&&obs_source_get_type(ref)==OBS_SOURCE_TYPE_INPUT&&
                (obs_source_get_output_flags(ref)&OBS_SOURCE_AUDIO)?QString::fromUtf8(obs_source_get_name(ref)):QString("Unavailable audio source");
            if(ref)obs_source_release(ref);
        }
    }
    for(const auto& c:draft_.value("controls").toArray())
        if(c.toObject().value("id")==r.value("control")){name=c.toObject().value("name").toString();break;}
    return from+" → "+name;
}
void EffectBuilder::updateRouteFlow(){
    if(!routeFlow_||!routeDirection_)return;
    auto routes=draft_.value("routes").toArray();const int i=routeList_->currentIndex();
    const bool valid=i>=0&&i<routes.size();
    routeFlow_->setVisible(valid);routeDirection_->setVisible(valid);
    if(!valid)return;
    const auto r=routes[i].toObject();
    const auto label=routeLabel(r);
    {QSignalBlocker block(routeList_);routeList_->setItemText(i,QString::number(i+1)+" · "+label);}
    const bool side=r.value("source").toInt()==11;
    routeFlow_->setText(label+(target_->currentIndex()>=0?"\nOn "+target_->currentText():"\nNo effect target selected"));
    const double amount=r.value("amount").toDouble();
    QString detail;
    if(side){
        detail=amount==0?"No modulation (amount is zero).":amount<0?"Louder controlling audio decreases the macro.":"Louder controlling audio increases the macro.";
        for(const auto& c:draft_.value("controls").toArray()){
            auto control=c.toObject();if(control.value("id")!=r.value("control"))continue;
            const double base=std::clamp(control.value("default").toDouble(),0.,1.);
            const double loud=std::clamp(base+amount,0.,1.);
            const auto nodes=draft_.value("nodes").toArray();
            detail+="\nQuiet → loud, this route alone at draft default:";
            for(const auto& item:control.value("bindings").toArray()){
                auto binding=item.toObject();const int node=binding.value("node").toInt(-1);
                const auto key=binding.value("parameter").toString();
                const auto meta=bindingMetadata(node,key);
                const auto parameter=meta.value("name").toString(key);
                const auto unit=meta.value("unit").toString();
                const double low=binding.value("low").toDouble(),high=binding.value("high").toDouble();
                const double quietValue=low+(high-low)*base,loudValue=low+(high-low)*loud;
                const double delta=loudValue-quietValue;
                const auto nodeName=node>=0&&node<nodes.size()?metadata(nodes[node].toObject().value("effect").toString()).value("name").toString():QString("Missing node");
                detail+="\n"+QString::number(node+1)+" · "+nodeName+" / "+parameter+
                    ": "+QString::number(quietValue,'g',4)+unit+" → "+QString::number(loudValue,'g',4)+unit+
                    " ("+(delta>0?"increases":delta<0?"decreases":"unchanged")+")";
            }
            break;
        }
        detail+="\nIllustration, not a live meter. Other routes, manual values and smoothing affect the result. Apply to activate.";
    }else detail="Signed amount changes the control before its parameter bindings. Apply to activate.";
    routeDirection_->setText(detail);
}
bool EffectBuilder::canAddDucking()const{
    const auto nodes=draft_.value("nodes").toArray(),controls=draft_.value("controls").toArray(),routes=draft_.value("routes").toArray();
    const auto output=draft_.value("output").toInt(-2);
    if(draft_.value("schema").toInt()!=1||!draft_.value("nodes").isArray()||
       nodes.size()>=16||controls.size()>=8||routes.size()>=modulation_slots||
       (nodes.isEmpty()?output!=-1:output<0||output>=nodes.size()))return false;
    qsizetype edges=0,bindings=0;
    for(const auto& n:nodes)edges+=n.toObject().value("inputs").toArray().size();
    for(const auto& c:controls)bindings+=c.toObject().value("bindings").toArray().size();
    return edges<32&&bindings<32;
}
void EffectBuilder::addDucking(){
    if(!canAddDucking())return;
    auto nodes=draft_.value("nodes").toArray(),controls=draft_.value("controls").toArray(),routes=draft_.value("routes").toArray();
    const int previous=draft_.value("output").toInt(-1),node=int(nodes.size());
    const auto id=QString("c_")+QUuid::createUuid().toString(QUuid::Id128).left(30);
    nodes.append(QJsonObject{{"effect","gain"},{"params",QJsonObject{{"gain_db",0}}},
        {"inputs",QJsonArray{QJsonObject{{"source",previous},{"weight",1}}}}});
    controls.append(QJsonObject{{"id",id},{"name","Ducking volume"},{"default",1},
        {"bindings",QJsonArray{QJsonObject{{"node",node},{"parameter","gain_db"},{"low",-12},{"high",0}}}}});
    routes.append(QJsonObject{{"control",id},{"source",11},{"amount",-1},{"attack",20},{"release",350}});
    rememberDraft();draft_["nodes"]=nodes;draft_["output"]=node;draft_["controls"]=controls;draft_["routes"]=routes;
    selected_=node;
    // Move only the output if its current position conflicts with the new node.
    const QPointF defaultNew(142+(node%3)*188,28+(node/3)*110);
    if(positions_.contains(output_id)&&positions_[output_id]==defaultNew)
        positions_[output_id]=QPointF(142+std::min(node+1,3)*188,28);
    redraw();inspect();macros_->setCurrentIndex(macros_->findData(id));
    routeList_->setCurrentIndex(routes.size()-1);
    message("Choose controlling audio. Adjust reduction, attack and release, then Apply. Existing draft retained.");
}
int EffectBuilder::duckingControl(const QJsonObject& route)const{
    if(route.value("source").toInt()!=11)return -1;
    const auto controls=draft_.value("controls").toArray(),nodes=draft_.value("nodes").toArray();
    for(int i=0;i<controls.size();++i){
        const auto c=controls[i].toObject();if(c.value("id")!=route.value("control"))continue;
        const auto bindings=c.value("bindings").toArray();
        if(bindings.size()!=1)return -1;
        const auto b=bindings[0].toObject();const int node=b.value("node").toInt(-1);
        const double lo=b.value("low").toDouble(1);
        return node>=0&&node<nodes.size()&&nodes[node].toObject().value("effect")=="gain"&&
            b.value("parameter")=="gain_db"&&b.value("high").toDouble(1)==0&&lo>=-24&&lo<=0?i:-1;
    }
    return -1;
}
void EffectBuilder::changeDuckingDepth(double depth){
    const auto routes=draft_.value("routes").toArray();const int route=routeList_->currentIndex();
    if(route<0||route>=routes.size())return;
    const int index=duckingControl(routes[route].toObject());if(index<0)return;
    auto controls=draft_.value("controls").toArray();auto c=controls[index].toObject();
    auto bindings=c.value("bindings").toArray();auto b=bindings[0].toObject();if(b.value("low")==-depth)return;rememberDraft();b["low"]=-depth;
    bindings[0]=b;c["bindings"]=bindings;controls[index]=c;draft_["controls"]=controls;
    inspectMacro();updateRouteFlow();
}
void EffectBuilder::addRoute(int source){
    auto routes=draft_.value("routes").toArray(),controls=draft_.value("controls").toArray();
    if(routes.size()>=modulation_slots||controls.isEmpty())return;
    auto id=macros_->currentData().toString();if(id.isEmpty())id=controls[0].toObject().value("id").toString();
    routes.append(QJsonObject{{"control",id},{"source",source},{"amount",source==11?-.5:.25},{"rate",1},{"shape",0}});
    rememberDraft();draft_["routes"]=routes;refreshRoutes();routeList_->setCurrentIndex(routes.size()-1);message(source==11?"Choose controlling audio and the affected control. Apply when ready.":"Modulation route added to draft.");
}
void EffectBuilder::removeRoute(){
    int i=routeList_->currentIndex();auto routes=draft_.value("routes").toArray();if(i<0||i>=routes.size())return;
    routes.removeAt(i);rememberDraft();draft_["routes"]=routes;refreshRoutes();message("Modulation route removed from draft.");
}
void EffectBuilder::addNode(){
    if(!topologyEditable())return;
    auto* item=library_->currentItem();if(!item||!(item->flags()&Qt::ItemIsEnabled))return;
    auto nodes=draft_.value("nodes").toArray();if(nodes.size()>=16){message("16-node limit.",true);return;}
    QString effectId=item->data(Qt::UserRole).toString();
#ifdef HYPERDSP_FAUST_GRAPH
    if(effectId=="faust:"){
        const auto path=QFileDialog::getOpenFileName(this,"Select Faust DSP script",{},"Faust DSP (*.dsp);;All files (*)");
        if(path.isEmpty())return;
        effectId="faust:"+path;
    }
#endif
#ifdef HYPERDSP_CSOUND_GRAPH
    if(effectId=="csound:"){
        const auto path=QFileDialog::getOpenFileName(this,"Select Csound CSD script",{},"Csound CSD (*.csd);;All files (*)");
        if(path.isEmpty())return;
        effectId="csound:"+path;
    }
#endif
    int previous=draft_.value("output").toInt(-1);
    nodes.append(QJsonObject{{"effect",effectId},{"params",QJsonObject{}},{"inputs",QJsonArray{QJsonObject{{"source",previous},{"weight",1}}}}});
    rememberDraft();selected_=nodes.size()-1;
    const QPointF defaultNew(142+(selected_%3)*188,28+(selected_/3)*110);
    if(positions_.contains(output_id)&&positions_[output_id]==defaultNew)
        positions_[output_id]=QPointF(142+std::min<int>(nodes.size(),3)*188,28);
    draft_["nodes"]=nodes;draft_["output"]=selected_;redraw();inspect();message("Draft updated. Live filter unchanged.");
}
void EffectBuilder::addEdge(){
    if(!topologyEditable())return;
    auto nodes=draft_.value("nodes").toArray();if(selected_<0||selected_>=nodes.size())return;
    auto n=nodes[selected_].toObject();auto inputs=n.value("inputs").toArray();if(inputs.size()>=8){message("Eight inputs per node.",true);return;}
    // Choose the first valid source instead of inserting a duplicate.
    for(int from=-1;from<nodes.size();++from)if(acceptsEdge(from,selected_)){
        int total=0;for(auto node:nodes)total+=node.toObject().value("inputs").toArray().size();
        if(total>=32){message("Connection limit reached.",true);return;}
        inputs.append(QJsonObject{{"source",from},{"weight",.5}});n["inputs"]=inputs;replaceNode(n);redraw();inspect();return;
    }
    message("No additional acyclic input available.",true);
}
void EffectBuilder::removeEdge(){
    auto nodes=draft_.value("nodes").toArray();if(selected_<0||selected_>=nodes.size())return;
    auto n=nodes[selected_].toObject();auto inputs=n.value("inputs").toArray();int row=edges_->currentRow();
    if(row>=0)disconnectCable(selected_,row);
}
void EffectBuilder::removeNode(){
    if(!topologyEditable())return;
    auto next=document();QString error;
    if(selected_<0)return;
    const int removed=selected_;
    if(!builder_edit::eraseNode(next,removed,error)){message(error.isEmpty()?"Select a valid node.":error,true);return;}
    rememberDraft();draft_=std::move(next.graph);positions_=std::move(next.positions);groups_=std::move(next.groups);
    selected_=draft_.value("output").toInt(-1);
    redraw();inspect();message("Node removed and cables bypassed. Unused bindings/routes removed. Undo restores the draft.");
}
void EffectBuilder::loadTarget(){
    auto* target=find_target(target_);if(!target){message("Select an existing HyperDSP Graph filter.",true);return;}
    auto* settings=obs_source_get_settings(target);auto doc=QJsonDocument::fromJson(obs_data_get_string(settings,"graph_json"));obs_data_release(settings);obs_source_release(target);
    if(!doc.isObject()){message("Target contains invalid JSON. Restore it from filter properties first.",true);return;}
    if(replaceDocument({doc.object(),{}, {}}))message("Loaded target draft. Live filter unchanged.");
}
void EffectBuilder::apply(bool validateOnly){
    const bool resume=!validateOnly&&(resumeLiveAfterApply_||!liveExpected_.isEmpty());
    const auto targetIdentity=target_->currentData();
    if(!validateOnly)disarmLiveEdit();
    auto* target=find_target(target_);if(!target){message("Select an existing HyperDSP Graph filter.",true);return;}
    auto bytes=QJsonDocument(draft_).toJson(QJsonDocument::Compact);
    calldata_t data;calldata_init(&data);calldata_set_string(&data,"graph",bytes.constData());calldata_set_bool(&data,"validate_only",validateOnly);
    bool called=proc_handler_call(obs_source_get_proc_handler(target),"hyperdsp_graph_apply_v1",&data);
    bool ok=called&&calldata_bool(&data,"ok");
    if(ok){rejectedDraft_.clear();rejectedTarget_.clear();}
    else if(!validateOnly){rejectedDraft_=bytes;rejectedTarget_=target_->currentData().toStringList();}
    const char* status=nullptr;calldata_get_string(&data,"status",&status);
    const QString result=status?QString::fromUtf8(status):"Graph transaction unavailable.";
    calldata_free(&data);obs_source_release(target);
    message(result,!ok);
    if(ok&&resume&&target_->currentData()==targetIdentity){
        // The same read-only patch admission check as an explicit arm.
        // Pending fades or other incompatibility leave the mode off.
        armLiveEdit(true);
        if(!liveExpected_.isEmpty())message(result+" · Live parameters resumed.");
        else message(result+" · Live parameters remain off; "+status_->text());
    }
}
namespace {
QPointer<EffectBuilder> dock;
bool registered=false;
void frontend_event(enum obs_frontend_event event,void*){
    if(event==OBS_FRONTEND_EVENT_FINISHED_LOADING&&!dock&&qobject_cast<QApplication*>(QCoreApplication::instance())){
        auto* widget=new EffectBuilder;
        if(obs_frontend_add_dock_by_id("hyperdsp.effect_builder","HyperDSP Effect Builder",widget)){
            dock=widget;blog(LOG_INFO,"[HyperDSP] Effect Builder dock registered");
        }else {blog(LOG_WARNING,"[HyperDSP] Effect Builder dock registration rejected");delete widget;}
    }else if(event==OBS_FRONTEND_EVENT_THEME_CHANGED&&dock){
        QTimer::singleShot(0,dock.data(),[]{if(dock)dock->refreshTheme();});
    }else if(event==OBS_FRONTEND_EVENT_EXIT){
        ui::stop_ui_futures();close_filter_analysis();if(!dock)return;
        obs_frontend_remove_dock("hyperdsp.effect_builder");if(dock)delete dock.data();dock=nullptr;
    }
}
}
bool show_effect_builder(obs_source* source){
    auto* app=qobject_cast<QApplication*>(QCoreApplication::instance());
    if(!source||!app||QThread::currentThread()!=app->thread()||!dock)return false;
    const bool selected=dock->selectFilter(source);
    for(auto* w=dock->parentWidget();w;w=w->parentWidget())if(auto* host=qobject_cast<QDockWidget*>(w)){
        host->show();host->raise();host->activateWindow();break;
    }
    dock->show();dock->raise();
    return selected;
}
void show_filter_analysis(obs_source_t* source){
    auto* app=qobject_cast<QApplication*>(QCoreApplication::instance());
    if(!source||!app||QThread::currentThread()!=app->thread())return;
    std::erase_if(filterDialogs,[](const auto& dialog){return dialog.isNull();});
    for(auto& dialog:filterDialogs)if(dialog&&dialog->matches(source)){dialog->show();dialog->raise();dialog->activateWindow();return;}
    auto* parent=QApplication::activeWindow();
    // A different analysis window must not own this one.
    if(parent&&parent->objectName()=="hyperdspFilterAnalysis")parent=nullptr;
    auto* dialog=new FilterAnalysisDialog(source,parent);
    filterDialogs.emplace_back(dialog);dialog->show();
}
void close_filter_analysis(){
    for(auto& dialog:filterDialogs)if(dialog)delete dialog.data();
    filterDialogs.clear();
}
void register_effect_builder(){
    if(registered||!qobject_cast<QApplication*>(QCoreApplication::instance())||!obs_frontend_get_main_window())return;
    obs_frontend_add_event_callback(frontend_event,nullptr);registered=true;blog(LOG_INFO,"[HyperDSP] Effect Builder dock deferred to frontend startup");
}
void unregister_effect_builder(){
    close_filter_analysis();
    if(registered){obs_frontend_remove_event_callback(frontend_event,nullptr);registered=false;}
    if(dock){obs_frontend_remove_dock("hyperdsp.effect_builder");if(dock)delete dock.data();dock=nullptr;}
}
}
