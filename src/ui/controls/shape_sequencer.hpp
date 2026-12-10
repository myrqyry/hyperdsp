#pragma once
#include "framework/dsp/song_shape.hpp"
#include <QWidget>
#include <QPainter>
#include <QMouseEvent>
#include <QKeyEvent>
#include <QFocusEvent>
#include <QHideEvent>
#include <QBoxLayout>
#include <QFormLayout>
#include <QComboBox>
#include <QSpinBox>
#include <QCheckBox>
#include <QPushButton>
#include <QLabel>
#include <QSignalBlocker>
#include <functional>

namespace hyperdsp::ui {
class ShapeCanvas final:public QWidget {
    ShapeSketches* sketches_=nullptr;
    unsigned track_=0;
    int drag_=-1,playhead_=-1,selectedVertex_=-1;
    bool translate_=false;
    QPointF origin_;
    std::vector<ShapePoint> before_;
    std::optional<ShapeRow> preview_;
    std::function<void()> changed_;
    QRectF field()const{
        const int side=std::max(1,std::min(width()-24,height()-58));
        return {double((width()-side)/2),12.,double(side),double(side)};
    }
    QPointF screen(ShapePoint p)const{auto r=field();return {r.x()+p.x*r.width(),r.y()+p.y*r.height()};}
    ShapePoint model(QPointF p,bool snap)const{
        auto r=field();double x=std::clamp((p.x()-r.x())/r.width(),0.,1.),y=std::clamp((p.y()-r.y())/r.height(),0.,1.);
        if(snap){x=std::round(x*16)/16;y=std::round(y*16)/16;}
        return {x,y};
    }
    static QColor color(unsigned track,const QPalette& pal){
        constexpr int hues[]{165,40,260,350};
        return QColor::fromHsv(hues[track%4],155,pal.base().color().lightness()<128?230:158);
    }
    int hit(QPointF p)const{
        if(!sketches_)return -1;
        const auto& pts=(*sketches_)[track_].points;
        for(int i=int(pts.size())-1;i>=0;--i)if(QLineF(screen(pts[i]),p).length()<=10)return i;
        return -1;
    }
    void notify(){playhead_=-1;if(changed_)changed_();update();}
public:
    explicit ShapeCanvas(QWidget* parent=nullptr):QWidget(parent){
        setObjectName("songShapeCanvas");setMinimumSize(240,240);setFocusPolicy(Qt::StrongFocus);
        setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Expanding);
        setAccessibleName("Shape canvas: Insert adds, Delete removes, comma and period select, arrow keys move vertices, Shift-arrows move polygon");
        setToolTip("Click / Insert: add · drag / arrows: move · right-click / Delete: remove · comma/period: select · Shift-drag / Shift-arrows: move polygon.");
    }
    QSize sizeHint()const override{return {480,420};}
    void bind(ShapeSketches* sketches,unsigned track){drag_=-1;translate_=false;sketches_=sketches;track_=track;playhead_=-1;selectedVertex_=-1;update();}
    void onChange(std::function<void()> f){changed_=std::move(f);}
    void setPreview(std::optional<ShapeRow> preview){preview_=std::move(preview);update();}
    void setPlayhead(int step){if(playhead_!=step){playhead_=step;update();}}
protected:
    void paintEvent(QPaintEvent*)override{
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
        const auto pal=palette();const auto r=field();
        p.fillRect(rect(),pal.window());p.setPen(pal.mid().color());p.setBrush(pal.base());p.drawRoundedRect(r,5,5);
        auto grid=pal.mid().color();grid.setAlpha(85);
        p.setPen(QPen(grid,.7));
        for(int i=1;i<16;++i){double offset=r.width()*i/16.;p.drawLine(QPointF(r.x()+offset,r.y()),QPointF(r.x()+offset,r.bottom()));p.drawLine(QPointF(r.x(),r.y()+offset),QPointF(r.right(),r.y()+offset));}
        if(sketches_){
            auto draw=[&](unsigned t){
                const auto& sketch=(*sketches_)[t];
                auto points=sketch.points;if(sketch.settings.reverse&&points.size()>1)std::reverse(points.begin()+1,points.end());
                if(points.empty())return;
                const bool selected=t==track_;auto line=color(t,pal),fill=line;
                fill.setAlpha(selected?42:17);if(!selected)line.setAlpha(100);
                QPolygonF poly;for(auto v:points)poly<<screen(v);
                p.setPen(QPen(line,selected?2.5:1.4));p.setBrush(fill);
                if(points.size()>=3)p.drawPolygon(poly);else if(points.size()==2)p.drawPolyline(poly);
                if(selected&&preview_&&playhead_>=0&&points.size()>=3){
                    unsigned edge=0,at=0,end=song_steps;
                    for(unsigned i=0;i<song_steps;++i)if((*preview_)[i].note>=0){
                        if(int(i)<=playhead_){if(i>at)++edge;at=i;}
                        else{end=i;break;}
                    }
                    if(edge<points.size()){
                        const auto a=poly[int(edge)],b=poly[int((edge+1)%points.size())];
                        p.setPen(QPen(pal.highlight().color(),4));p.drawLine(a,b);
                        p.setBrush(pal.highlightedText());p.setPen(pal.highlight().color());
                        p.drawEllipse(a+(b-a)*(double(playhead_-int(at))/std::max(1u,end-at)),5,5);
                    }
                }
                for(int i=0;i<poly.size();++i){
                    p.setPen(QPen(line,1.5));p.setBrush(i==0?line:pal.base().color());
                    p.drawEllipse(poly[i],selected?5.5:3,selected?5.5:3);
                    if(selected){
                        p.setPen(pal.text().color());p.drawText(poly[i]+QPointF(8,-6),QString::number(i+1));
                        const int original=sketch.settings.reverse&&i>0?int(poly.size())-i:i;
                        if(hasFocus()&&original==selectedVertex_){p.setBrush(Qt::NoBrush);p.setPen(QPen(pal.highlight().color(),2));p.drawEllipse(poly[i],10,10);}
                    }
                }
            };
            for(unsigned t=0;t<song_tracks;++t)if(t!=track_)draw(t);
            draw(track_);
        }
        // The square preserves angles and edge-length ratios on resize.
        // Use the surrounding canvas for a compact track-color legend.
        if(r.x()>110){
            int x=14,y=23;
            for(unsigned t=0;t<song_tracks;++t){
                auto line=color(t,pal);p.setPen(Qt::NoPen);p.setBrush(line);
                p.drawEllipse(QPointF(x+6,y),5,5);
                p.setPen(pal.text().color());auto font=p.font();font.setBold(t==track_);p.setFont(font);
                p.drawText(QPointF(x+19,y+4),QString("Track %1").arg(t+1));y+=22;
            }
            auto font=p.font();font.setBold(false);p.setFont(font);
        }
        const auto bar=QRectF(12,height()-34,width()-24,23);
        double cell=bar.width()/song_steps;
        auto accent=color(track_,pal);
        for(unsigned i=0;i<song_steps;++i){
            QRectF box(bar.x()+i*cell,bar.y(),cell-1,bar.height());
            p.setPen(pal.mid().color());p.setBrush(i%4==0?pal.alternateBase():pal.base());p.drawRoundedRect(box,3,3);
            if(preview_&&(*preview_)[i].note>=0){
                p.setBrush(accent);p.setPen(Qt::NoPen);p.drawRoundedRect(box.adjusted(1,1,-1,-1),2,2);
                p.setPen(accent.lightness()<128?Qt::white:Qt::black);if(cell>19){
                    const int note=(*preview_)[i].note;
                    static constexpr const char* names[]{"C","C#","D","D#","E","F","F#","G","G#","A","A#","B"};
                    QString label=cell>32?QString("%1%2").arg(names[note%12]).arg(note/12-1):QString::number(note);
                    p.drawText(box,Qt::AlignCenter,label);
                }
            }
            if(int(i)==playhead_){p.setBrush(Qt::NoBrush);p.setPen(QPen(pal.highlight().color(),2));p.drawRoundedRect(box,3,3);}
        }
    }
    void focusInEvent(QFocusEvent* e)override{QWidget::focusInEvent(e);update();}
    void focusOutEvent(QFocusEvent* e)override{QWidget::focusOutEvent(e);update();}
    void keyPressEvent(QKeyEvent* e)override{
        if(!sketches_){QWidget::keyPressEvent(e);return;}
        auto& pts=(*sketches_)[track_].points;
        auto select=[&]{if(!pts.empty())selectedVertex_=std::clamp(selectedVertex_,0,int(pts.size())-1);else selectedVertex_=-1;};
        select();
        const auto key=e->key();
        if(key==Qt::Key_Insert||key==Qt::Key_Space){
            if(pts.size()<song_steps){pts.push_back({.5,.5});selectedVertex_=int(pts.size())-1;notify();}
        }else if(key==Qt::Key_Delete||key==Qt::Key_Backspace){
            if(selectedVertex_>=0){pts.erase(pts.begin()+selectedVertex_);select();notify();}
        }else if(key==Qt::Key_Comma||key==Qt::Key_Period){
            if(!pts.empty()){const int n=int(pts.size());selectedVertex_=(selectedVertex_+(key==Qt::Key_Comma?n-1:1))%n;update();}
        }else if(key==Qt::Key_Left||key==Qt::Key_Right||key==Qt::Key_Up||key==Qt::Key_Down){
            if(selectedVertex_>=0){
                double dx=(key==Qt::Key_Left?-1.:key==Qt::Key_Right?1.:0.)/16.;
                double dy=(key==Qt::Key_Up?-1.:key==Qt::Key_Down?1.:0.)/16.;
                if(e->modifiers()&Qt::ShiftModifier){
                    double loX=1,loY=1,hiX=0,hiY=0;
                    for(auto p:pts){loX=std::min(loX,p.x);hiX=std::max(hiX,p.x);loY=std::min(loY,p.y);hiY=std::max(hiY,p.y);}
                    dx=std::clamp(dx,-loX,1-hiX);dy=std::clamp(dy,-loY,1-hiY);
                    for(auto& p:pts){p.x+=dx;p.y+=dy;}
                }else{
                    auto& p=pts[selectedVertex_];p.x=std::clamp(p.x+dx,0.,1.);p.y=std::clamp(p.y+dy,0.,1.);
                }
                notify();
            }
        }else{QWidget::keyPressEvent(e);return;}
        e->accept();
    }
    void mousePressEvent(QMouseEvent* e)override{
        if(!sketches_||!field().contains(e->position()))return;
        auto& sketch=(*sketches_)[track_];auto& pts=sketch.points;int i=hit(e->position());
        if(e->button()==Qt::RightButton){if(i>=0){pts.erase(pts.begin()+i);selectedVertex_=-1;notify();}return;}
        if(e->button()!=Qt::LeftButton)return;
        if(e->modifiers()&Qt::ShiftModifier){if(!pts.empty()){translate_=true;origin_=e->position();before_=pts;}return;}
        if(i>=0){drag_=i;selectedVertex_=i;update();return;}
        if(pts.size()<song_steps){pts.push_back(model(e->position(),sketch.snap));selectedVertex_=int(pts.size())-1;notify();}
    }
    void mouseMoveEvent(QMouseEvent* e)override{
        if(!sketches_||!(e->buttons()&Qt::LeftButton))return;
        auto& sketch=(*sketches_)[track_];auto& pts=sketch.points;
        if(drag_>=0&&unsigned(drag_)<pts.size()){pts[drag_]=model(e->position(),sketch.snap);notify();}
        else if(translate_){
            const auto delta=(e->position()-origin_)/field().width();
            double dx=delta.x(),dy=delta.y(),loX=1,loY=1,hiX=0,hiY=0;
            if(sketch.snap){dx=std::round(dx*16)/16;dy=std::round(dy*16)/16;}
            for(auto p:before_){loX=std::min(loX,p.x);hiX=std::max(hiX,p.x);loY=std::min(loY,p.y);hiY=std::max(hiY,p.y);}
            dx=std::clamp(dx,-loX,1-hiX);dy=std::clamp(dy,-loY,1-hiY);
            pts=before_;for(auto& p:pts){p.x=std::clamp(p.x+dx,0.,1.);p.y=std::clamp(p.y+dy,0.,1.);}notify();
        }
    }
    void mouseReleaseEvent(QMouseEvent*)override{drag_=-1;translate_=false;before_.clear();}
    void hideEvent(QHideEvent* e)override{drag_=-1;translate_=false;before_.clear();QWidget::hideEvent(e);}
};

class ShapeSequencer final:public QWidget {
    SongShapes& sketches_;
    std::function<void()> edited_;
    QComboBox *pattern_,*track_,*scale_;
    QSpinBox *root_,*velocity_,*gate_;
    QCheckBox *reverse_,*snap_,*pan_;
    QPushButton* write_;
    QLabel* info_;
    ShapeCanvas* canvas_;
    std::optional<ShapeRow> preview_;
    unsigned pattern()const{return unsigned(pattern_->currentIndex());}
    unsigned track()const{return unsigned(track_->currentIndex());}
    ShapeSketch& sketch(){return sketches_[pattern()][track()];}
    void refreshPreview(){
        preview_=shape_song_row(sketch().points,sketch().settings);
        canvas_->setPreview(preview_);canvas_->setPlayhead(-1);
        write_->setEnabled(preview_.has_value());
        info_->setText(preview_?QString("%1 notes · one bar · 16 steps. Write to replace only this track in the selected draft pattern.").arg(sketch().points.size()):
                       QString("%1 / 16 vertices · draw a non-degenerate polygon (at least 3).").arg(sketch().points.size()));
    }
    void load(){
        auto& s=sketch();QSignalBlocker a(root_),b(scale_),c(velocity_),d(gate_),e(reverse_),f(snap_),g(pan_);
        root_->setValue(s.settings.root);scale_->setCurrentIndex(int(s.settings.scale));velocity_->setValue(s.settings.velocity);
        gate_->setValue(s.settings.gate);reverse_->setChecked(s.settings.reverse);snap_->setChecked(s.snap);pan_->setChecked(s.pan);
        canvas_->bind(&sketches_[pattern()],track());refreshPreview();
    }
public:
    using Write=std::function<void(unsigned,unsigned,const ShapeRow&,std::optional<int>)>;
    explicit ShapeSequencer(SongShapes& sketches,Write write,std::function<void()> edited,QWidget* parent=nullptr):QWidget(parent),sketches_(sketches),edited_(std::move(edited)){
        auto* main=new QVBoxLayout(this);main->setContentsMargins(4,4,4,4);
        auto* top=new QHBoxLayout;
        pattern_=new QComboBox;pattern_->setObjectName("songShapePattern");
        for(unsigned i=0;i<song_patterns;++i)pattern_->addItem(QString("Pattern %1").arg(i+1));
        track_=new QComboBox;track_->setObjectName("songShapeTrack");
        for(unsigned i=0;i<song_tracks;++i)track_->addItem(QString("Track %1").arg(i+1));
        top->addWidget(pattern_);top->addWidget(track_);top->addStretch();main->addLayout(top);
        auto* body=new QHBoxLayout;canvas_=new ShapeCanvas(this);body->addWidget(canvas_,1);
        auto* side=new QVBoxLayout;auto* form=new QFormLayout;
        auto spin=[&](const char* id,int lo,int hi,int value){auto* s=new QSpinBox;s->setObjectName(id);s->setRange(lo,hi);s->setValue(value);return s;};
        root_=spin("songShapeRoot",0,127,60);velocity_=spin("songShapeVelocity",1,127,100);gate_=spin("songShapeGate",1,100,75);gate_->setSuffix("%");
        scale_=new QComboBox;scale_->setObjectName("songShapeScale");for(auto name:shape_scale_names)scale_->addItem(name);
        form->addRow("Root (MIDI)",root_);form->addRow("Scale",scale_);form->addRow("Velocity",velocity_);form->addRow("Gate",gate_);side->addLayout(form);
        reverse_=new QCheckBox("Reverse traversal");reverse_->setObjectName("songShapeReverse");
        snap_=new QCheckBox("Snap to grid");snap_->setObjectName("songShapeSnap");
        pan_=new QCheckBox("Set track pan from X");pan_->setObjectName("songShapePan");pan_->setToolTip("When writing notes, also update draft pan for this instrument across all patterns.");
        for(auto* box:{reverse_,snap_,pan_})side->addWidget(box);
        auto button=[&](const char* id,const char* label){auto* b=new QPushButton(label);b->setObjectName(id);b->setAutoDefault(false);return b;};
        auto* presets=new QHBoxLayout;auto* triangle=button("songShapeTriangle","Triangle");auto* square=button("songShapeSquare","Square");presets->addWidget(triangle);presets->addWidget(square);side->addLayout(presets);
        auto* clear=button("songShapeClear","Clear sketch");side->addWidget(clear);
        clear->setToolTip("Clear the drawing only; written notes stay in the pattern.");
        write_=button("songShapeWrite","Write notes to track");side->addWidget(write_);
        side->addStretch();body->addLayout(side);main->addLayout(body,1);
        info_=new QLabel;info_->setWordWrap(true);main->addWidget(info_);
        auto* help=new QLabel("Click / Insert to add · Drag / arrows to move · Right-click / Delete to remove · Comma/period to select · Shift-drag / Shift-arrows to move polygon. Save preserves sketches; Write notes separately updates the pattern.");help->setWordWrap(true);main->addWidget(help);
        connect(pattern_,&QComboBox::currentIndexChanged,this,[this]{load();});connect(track_,&QComboBox::currentIndexChanged,this,[this]{load();});
        auto changed=[this]{auto& s=sketch();s.settings={root_->value(),ShapeScale(scale_->currentIndex()),velocity_->value(),gate_->value(),reverse_->isChecked()};s.snap=snap_->isChecked();s.pan=pan_->isChecked();refreshPreview();edited_();};
        for(auto* spin:{root_,velocity_,gate_})connect(spin,&QSpinBox::valueChanged,this,changed);
        connect(scale_,&QComboBox::currentIndexChanged,this,changed);
        for(auto* box:{reverse_,snap_,pan_})connect(box,&QCheckBox::toggled,this,changed);
        canvas_->onChange([this]{refreshPreview();edited_();});
        connect(triangle,&QPushButton::clicked,this,[this]{sketch().points={{.25,.25},{.75,.25},{.5,.75}};load();edited_();});
        connect(square,&QPushButton::clicked,this,[this]{sketch().points={{.25,.25},{.75,.25},{.75,.75},{.25,.75}};load();edited_();});
        connect(clear,&QPushButton::clicked,this,[this]{sketch().points.clear();load();edited_();});
        connect(write_,&QPushButton::clicked,this,[this,write=std::move(write)]{
            if(!preview_)return;
            std::optional<int> pan;
            if(sketch().pan){double x=0;for(auto p:sketch().points)x+=p.x;pan=int(std::lround(200*x/sketch().points.size()-100));}
            write(pattern(),track(),*preview_,pan);
            info_->setText("Notes written to draft. Save or Play pattern to use them.");
        });
        load();
    }
    QComboBox* patternPicker()const{return pattern_;}
    void reloadSketches(){load();}
    void setPlayback(int pat,int step,const Song& saved,bool queued){
        bool matches=!queued&&pat==int(pattern())&&preview_&&saved.patterns[pattern()][track()]==*preview_;
        canvas_->setPlayhead(matches?step:-1);
    }
};
}
