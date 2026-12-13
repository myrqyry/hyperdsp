#pragma once
#include "framework/dsp/sample_instrument.hpp"
#include <QDialog>
#include <QPainter>
#include <QMouseEvent>
#include <QKeyEvent>
#include <QFocusEvent>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QFormLayout>
#include <QGroupBox>
#include <QLabel>
#include <QSpinBox>
#include <QDoubleSpinBox>
#include <QCheckBox>
#include <QPushButton>
#include <QTimer>
#include <QSignalBlocker>
#include <QFileInfo>
#include <atomic>
#include <thread>
#include <functional>
namespace hyperdsp::ui {
using SampleOverview=std::array<std::array<float,2>,512>;
class SampleWaveform final:public QWidget{
    SampleOverview overview_{};
    bool ready_=false,failed_=false;
    int start_=0,end_=1000,marker_=0,selected_=1;
    std::function<void(bool,int)> edit_;
    QRectF plot()const{return QRectF(rect()).adjusted(12,8,-12,-8);}
    void moveMarker(QPointF p){
        auto r=plot();
        int v=std::clamp(int(std::lround((p.x()-r.left())*1000/r.width())),0,1000);
        if(edit_)edit_(marker_==1,v);
    }
public:
    explicit SampleWaveform(QWidget* parent=nullptr):QWidget(parent){
        setMinimumHeight(140);setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Expanding);
        setAccessibleName("Sample waveform. Comma or period selects trim marker, Left/Right adjusts.");
        setToolTip("Drag trim markers or use comma/period to select and Left/Right to move by 0.1%. Shift moves by 1%.");
    }
    void setOverview(const SampleOverview& data){overview_=data;ready_=true;update();}
    void setFailed(){failed_=true;update();}
    void setRange(int a,int b){start_=a;end_=b;update();}
    void setEdit(std::function<void(bool,int)> f){edit_=std::move(f);setFocusPolicy(edit_?Qt::StrongFocus:Qt::NoFocus);}
protected:
    void focusInEvent(QFocusEvent* e)override{QWidget::focusInEvent(e);update();}
    void focusOutEvent(QFocusEvent* e)override{QWidget::focusOutEvent(e);update();}
    void keyPressEvent(QKeyEvent* e)override{
        if(!edit_){QWidget::keyPressEvent(e);return;}
        if(e->key()==Qt::Key_Comma||e->key()==Qt::Key_Period){selected_=3-selected_;update();}
        else if(e->key()==Qt::Key_Left||e->key()==Qt::Key_Right){
            const int step=(e->modifiers()&Qt::ShiftModifier)?10:1;
            const int delta=e->key()==Qt::Key_Left?-step:step;
            if(selected_==1)edit_(true,std::clamp(start_+delta,0,end_-1));
            else edit_(false,std::clamp(end_+delta,start_+1,1000));
        }else{QWidget::keyPressEvent(e);return;}
        e->accept();
    }
    void paintEvent(QPaintEvent*)override{
        QPainter p(this);auto pal=palette();auto r=plot();
        p.fillRect(rect(),pal.base());
        auto x=[&](int v){return r.left()+r.width()*v/1000.;};
        auto accent=pal.highlight().color();auto shade=accent;shade.setAlpha(28);
        auto outside=pal.text().color();outside.setAlpha(100);
        p.fillRect(QRectF(x(start_),r.top(),x(end_)-x(start_),r.height()),shade);
        p.setPen(pal.mid().color());p.drawLine(QPointF(r.left(),r.center().y()),QPointF(r.right(),r.center().y()));
        if(ready_){
            for(unsigned i=0;i<overview_.size();++i){
                double px=r.left()+r.width()*(i+.5)/overview_.size();
                p.setPen(px>=x(start_)&&px<=x(end_)?accent:outside);
                p.drawLine(QPointF(px,r.center().y()-r.height()*.48*overview_[i][1]),
                           QPointF(px,r.center().y()-r.height()*.48*overview_[i][0]));
            }
        }else{p.setPen(pal.text().color());p.drawText(r,Qt::AlignCenter,failed_?"Waveform unavailable":"Loading waveform…");}
        p.setPen(QPen(accent,2));
        for(int v:{start_,end_})p.drawLine(QPointF(x(v),r.top()),QPointF(x(v),r.bottom()));
        p.setBrush(accent);p.setPen(Qt::NoPen);
        p.drawPolygon(QPolygonF{{x(start_),r.top()},{x(start_)+9,r.top()},{x(start_),r.top()+9}});
        p.drawPolygon(QPolygonF{{x(end_),r.top()},{x(end_)-9,r.top()},{x(end_),r.top()+9}});
        if(hasFocus()){
            p.setPen(QPen(pal.text().color(),1.5,Qt::DashLine));
            const double pos=x(selected_==1?start_:end_);
            p.drawLine(QPointF(pos+2,r.top()),QPointF(pos+2,r.bottom()));
        }
    }
    void mousePressEvent(QMouseEvent* e)override{
        if(e->button()!=Qt::LeftButton)return;
        auto r=plot();double v=(e->position().x()-r.left())*1000/r.width();
        marker_=std::abs(v-start_)<=std::abs(v-end_)?1:2;selected_=marker_;moveMarker(e->position());e->accept();
    }
    void mouseMoveEvent(QMouseEvent* e)override{if(marker_&&(e->buttons()&Qt::LeftButton))moveMarker(e->position());}
    void mouseReleaseEvent(QMouseEvent* e)override{if(e->button()==Qt::LeftButton)marker_=0;}
};
class SongSamplerDialog final:public QDialog{
    struct Preview{
        std::atomic<bool> done{false};SampleOverview data{};double seconds=0;QString error;
        std::thread worker;
        ~Preview(){if(worker.joinable())worker.join();}
    };
    std::unique_ptr<Preview> preview_;
    QTimer timer_;
    SampleWaveform* wave_;
    QLabel* info_;
    QDoubleSpinBox *start_,*end_;
    QSpinBox *root_,*tune_,*attack_,*decay_,*sustain_,*release_,*duration_;
    QCheckBox *pitched_,*reverse_,*loop_,*gated_;
    QPushButton* apply_;
    std::function<bool(const SampleSettings&)> commit_;
    SampleSettings settings()const{
        SampleSettings s;s.start=int(std::lround(start_->value()*10));s.end=int(std::lround(end_->value()*10));s.root=root_->value();s.tune=tune_->value();
        s.duration=duration_->value();s.attack=attack_->value();s.decay=decay_->value();s.sustain=sustain_->value();s.release=release_->value();
        s.pitched=pitched_->isChecked();s.reverse=reverse_->isChecked();s.loop=loop_->isChecked();s.gated=gated_->isChecked();return s;
    }
    void sync(){
        const int a=int(std::lround(start_->value()*10)),b=int(std::lround(end_->value()*10));
        {QSignalBlocker blockStart(start_),blockEnd(end_);start_->setMaximum((b-1)/10.);end_->setMinimum((a+1)/10.);}
        wave_->setRange(a,b);
        root_->setEnabled(pitched_->isChecked());loop_->setEnabled(gated_->isChecked());release_->setEnabled(gated_->isChecked());
        if(!gated_->isChecked()){QSignalBlocker b(loop_);loop_->setChecked(false);}
        apply_->setEnabled(valid_sample_settings(settings()));
    }
public:
    SongSamplerDialog(const std::string& path,const SampleSettings& s,QWidget* parent,std::function<bool(const SampleSettings&)> commit):
        QDialog(parent),commit_(std::move(commit)){
        setObjectName("songSamplerEditor");setWindowTitle("Sampler · "+QFileInfo(QString::fromUtf8(path.c_str())).fileName());
        setAttribute(Qt::WA_DeleteOnClose);
        auto* main=new QVBoxLayout(this);
        info_=new QLabel("Reading sample…");info_->setObjectName("songSampleInfo");info_->setWordWrap(true);main->addWidget(info_);
        wave_=new SampleWaveform;wave_->setObjectName("songSampleWaveform");main->addWidget(wave_,1);
        auto spin=[](const char* id,int min,int max,int value,const char* suffix=""){
            auto* w=new QSpinBox;w->setObjectName(id);w->setRange(min,max);w->setValue(value);w->setSuffix(suffix);return w;
        };
        auto check=[](const char* id,const char* title,bool v){auto* w=new QCheckBox(title);w->setObjectName(id);w->setChecked(v);return w;};
        auto* controls=new QHBoxLayout;
        auto* playback=new QGroupBox("Playback");auto* p=new QFormLayout(playback);
        auto trim=[](const char* id,double min,double max,int value){
            auto* w=new QDoubleSpinBox;w->setObjectName(id);w->setDecimals(1);w->setSingleStep(.1);w->setRange(min,max);w->setValue(value/10.);w->setSuffix(" %");return w;
        };
        start_=trim("songSampleStart",0,99.9,s.start);end_=trim("songSampleEnd",.1,100,s.end);
        duration_=spin("songSampleDuration",50,200,s.duration,"%");
        duration_->setToolTip("Prepare the trimmed sample at this duration without changing its pitch. Transpose and note pitch still change playback speed.");
        root_=spin("songSampleRoot",0,127,s.root);tune_=spin("songSampleTune",-24,24,s.tune," st");
        pitched_=check("songSamplePitched","Follow piano roll pitch",s.pitched);
        reverse_=check("songSampleReverse","Reverse",s.reverse);gated_=check("songSampleGated","Follow note length",s.gated);
        loop_=check("songSampleLoop","Loop trimmed region",s.loop);
        p->addRow("Start",start_);p->addRow("End",end_);p->addRow("Duration (pitch preserved)",duration_);p->addRow("Root MIDI note",root_);p->addRow("Transpose",tune_);
        p->addRow(pitched_);p->addRow(reverse_);p->addRow(gated_);p->addRow(loop_);
        controls->addWidget(playback,1);
        auto* env=new QGroupBox("Amplitude envelope");auto* e=new QFormLayout(env);
        attack_=spin("songSampleAttack",0,2000,s.attack," ms");decay_=spin("songSampleDecay",0,2000,s.decay," ms");
        sustain_=spin("songSampleSustain",0,100,s.sustain,"%");release_=spin("songSampleRelease",0,2000,s.release," ms");
        e->addRow("Attack",attack_);e->addRow("Decay",decay_);e->addRow("Sustain",sustain_);e->addRow("Release",release_);
        auto* hint=new QLabel("One-shot plays to the end. Enable Follow note length for release and looping.");hint->setWordWrap(true);e->addRow(hint);
        controls->addWidget(env,1);main->addLayout(controls);
        auto* footer=new QHBoxLayout;auto* reset=new QPushButton("Reset");auto* cancel=new QPushButton("Cancel");apply_=new QPushButton("Apply to draft");apply_->setObjectName("songSampleApply");
        footer->addWidget(reset);footer->addStretch();footer->addWidget(cancel);footer->addWidget(apply_);main->addLayout(footer);
        for(auto* w:{start_,end_})connect(w,&QDoubleSpinBox::valueChanged,this,[this](double){sync();});
        for(auto* w:{root_,tune_,attack_,decay_,sustain_,release_,duration_})connect(w,&QSpinBox::valueChanged,this,[this](int){sync();});
        for(auto* w:{pitched_,reverse_,gated_,loop_})connect(w,&QCheckBox::toggled,this,[this](bool){sync();});
        wave_->setEdit([this](bool start,int v){if(start)start_->setValue(v/10.);else end_->setValue(v/10.);});
        connect(reset,&QPushButton::clicked,this,[this]{
            start_->setValue(0);end_->setValue(100);root_->setValue(60);tune_->setValue(0);duration_->setValue(100);
            attack_->setValue(0);decay_->setValue(0);sustain_->setValue(100);release_->setValue(0);
            pitched_->setChecked(false);reverse_->setChecked(false);gated_->setChecked(false);loop_->setChecked(false);sync();
        });
        connect(cancel,&QPushButton::clicked,this,&QDialog::close);
        connect(apply_,&QPushButton::clicked,this,[this]{if(commit_(settings()))close();else info_->setText("Channel changed while editing. Close and reopen the sampler.");});
        sync();resize(650,460);
        preview_=std::make_unique<Preview>();auto* job=preview_.get();
        try{
            job->worker=std::thread([job,path]{
                try{
                    auto data=load_sample_audio(path,48000);size_t n=data[0].size();
                    job->seconds=double(n)/48000;
                    for(unsigned i=0;i<job->data.size();++i){
                        size_t a=i*n/job->data.size(),b=std::min(n,std::max(a+1,(i+1)*n/job->data.size()));
                        float lo=1,hi=-1;
                        for(auto& ch:data)for(size_t j=a;j<b;++j){float v=std::clamp(ch[j],-1.f,1.f);lo=std::min(lo,v);hi=std::max(hi,v);}
                        job->data[i]={lo,hi};
                    }
                }catch(const std::exception& ex){job->error=QString::fromUtf8(ex.what());}
                job->done=true;
            });
        }catch(const std::exception& ex){job->error=QString::fromUtf8(ex.what());job->done=true;}
        connect(&timer_,&QTimer::timeout,this,[this]{
            if(!preview_->done.load())return;
            timer_.stop();if(preview_->worker.joinable())preview_->worker.join();
            if(preview_->error.isEmpty()){wave_->setOverview(preview_->data);info_->setText(QString("%1 seconds · drag trim markers").arg(preview_->seconds,0,'f',3));}
            else{wave_->setFailed();info_->setText(preview_->error);}
            preview_.reset();
        });timer_.start(40);
    }
    ~SongSamplerDialog()override{timer_.stop();preview_.reset();}
};
}
