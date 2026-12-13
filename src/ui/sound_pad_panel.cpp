#include "sound_pad_panel.hpp"
#ifdef HYPERDSP_WITH_SOUNDCN
#include "soundcn_browser.hpp"
#endif
#include <QMenu>
#include <QHideEvent>
#include <QComboBox>
#include <QSignalBlocker>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QDoubleSpinBox>
#include <QSpinBox>
#include <obs-module.h>
#include <obs-frontend-api.h>
#include <QApplication>
#include <QDockWidget>
#include <QGridLayout>
#include <QVBoxLayout>
#include <QPushButton>
#include <QFileInfo>
#include <QFileDialog>
#include <QPointer>
#include <QThread>
#include <QTimer>
#include <QLabel>
#include <array>
#include <algorithm>
#include <map>
namespace hyperdsp {
namespace {
class Panel final:public QWidget{
    obs_weak_source_t* weak_;
    std::array<QPushButton*,16> pads_{};
    QTimer timer_;
    QLabel* status_;
    QComboBox* banks_;
    int bank_=0;
    obs_source_t* acquire(){auto* s=obs_weak_source_get_source(weak_);if(s&&obs_source_removed(s)){obs_source_release(s);return nullptr;}return s;}
    void trigger(int i){
        auto* s=acquire();if(!s)return;
        calldata_t d;calldata_init(&d);calldata_set_int(&d,"pad",i);calldata_set_int(&d,"velocity",127);
        proc_handler_call(obs_source_get_proc_handler(s),"hyperdsp_pad_trigger_v1",&d);calldata_free(&d);obs_source_release(s);
    }
    void assignPath(int i,const QString& path){
        auto* s=acquire();if(!s)return;
        auto* data=obs_data_create();obs_data_set_string(data,("pad_"+std::to_string(i)).c_str(),path.toUtf8().constData());
        obs_source_update(s,data);obs_data_release(data);obs_source_release(s);refresh();
    }
    void learn(int i,bool repaint=true){
        auto* s=acquire();if(!s)return;
        calldata_t d;calldata_init(&d);calldata_set_int(&d,"pad",i);proc_handler_call(obs_source_get_proc_handler(s),"hyperdsp_pad_learn_v1",&d);calldata_free(&d);obs_source_release(s);if(repaint)refresh();
    }
    void editPad(int slot){
        auto* s=acquire();if(!s)return;
        auto* data=obs_source_get_settings(s);obs_source_release(s);
        const auto key=std::to_string(slot);
        QDialog dialog(this);dialog.setWindowTitle(QString("Pad %1%2 settings").arg(QChar('A'+slot/16)).arg(slot%16+1,2,10,QChar('0')));
        auto* form=new QFormLayout(&dialog);
        auto* gain=new QDoubleSpinBox;gain->setObjectName("padGain");gain->setRange(0,200);gain->setSuffix("%");gain->setValue(100*obs_data_get_double(data,("pad_gain_"+key).c_str()));
        auto* start=new QDoubleSpinBox;start->setObjectName("padTrimStart");start->setRange(0,99.9);start->setDecimals(1);start->setSuffix("%");start->setValue(obs_data_get_int(data,("pad_start_"+key).c_str())/10.);
        auto* end=new QDoubleSpinBox;end->setObjectName("padTrimEnd");end->setRange(.1,100);end->setDecimals(1);end->setSuffix("%");end->setValue(obs_data_get_int(data,("pad_end_"+key).c_str())/10.);
        auto* choke=new QSpinBox;choke->setObjectName("padChoke");choke->setRange(0,16);choke->setSpecialValueText("Off");choke->setValue(int(obs_data_get_int(data,("pad_choke_"+key).c_str())));
        obs_data_release(data);
        end->setMinimum(start->value()+.1);
        connect(start,qOverload<double>(&QDoubleSpinBox::valueChanged),end,[end](double v){end->setMinimum(v+.1);});
        form->addRow("Gain",gain);form->addRow("Trim start",start);form->addRow("Trim end",end);form->addRow("Choke group",choke);
        auto* buttons=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel);
        connect(buttons,&QDialogButtonBox::accepted,&dialog,&QDialog::accept);connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);form->addRow(buttons);
        if(dialog.exec()!=QDialog::Accepted)return;
        s=acquire();if(!s)return;data=obs_data_create();
        obs_data_set_double(data,("pad_gain_"+key).c_str(),gain->value()/100.);
        obs_data_set_int(data,("pad_start_"+key).c_str(),qRound(start->value()*10));
        obs_data_set_int(data,("pad_end_"+key).c_str(),qRound(end->value()*10));
        obs_data_set_int(data,("pad_choke_"+key).c_str(),choke->value());
        obs_source_update(s,data);obs_data_release(data);obs_source_release(s);refresh();
    }
    void selectBank(int bank){
        if(bank<0||bank>=4)return;
        auto* s=acquire();if(!s)return;
        auto* data=obs_data_create();obs_data_set_int(data,"pad_bank",bank);obs_source_update(s,data);obs_data_release(data);obs_source_release(s);refresh();
    }
    void assign(int i){
        const int selectedBank=bank_,slot=selectedBank*16+i;
        QMenu menu(this);
        auto* local=menu.addAction("Choose local WAV…");
#ifdef HYPERDSP_WITH_SOUNDCN
        auto* library=menu.addAction("Browse Soundcn…");
#endif
        auto* edit=menu.addAction("Pad settings…");
        menu.addSeparator();auto* midi=menu.addAction("Learn MIDI note…");auto* cancel=menu.addAction("Cancel MIDI learn");
        auto* clear=menu.addAction("Clear pad");
        auto* chosen=menu.exec(QCursor::pos());
        if(chosen==local){auto path=QFileDialog::getOpenFileName(this,"Assign sample",QString(),"WAV audio (*.wav)");if(!path.isEmpty())assignPath(slot,path);}
#ifdef HYPERDSP_WITH_SOUNDCN
        else if(chosen==library){QPointer<Panel> safe(this);open_soundcn_browser(this,[safe,slot](const QString& path){if(safe)safe->assignPath(slot,path);});}
#endif
        else if(chosen==edit)editPad(slot);
        else if(chosen==midi&&bank_==selectedBank)learn(i);else if(chosen==cancel)learn(-1);
        else if(chosen==clear)assignPath(slot,QString());
    }
    void refresh(){
        auto* s=acquire();
        if(!s){setEnabled(false);status_->setText("Source removed");return;}
        auto* data=obs_source_get_settings(s);
        bank_=int(std::clamp<int64_t>(obs_data_get_int(data,"pad_bank"),0,3));
        {QSignalBlocker block(banks_);banks_->setCurrentIndex(bank_);}
        bool active=obs_source_active(s)&&obs_source_enabled(s);
        status_->setText(active?"Click to play · Right-click to assign samples":"Source inactive · Right-click to assign samples");
        calldata_t learning;calldata_init(&learning);int armed=-1;
        if(proc_handler_call(obs_source_get_proc_handler(s),"hyperdsp_pad_learning_v1",&learning))armed=int(calldata_int(&learning,"pad"));calldata_free(&learning);
        if(armed>=0)status_->setText(QString("Pad %1: play a MIDI note (15 s) · Right-click to cancel").arg(armed+1));
        for(int i=0;i<16;++i){
            const int slot=bank_*16+i;auto path=QString::fromUtf8(obs_data_get_string(data,("pad_"+std::to_string(slot)).c_str()));
            calldata_t d;calldata_init(&d);calldata_set_int(&d,"pad",i);
            bool ready=proc_handler_call(obs_source_get_proc_handler(s),"hyperdsp_pad_status_v1",&d)&&calldata_bool(&d,"ready");calldata_free(&d);
            auto label=path.isEmpty()?QString("Empty"):QFileInfo(path).completeBaseName();
            const auto suffix=std::to_string(slot);const auto note=obs_data_get_int(data,("midi_note_"+suffix).c_str()),ch=obs_data_get_int(data,("midi_channel_"+suffix).c_str());
            auto mapping=note<0?QString("MIDI off"):QString("%1 · %2").arg(note).arg(ch?QString("Ch %1").arg(ch):QString("Any"));
            pads_[i]->setMinimumHeight(std::max(64,3*pads_[i]->fontMetrics().lineSpacing()+16));
            pads_[i]->setText(QString("%1%2\n%3\n%4").arg(QChar('A'+bank_)).arg(i+1,2,10,QChar('0')).arg(label.left(24)).arg(armed==i?QString("Learning…"):mapping));
            pads_[i]->setToolTip((path.isEmpty()?QString("Assign a sample with right-click"):path+(ready?"":" · Loading or unavailable"))+"\n"+mapping);
        }
        obs_data_release(data);obs_source_release(s);
    }
protected:
    void hideEvent(QHideEvent* event)override{learn(-1,false);QWidget::hideEvent(event);}
public:
    explicit Panel(obs_source_t* s):weak_(obs_source_get_weak_source(s)){
        auto* layout=new QVBoxLayout(this);status_=new QLabel;status_->setWordWrap(true);layout->addWidget(status_);
        banks_=new QComboBox; banks_->setObjectName("hyperdspPadBank");banks_->setAccessibleName("Sound Pad bank");
        banks_->addItems({"Bank A","Bank B","Bank C","Bank D"});layout->addWidget(banks_);
        connect(banks_,qOverload<int>(&QComboBox::currentIndexChanged),this,[this](int bank){selectBank(bank);});
        auto* grid=new QGridLayout;layout->addLayout(grid);
        for(int i=0;i<16;++i){
            auto* b=new QPushButton; pads_[i]=b;b->setObjectName(QString("hyperdspPad%1").arg(i));b->setMinimumHeight(std::max(64,3*b->fontMetrics().lineSpacing()+16));
            b->setContextMenuPolicy(Qt::CustomContextMenu);
            connect(b,&QPushButton::pressed,this,[this,i]{trigger(i);});
            connect(b,&QPushButton::customContextMenuRequested,this,[this,i]{assign(i);});
            grid->addWidget(b,i/4,i%4);
        }
        auto* stop=new QPushButton("Stop all");layout->addWidget(stop);
        connect(stop,&QPushButton::clicked,this,[this]{auto* s=acquire();if(s){calldata_t d;calldata_init(&d);proc_handler_call(obs_source_get_proc_handler(s),"hyperdsp_pad_stop_v1",&d);calldata_free(&d);obs_source_release(s);}});
        connect(&timer_,&QTimer::timeout,this,[this]{if(isVisible())refresh();});timer_.start(250);refresh();
    }
    ~Panel()override{learn(-1,false);obs_weak_source_release(weak_);}
    bool matches(obs_source_t* s){auto* w=obs_source_get_weak_source(s);bool same=w==weak_;obs_weak_source_release(w);return same;}
};
std::map<QString,QPointer<Panel>> panels;
bool panelEvents=false;
void panelEvent(enum obs_frontend_event event,void*){
    if(event==OBS_FRONTEND_EVENT_SCENE_COLLECTION_CHANGING||event==OBS_FRONTEND_EVENT_EXIT)close_sound_pads();
    if(event==OBS_FRONTEND_EVENT_EXIT)panelEvents=false;
}
}
bool show_sound_pad(obs_source_t* source){
    auto* app=qobject_cast<QApplication*>(QCoreApplication::instance());
    if(!source||!app||QThread::currentThread()!=app->thread()||!obs_frontend_get_main_window()||obs_source_removed(source))return false;
    if(!panelEvents){obs_frontend_add_event_callback(panelEvent,nullptr);panelEvents=true;}
    auto id=QString("hyperdsp.sound_pad.")+QString::fromUtf8(obs_source_get_uuid(source));
    auto& panel=panels[id];
    if(panel&&!panel->matches(source)){obs_frontend_remove_dock(id.toUtf8().constData());if(panel)delete panel.data();panel=nullptr;}
    if(!panel){
        auto* widget=new Panel(source);
        auto title=QString("Sound Pad · ")+QString::fromUtf8(obs_source_get_name(source));
        if(!obs_frontend_add_dock_by_id(id.toUtf8().constData(),title.toUtf8().constData(),widget)){delete widget;panels.erase(id);return false;}
        panel=widget;
    }
    for(auto* w=panel->parentWidget();w;w=w->parentWidget())if(auto* dock=qobject_cast<QDockWidget*>(w)){dock->show();dock->raise();break;}
    panel->show();return true;
}
void close_sound_pads(){for(auto& [id,p]:panels){if(p){obs_frontend_remove_dock(id.toUtf8().constData());if(p)delete p.data();}}panels.clear();}
void unregister_sound_pads(){close_sound_pads();if(panelEvents){obs_frontend_remove_event_callback(panelEvent,nullptr);panelEvents=false;}}
}
