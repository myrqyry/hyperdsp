#pragma once
// Reusable quantized sample drawing control. The caller owns the model,
// value range, persistence, and processing. No OBS or audio dependency.
#include <QWidget>
#include <QPainter>
#include <QMouseEvent>
#include <QKeyEvent>
#include <QFocusEvent>
#include <QHideEvent>
#include <QVector>
#include <functional>
#include <algorithm>
#include <cmath>
namespace hyperdsp::ui {
class SampleCanvas final:public QWidget{
    QVector<unsigned> samples_;
    unsigned max_=15;
    int last_=-1,selected_=0;unsigned lastValue_=0;
    std::function<void(int,unsigned)> edit_;
    QRectF plot()const{return QRectF(rect()).adjusted(14,12,-14,-12);}
    void drawAt(QPointF point){
        if(samples_.isEmpty()||!edit_)return;
        auto r=plot();if(r.width()<=0||r.height()<=0)return;
        int index=std::clamp(int((point.x()-r.left())/r.width()*samples_.size()),0,int(samples_.size())-1);
        unsigned value=unsigned(std::lround(std::clamp((r.bottom()-point.y())/r.height(),0.,1.)*max_));
        if(last_>=0&&index!=last_){
            // Fill skipped cells even during fast mouse gestures.
            const int step=index>last_?1:-1;
            for(int i=last_+step;i!=index;i+=step)
                edit_(i,unsigned(std::lround(lastValue_+(double(value)-lastValue_)*double(i-last_)/(index-last_))));
        }
        selected_=index;edit_(index,value);last_=index;lastValue_=value;
    }
public:
    explicit SampleCanvas(QWidget* parent=nullptr):QWidget(parent){
        setMinimumSize(220,125);setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Preferred);
        setAccessibleName("Sample drawing area");setToolTip("Draw sample values with the mouse. Exact sample index and value controls are below.");
    }
    QSize sizeHint()const override{return {400,150};}
    void setSamples(QVector<unsigned> data,unsigned max){
        if(data.size()>1024||!max)return;
        for(auto& v:data)v=std::min(v,max);
        samples_=std::move(data);max_=max;selected_=samples_.isEmpty()?0:std::clamp(selected_,0,int(samples_.size())-1);update();
    }
    void setEdit(std::function<void(int,unsigned)> callback){
        edit_=std::move(callback);last_=-1;setFocusPolicy(edit_?Qt::StrongFocus:Qt::NoFocus);
        if(edit_)setToolTip("Draw with the mouse, Left/Right select a sample, Up/Down adjust its value. Exact numeric controls are below.");
    }
protected:
    void focusInEvent(QFocusEvent* e)override{QWidget::focusInEvent(e);update();}
    void focusOutEvent(QFocusEvent* e)override{QWidget::focusOutEvent(e);update();}
    void keyPressEvent(QKeyEvent* e)override{
        if(!edit_||samples_.isEmpty()){QWidget::keyPressEvent(e);return;}
        if(e->key()==Qt::Key_Left)selected_=std::max(0,selected_-1);
        else if(e->key()==Qt::Key_Right)selected_=std::min(int(samples_.size())-1,selected_+1);
        else if(e->key()==Qt::Key_Up||e->key()==Qt::Key_Down){
            auto value=samples_[selected_];
            if(e->key()==Qt::Key_Up&&value<max_)++value;
            else if(e->key()==Qt::Key_Down&&value>0)--value;
            edit_(selected_,value);
        }else{QWidget::keyPressEvent(e);return;}
        update();e->accept();
    }
    void paintEvent(QPaintEvent*)override{
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
        auto pal=palette();auto r=plot();
        p.setPen(Qt::NoPen);p.setBrush(pal.base());p.drawRoundedRect(rect().adjusted(1,1,-1,-1),5,5);
        if(samples_.isEmpty())return;
        const double w=r.width()/samples_.size();
        p.setPen(QPen(pal.mid().color(),1));p.drawLine(QPointF(r.left(),r.center().y()),QPointF(r.right(),r.center().y()));
        p.setPen(Qt::NoPen);p.setBrush(pal.highlight());
        for(int i=0;i<samples_.size();++i){
            double y=r.bottom()-r.height()*samples_[i]/max_;
            p.drawRect(QRectF(r.left()+i*w,y,std::max(1.,w-1),std::max(1.,r.bottom()-y)));
        }
        if(hasFocus()){
            p.setPen(QPen(pal.text().color(),1.5));p.setBrush(Qt::NoBrush);
            p.drawRect(QRectF(r.left()+selected_*w,r.top(),std::max(1.,w-1),r.height()));
        }
    }
    void mousePressEvent(QMouseEvent* e)override{
        if(e->button()==Qt::LeftButton){last_=-1;drawAt(e->position());e->accept();}
    }
    void mouseMoveEvent(QMouseEvent* e)override{if(e->buttons()&Qt::LeftButton)drawAt(e->position());}
    void mouseReleaseEvent(QMouseEvent* e)override{if(e->button()==Qt::LeftButton)last_=-1;}
    void hideEvent(QHideEvent* e)override{last_=-1;QWidget::hideEvent(e);}
};
}
