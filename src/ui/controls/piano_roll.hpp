#pragma once
#include "framework/dsp/song_composer.hpp"
#include <QWidget>
#include <QPainter>
#include <QMouseEvent>
#include <QKeyEvent>
#include <QHideEvent>
#include <functional>
namespace hyperdsp::ui {
class PianoRoll final:public QWidget{
public:
    using Row=std::array<SongStep,song_steps>;
    static constexpr int keys=54,minStepWidth=40,rowHeight=18;
private:
    Row row_{},preview_{};
    SongTrack track_{};
    SongChord chord_=SongChord::Single;
    int selection_=-1,drag_=-1,velocity_=100,length_=3,playhead_=-1;
    bool resize_=false;
    QPoint origin_;
    std::function<void(const Row&,int)> edit_;
    std::function<void(int)> select_;
    int stepWidth()const{return std::max(minStepWidth,(width()-keys)/int(song_steps));}
    QRect noteRect(const Row& row,int i,int pitch=-1)const{
        return {keys+i*stepWidth(),(127-(pitch<0?row[i].note:pitch))*rowHeight,int(song_gate_units(row,unsigned(i)))*stepWidth()/4,rowHeight};
    }
    int hit(QPoint p)const{
        for(int i=int(song_steps)-1;i>=0;--i)if(row_[i].note>=0)for(int pitch:song_pitches(track_,row_[i]))if(pitch>=0&&noteRect(row_,i,pitch).contains(p))return i;
        return -1;
    }
    void commit(Row row,int i){
        row_=std::move(row);selection_=i;update();
        if(edit_)edit_(row_,i);
    }
    static QString name(int n){
        static const char* names[]={"C","C#","D","D#","E","F","F#","G","G#","A","A#","B"};
        return QString("%1%2").arg(names[n%12]).arg(n/12-1);
    }
public:
    explicit PianoRoll(QWidget* parent=nullptr):QWidget(parent){
        setMinimumWidth(keys+song_steps*minStepWidth);setFixedHeight(128*rowHeight);setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);
        setFocusPolicy(Qt::StrongFocus);
        setAccessibleName("Piano roll, click to add, drag to move or resize, right click to erase");
        setToolTip("Click to place a note. Drag its body to move, right edge to resize. Right click or Delete removes the entire note/chord. Drag any chord tone to move the stack.");
    }
    void cancelGesture(){drag_=-1;resize_=false;update();}
    void setRow(const Row& row){if(row!=row_)cancelGesture();row_=row;if(selection_>=0&&row_[selection_].note<0)selection_=-1;update();}
    void setSelection(int s){selection_=s;update();}
    void setTrack(const SongTrack& track){track_=track;update();}
    void setChord(SongChord c){chord_=c;}
    void setVelocity(int v){velocity_=std::clamp(v,1,127);}
    void setLength(int n){length_=std::clamp(n,1,64);}
    void setPlayhead(int s){if(playhead_!=s){playhead_=s;update();}}
    void setCallbacks(std::function<void(const Row&,int)> edit,std::function<void(int)> select){edit_=std::move(edit);select_=std::move(select);}
protected:
    void paintEvent(QPaintEvent*)override{
        QPainter p(this);auto pal=palette();
        const auto& row=drag_>=0?preview_:row_;
        for(int n=127;n>=0;--n){
            int y=(127-n)*rowHeight;
            bool sharp=n%12==1||n%12==3||n%12==6||n%12==8||n%12==10;
            p.fillRect(0,y,keys,rowHeight,sharp?pal.dark():pal.button());
            p.fillRect(keys,y,width()-keys,rowHeight,sharp?pal.alternateBase():pal.base());
            p.setPen(pal.buttonText().color());p.drawText(QRect(4,y,keys-8,rowHeight),Qt::AlignVCenter,name(n));
            p.setPen(QPen(pal.mid().color(),n%12==0?1.0:.4));p.drawLine(keys,y,width(),y);
        }
        for(unsigned s=0;s<=song_steps;++s){int x=keys+s*stepWidth();p.setPen(QPen(pal.mid().color(),s%4==0?1.5:.5));p.drawLine(x,0,x,height());}
        if(playhead_>=0){auto color=pal.highlight().color();color.setAlpha(42);p.fillRect(keys+playhead_*stepWidth(),0,stepWidth(),height(),color);}
        for(int i=0;i<int(song_steps);++i)if(row[i].note>=0)for(int pitch:song_pitches(track_,row[i]))if(pitch>=0){
            auto rect=noteRect(row,i,pitch).adjusted(1,1,-1,-1);
            auto fill=pal.highlight().color();if(i!=selection_)fill.setAlpha(190);
            p.setBrush(fill);p.setPen(i==selection_?pal.highlightedText().color():pal.mid().color());
            p.drawRoundedRect(rect,3,3);
            p.setPen(pal.highlightedText().color());
            if(rect.width()>35)p.drawText(rect.adjusted(4,0,-4,0),Qt::AlignVCenter,name(pitch));
            if(rect.width()>10)p.drawLine(rect.right()-4,rect.top()+4,rect.right()-4,rect.bottom()-4);
        }
    }
    void mousePressEvent(QMouseEvent* e)override{
        auto p=e->position().toPoint();if(p.x()<keys||p.x()>=keys+int(song_steps)*stepWidth()||p.y()<0||p.y()>=height())return;
        int existing=hit(p);
        if(e->button()==Qt::RightButton){if(existing>=0){auto row=row_;row[existing]={};commit(row,-1);}return;}
        if(e->button()!=Qt::LeftButton)return;
        if(existing<0){
            int i=(p.x()-keys)/stepWidth();
            // Never silently replace a note at the same onset: select it.
            if(row_[i].note>=0){selection_=i;if(select_)select_(i);update();return;}
            auto row=row_;row[i]={127-p.y()/rowHeight,velocity_,std::min(length_,(int(song_steps)-i)*4),chord_};commit(row,i);return;
        }
        selection_=existing;drag_=existing;preview_=row_;origin_=p;
        resize_=p.x()>=noteRect(row_,existing).right()-7;
        if(select_)select_(existing);update();
    }
    void mouseMoveEvent(QMouseEvent* e)override{
        if(drag_<0||!(e->buttons()&Qt::LeftButton))return;
        auto p=e->position().toPoint();preview_=row_;
        auto note=row_[drag_];selection_=drag_;
        if(resize_){
            note.length=std::clamp(int(song_gate_units(row_,unsigned(drag_)))+int(std::lround(double(p.x()-origin_.x())*4/stepWidth())),1,(int(song_steps)-drag_)*4);
            preview_[drag_]=note;
        }else{
            int dest=std::clamp(drag_+int(std::lround(double(p.x()-origin_.x())/stepWidth())),0,int(song_steps)-1);
            if(dest!=drag_&&row_[dest].note>=0)return;
            note.note=std::clamp(note.note-int(std::lround(double(p.y()-origin_.y())/rowHeight)),0,127);
            preview_[drag_]={};preview_[dest]=note;selection_=dest;
        }
        update();
    }
    void mouseReleaseEvent(QMouseEvent* e)override{
        if(e->button()==Qt::LeftButton&&drag_>=0){drag_=-1;commit(preview_,selection_);}
    }
    void hideEvent(QHideEvent* e)override{cancelGesture();QWidget::hideEvent(e);}
    void keyPressEvent(QKeyEvent* e)override{
        if(e->key()==Qt::Key_Delete&&selection_>=0){auto row=row_;row[selection_]={};commit(row,-1);e->accept();return;}
        QWidget::keyPressEvent(e);
    }
};
}
