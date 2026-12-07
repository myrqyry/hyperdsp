#pragma once
// Portable Qt Widgets control: no OBS, MIDI, persistence or plugin dependencies.
#include <QWidget>
#include <QPushButton>
#include <QGridLayout>
#include <QHideEvent>
#include <QSignalBlocker>
#include <array>
#include <functional>
#include <vector>
#include <algorithm>
namespace hyperdsp::ui {
class PianoKeys final:public QWidget {
public:
    enum class Mode { Momentary, Toggle };
    using Action=std::function<bool(unsigned,bool)>;
    explicit PianoKeys(Mode mode,unsigned count=12,QWidget* parent=nullptr):QWidget(parent),mode_(mode){
        count=std::clamp(count,1u,24u);
        auto* grid=new QGridLayout(this);grid->setContentsMargins(0,0,0,0);grid->setSpacing(3);
        constexpr const char* names[]={"C","C#","D","D#","E","F","F#","G","G#","A","A#","B"};
        constexpr int columns[]={0,1,2,3,4,6,7,8,9,10,11,12};
        constexpr bool sharp[]={false,true,false,true,false,false,true,false,true,false,true,false};
        for(unsigned i=0;i<count;++i){
            auto* b=new QPushButton(names[i%12],this);
            b->setObjectName(QString("pianoKey%1").arg(i));b->setAutoDefault(false);b->setAutoRepeat(false);
            b->setCheckable(mode==Mode::Toggle);b->setAccessibleName(QString("Note %1").arg(names[i%12]));
            b->setSizePolicy(QSizePolicy::MinimumExpanding,QSizePolicy::Preferred);
            b->setProperty("accidental",sharp[i%12]);
            buttons_.push_back(b);held_.push_back(false);
            grid->addWidget(b,sharp[i%12]?0:1,columns[i%12]+14*(i/12),1,2);
            if(mode==Mode::Toggle){
                connect(b,&QPushButton::clicked,this,[this,i](bool on){
                    if(action_&&!action_(i,on)){QSignalBlocker block(buttons_[i]);buttons_[i]->setChecked(!on);}
                });
            }else{
                connect(b,&QPushButton::pressed,this,[this,i]{
                    if(!held_[i]&&action_)held_[i]=action_(i,true);
                });
                connect(b,&QPushButton::released,this,[this,i]{release(i);});
            }
        }
        for(unsigned i=0;i<14*((count+11)/12);++i)grid->setColumnStretch(int(i),1);
    }
    QPushButton* button(unsigned i)const{return i<buttons_.size()?buttons_[i]:nullptr;}
    unsigned count()const{return unsigned(buttons_.size());}
    void setAction(Action action){releaseAll();action_=std::move(action);}
    void releaseAll(){
        if(mode_==Mode::Toggle)return;
        for(unsigned i=0;i<buttons_.size();++i){release(i);buttons_[i]->setDown(false);}
    }
protected:
    void hideEvent(QHideEvent* e)override{releaseAll();QWidget::hideEvent(e);}
    void changeEvent(QEvent* e)override{
        if(e->type()==QEvent::EnabledChange&&!isEnabled())releaseAll();
        QWidget::changeEvent(e);
    }
private:
    void release(unsigned i){
        if(held_[i]){held_[i]=false;if(action_)action_(i,false);}
    }
    Mode mode_;
    Action action_;
    std::vector<QPushButton*> buttons_;
    std::vector<bool> held_;
};
}
