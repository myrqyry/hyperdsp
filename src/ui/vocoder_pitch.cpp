#include "vocoder_pitch.hpp"
#include "framework/dsp/pitch_tracker.hpp"
#include <obs-module.h>
#include <callback/proc.h>
#include <callback/calldata.h>
#include <QApplication>
#include <QDialog>
#include <QGridLayout>
#include <QLabel>
#include <QPushButton>
#include <QPointer>
#include <QShowEvent>
#include <QHideEvent>
#include <QSignalBlocker>
#include <QThread>
#include <QTimer>
#include <QVBoxLayout>
#include <vector>

namespace hyperdsp {
namespace {
constexpr const char* keys[]={"note_c","note_cs","note_d","note_ds","note_e","note_f","note_fs","note_g","note_gs","note_a","note_as","note_b"};
constexpr const char* names[]={"C","C#","D","D#","E","F","F#","G","G#","A","A#","B"};
int midi(double hz,double tuning){
    return std::isfinite(hz)&&hz>0?int(std::round(69+12*std::log2(hz/tuning))):-1;
}
QString note(double hz,double tuning){
    int n=midi(hz,tuning);
    if(n<0)return QStringLiteral("—");
    return QString("%1%2 · %3 Hz").arg(names[n%12]).arg(n/12-1).arg(hz,0,'f',1);
}
unsigned raw_mask(obs_data_t* settings){
    unsigned mask=0;
    for(unsigned i=0;i<12;++i)if(obs_data_get_bool(settings,keys[i]))mask|=1u<<i;
    return mask;
}
unsigned selection(obs_data_t* settings){
    unsigned scale=unsigned(std::clamp<int64_t>(obs_data_get_int(settings,"scale"),0,5));
    if(scale==5)return raw_mask(settings);
    unsigned root=unsigned(std::clamp<int64_t>(obs_data_get_int(settings,"root"),0,11));
    const unsigned mask=scale_masks[scale];
    return ((mask<<root)|(mask>>(12-root)))&0xfff;
}
class PitchDialog final:public QDialog {
    obs_weak_source_t* weak_;
    QLabel *status_,*detected_,*target_,*carrier_,*selection_,*consonants_;
    std::array<QPushButton*,12> buttons_{};
    QTimer timer_;
    void toggle(unsigned i,bool on){
        auto* source=obs_weak_source_get_source(weak_);
        if(!source)return;
        auto* current=obs_source_get_settings(source);
        unsigned mask=selection(current);
        obs_data_release(current);
        if(on)mask|=1u<<i;else mask&=~(1u<<i);
        auto* patch=obs_data_create();
        obs_data_set_int(patch,"scale",5);
        for(unsigned j=0;j<12;++j)obs_data_set_bool(patch,keys[j],bool(mask&(1u<<j)));
        obs_source_update(source,patch);obs_data_release(patch);
        obs_source_update_properties(source);obs_source_release(source);
        poll();
    }
    void poll(){
        auto* source=obs_weak_source_get_source(weak_);
        if(!source){close();return;}
        if(obs_source_removed(source)){obs_source_release(source);close();return;}
        setWindowTitle(QString("HyperDSP · %1 · Pitch").arg(QString::fromUtf8(obs_source_get_name(source))));
        auto* settings=obs_source_get_settings(source);
        const unsigned mask=selection(settings);
        const bool custom=obs_data_get_int(settings,"scale")==5;
        const double tuning=std::clamp(obs_data_get_double(settings,"tuning"),415.,466.);
        obs_data_release(settings);
        calldata_t d;calldata_init(&d);
        const bool ready=obs_source_enabled(source)&&proc_handler_call(obs_source_get_proc_handler(source),"hyperdsp_vocoder_pitch_v1",&d)&&calldata_bool(&d,"available");
        const bool voiced=ready&&calldata_bool(&d,"voiced"),pitched=ready&&calldata_bool(&d,"pitched");
        const double input=voiced?calldata_float(&d,"detected_hz"):0,goal=pitched?calldata_float(&d,"target_hz"):0,current=pitched?calldata_float(&d,"carrier_hz"):0;
        calldata_free(&d);
        calldata_init(&d);
        const bool excitationReady=ready&&proc_handler_call(obs_source_get_proc_handler(source),"hyperdsp_vocoder_excitation_v1",&d)&&calldata_bool(&d,"available");
        const double amount=excitationReady?calldata_float(&d,"consonant_mix"):0;
        calldata_free(&d);obs_source_release(source);
        consonants_->setText(excitationReady?QString("Automatic consonant excitation: %1%").arg(int(std::round(100*std::clamp(amount,0.,1.)))):QString("Automatic consonant excitation: —"));
        status_->setText(!ready?"Waiting for active vocoder audio":!pitched?"Live · noise carrier":voiced?"Live · tracking":"Live · no detected pitch");
        detected_->setText(note(input,tuning));target_->setText(note(goal,tuning));carrier_->setText(note(current,tuning));
        selection_->setText(!mask?"Custom · all off uses chromatic":custom?"Custom notes · ✓ allowed · click to toggle":"Scale preset · click a key to edit as custom");
        const int in=midi(input,tuning),out=midi(goal,tuning);
        for(unsigned i=0;i<12;++i){
            auto* b=buttons_[i];QSignalBlocker block(b);b->setChecked(bool(mask&(1u<<i)));
            QString marker;
            if(in>=0&&unsigned(in%12)==i)marker="Input";
            if(out>=0&&unsigned(out%12)==i)marker+=marker.isEmpty()?"Target":" / Target";
            const auto text=QString("%1 %2\n%3").arg(names[i],(mask&(1u<<i))?"✓":"–",marker.isEmpty()?QString(" "):marker);
            if(b->text()!=text)b->setText(text);
        }
    }
public:
    PitchDialog(obs_source_t* source):weak_(obs_source_get_weak_source(source)){
        setObjectName("hyperdspVocoderPitch");setAttribute(Qt::WA_DeleteOnClose);setModal(false);
        auto* layout=new QVBoxLayout(this);
        status_=new QLabel;status_->setObjectName("vocoderPitchStatus");layout->addWidget(status_);
        auto* readouts=new QGridLayout;
        auto label=[&](int column,const char* title,const char* id){
            auto* caption=new QLabel(title);auto* value=new QLabel("—");value->setObjectName(id);
            readouts->addWidget(caption,0,column);readouts->addWidget(value,1,column);readouts->setColumnStretch(column,1);return value;
        };
        detected_=label(0,"Detected","vocoderPitchDetected");
        target_=label(1,"Target","vocoderPitchTarget");
        carrier_=label(2,"Carrier (before vibrato)","vocoderPitchCarrier");
        layout->addLayout(readouts);
        consonants_=new QLabel;consonants_->setObjectName("vocoderConsonantMix");layout->addWidget(consonants_);
        selection_=new QLabel;selection_->setWordWrap(true);layout->addWidget(selection_);
        auto* keyboard=new QGridLayout;
        const int columns[]={0,1,2,3,4,6,7,8,9,10,11,12};
        const bool accidental[]={false,true,false,true,false,false,true,false,true,false,true,false};
        for(unsigned i=0;i<12;++i){
            auto* b=new QPushButton(QString("%1\n ").arg(names[i]));
            b->setObjectName(keys[i]);b->setCheckable(true);b->setAutoDefault(false);
            b->setAccessibleName(QString("Allow note %1").arg(names[i]));
            b->setToolTip(QString("Enable or disable %1 in custom note selection").arg(names[i]));
            b->setSizePolicy(QSizePolicy::MinimumExpanding,QSizePolicy::Preferred);
            buttons_[i]=b;keyboard->addWidget(b,accidental[i]?0:1,columns[i],1,2);
            connect(b,&QPushButton::clicked,this,[this,i](bool on){toggle(i,on);});
        }
        for(int i=0;i<14;++i)keyboard->setColumnStretch(i,1);
        layout->addLayout(keyboard);
        timer_.setInterval(50);connect(&timer_,&QTimer::timeout,this,[this]{poll();});
        resize(680,sizeHint().height());
    }
    ~PitchDialog()override{obs_weak_source_release(weak_);}
    bool matches(obs_source_t* source){auto* weak=obs_source_get_weak_source(source);bool same=weak==weak_;obs_weak_source_release(weak);return same;}
protected:
    void showEvent(QShowEvent* e)override{QDialog::showEvent(e);poll();timer_.start();}
    void hideEvent(QHideEvent* e)override{timer_.stop();QDialog::hideEvent(e);}
};
std::vector<QPointer<PitchDialog>> dialogs;
}
void show_vocoder_pitch(obs_source_t* source){
    auto* app=qobject_cast<QApplication*>(QCoreApplication::instance());
    if(!source||!app||QThread::currentThread()!=app->thread())return;
    std::erase_if(dialogs,[](const auto& d){return d.isNull();});
    for(auto& d:dialogs)if(d&&d->matches(source)){d->show();d->raise();d->activateWindow();return;}
    auto* dialog=new PitchDialog(source);dialogs.emplace_back(dialog);dialog->show();
}
void close_vocoder_pitch(){for(auto& d:dialogs)if(d)delete d.data();dialogs.clear();}
}
