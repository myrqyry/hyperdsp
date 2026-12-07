#include "instrument_keyboard.hpp"
#include "controls/piano_keys.hpp"
#include "instrument_visuals.hpp"
#include <obs-module.h>
#include <callback/calldata.h>
#include <QApplication>
#include <QDialog>
#include <QPointer>
#include <QLabel>
#include <QSpinBox>
#include <QFormLayout>
#include <QVBoxLayout>
#include <QTimer>
#include <QThread>
#include <QShowEvent>
#include <QHideEvent>
#include <algorithm>
#include <array>
#include <vector>
namespace hyperdsp {
namespace {
class KeyboardDialog final:public QDialog {
    obs_weak_source_t* weak_;
    ui::PianoKeys* keys_=nullptr;
    QSpinBox *octave_,*channel_,*velocity_;
    QLabel* status_;
    InstrumentVisuals* visuals_=nullptr;
    QTimer timer_;
    struct Note{int pitch=-1,channel=0;};
    std::array<Note,24> notes_{};
    bool send(int status,int note,int value){
        auto* source=obs_weak_source_get_source(weak_);if(!source)return false;
        calldata_t d;calldata_init(&d);calldata_set_int(&d,"status",status);
        calldata_set_int(&d,"data1",note);calldata_set_int(&d,"data2",value);
        bool ok=!obs_source_removed(source)&&proc_handler_call(obs_source_get_proc_handler(source),"hyperdsp_instrument_midi_v1",&d)&&calldata_bool(&d,"accepted");
        calldata_free(&d);obs_source_release(source);return ok;
    }
    bool note(unsigned i,bool on){
        auto& n=notes_[i];
        if(on){
            const int pitch=12*(octave_->value()+1)+int(i),ch=channel_->value()-1;
            if(pitch>127||!send(0x90|ch,pitch,velocity_->value()))return false;
            n={pitch,ch};return true;
        }
        if(n.pitch>=0){auto old=n;n={};return send(0x80|old.channel,old.pitch,0);}
        return true;
    }
    void poll(){
        auto* source=obs_weak_source_get_source(weak_);
        if(!source){close();return;}
        if(obs_source_removed(source)){obs_source_release(source);close();return;}
        setWindowTitle(QString("HyperDSP · %1 · Keyboard").arg(QString::fromUtf8(obs_source_get_name(source))));
        calldata_t d;calldata_init(&d);
        bool ready=obs_source_enabled(source)&&obs_source_active(source)&&proc_handler_call(obs_source_get_proc_handler(source),"hyperdsp_instrument_status_v1",&d)&&calldata_bool(&d,"ready");
        auto text=QString::fromUtf8(calldata_string(&d,"status")?calldata_string(&d,"status"):"");
        calldata_free(&d);if(visuals_)visuals_->poll(source);obs_source_release(source);
        keys_->setEnabled(ready);status_->setText(ready?text:"Instrument must be active and ready · "+text);
    }
    void labels(){
        constexpr const char* names[]={"C","C#","D","D#","E","F","F#","G","G#","A","A#","B"};
        for(unsigned i=0;i<keys_->count();++i){
            auto name=QString("%1%2").arg(names[i%12]).arg(octave_->value()+int(i/12));
            keys_->button(i)->setText(name);keys_->button(i)->setAccessibleName("Play "+name);
        }
    }
public:
    explicit KeyboardDialog(obs_source_t* source):weak_(obs_source_get_weak_source(source)){
        setObjectName("hyperdspInstrumentKeyboard");setAttribute(Qt::WA_DeleteOnClose);setModal(false);
        auto* layout=new QVBoxLayout(this);
        status_=new QLabel;status_->setWordWrap(true);layout->addWidget(status_);
        auto* form=new QFormLayout;
        auto spin=[&](const char* name,const char* label,int min,int max,int value){
            auto* s=new QSpinBox;s->setObjectName(name);s->setRange(min,max);s->setValue(value);form->addRow(label,s);return s;
        };
        octave_=spin("keyboardOctave","Starting octave",0,7,4);
        channel_=spin("keyboardChannel","MIDI channel",1,16,16);
        velocity_=spin("keyboardVelocity","Velocity",1,127,100);
        layout->addLayout(form);
        auto* hint=new QLabel("Hold a key to play through the actual OBS source. Use a channel not shared with your external keyboard. Notes release on hide or focus loss.");
        hint->setWordWrap(true);layout->addWidget(hint);
        keys_=new ui::PianoKeys(ui::PianoKeys::Mode::Momentary,24,this);
        keys_->setAction([this](unsigned i,bool on){return note(i,on);});
        layout->addWidget(keys_);
        visuals_=new InstrumentVisuals(source,this);layout->addWidget(visuals_);
        connect(octave_,qOverload<int>(&QSpinBox::valueChanged),this,[this](int){keys_->releaseAll();labels();});
        connect(channel_,qOverload<int>(&QSpinBox::valueChanged),this,[this](int){keys_->releaseAll();});
        labels();keys_->setEnabled(false);
        timer_.setInterval(100);connect(&timer_,&QTimer::timeout,this,[this]{poll();});
        resize(820,sizeHint().height());
    }
    ~KeyboardDialog()override{keys_->releaseAll();keys_->setAction({});obs_weak_source_release(weak_);}
    bool matches(obs_source_t* source){auto* w=obs_source_get_weak_source(source);bool same=w==weak_;obs_weak_source_release(w);return same;}
protected:
    void showEvent(QShowEvent* e)override{QDialog::showEvent(e);poll();timer_.start();}
    void hideEvent(QHideEvent* e)override{timer_.stop();keys_->releaseAll();QDialog::hideEvent(e);}
    bool event(QEvent* e)override{
        if(e->type()==QEvent::WindowDeactivate&&keys_)keys_->releaseAll();
        return QDialog::event(e);
    }
};
std::vector<QPointer<KeyboardDialog>> dialogs;
}
void show_instrument_keyboard(obs_source_t* source){
    auto* app=qobject_cast<QApplication*>(QCoreApplication::instance());
    if(!source||!app||QThread::currentThread()!=app->thread())return;
    std::erase_if(dialogs,[](const auto& d){return d.isNull();});
    for(auto& d:dialogs)if(d&&d->matches(source)){d->show();d->raise();d->activateWindow();return;}
    auto* dialog=new KeyboardDialog(source);dialogs.emplace_back(dialog);dialog->show();
}
void close_instrument_keyboards(){for(auto& d:dialogs)if(d)delete d.data();dialogs.clear();}
}
