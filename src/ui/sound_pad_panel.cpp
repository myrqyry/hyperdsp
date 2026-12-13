#include "sound_pad_panel.hpp"
#ifdef HYPERDSP_WITH_SOUNDCN
#include "soundcn_browser.hpp"
#endif
#include <QMenu>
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
#include <map>
namespace hyperdsp {
namespace {
class Panel final:public QWidget{
    obs_weak_source_t* weak_;
    std::array<QPushButton*,16> pads_{};
    QTimer timer_;
    QLabel* status_;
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
    void assign(int i){
        QMenu menu(this);
        auto* local=menu.addAction("Choose local WAV…");
#ifdef HYPERDSP_WITH_SOUNDCN
        auto* library=menu.addAction("Browse Soundcn…");
#endif
        auto* clear=menu.addAction("Clear pad");
        auto* chosen=menu.exec(QCursor::pos());
        if(chosen==local){auto path=QFileDialog::getOpenFileName(this,"Assign sample",QString(),"WAV audio (*.wav)");if(!path.isEmpty())assignPath(i,path);}
#ifdef HYPERDSP_WITH_SOUNDCN
        else if(chosen==library){QPointer<Panel> safe(this);open_soundcn_browser(this,[safe,i](const QString& path){if(safe)safe->assignPath(i,path);});}
#endif
        else if(chosen==clear)assignPath(i,QString());
    }
    void refresh(){
        auto* s=acquire();
        if(!s){setEnabled(false);status_->setText("Source removed");return;}
        auto* data=obs_source_get_settings(s);
        bool active=obs_source_active(s)&&obs_source_enabled(s);
        status_->setText(active?"Click to play · Right-click to assign samples":"Source inactive · Right-click to assign samples");
        for(int i=0;i<16;++i){
            auto path=QString::fromUtf8(obs_data_get_string(data,("pad_"+std::to_string(i)).c_str()));
            calldata_t d;calldata_init(&d);calldata_set_int(&d,"pad",i);
            bool ready=proc_handler_call(obs_source_get_proc_handler(s),"hyperdsp_pad_status_v1",&d)&&calldata_bool(&d,"ready");calldata_free(&d);
            auto label=path.isEmpty()?QString("Empty"):QFileInfo(path).completeBaseName();
            pads_[i]->setText(QString("%1\n%2").arg(i+1).arg(label.left(24)));
            pads_[i]->setToolTip(path.isEmpty()?"Assign a sample with right-click":path+(ready?"":" · Loading or unavailable"));
        }
        obs_data_release(data);obs_source_release(s);
    }
public:
    explicit Panel(obs_source_t* s):weak_(obs_source_get_weak_source(s)){
        auto* layout=new QVBoxLayout(this);status_=new QLabel;status_->setWordWrap(true);layout->addWidget(status_);
        auto* grid=new QGridLayout;layout->addLayout(grid);
        for(int i=0;i<16;++i){
            auto* b=new QPushButton; pads_[i]=b;b->setObjectName(QString("hyperdspPad%1").arg(i));b->setMinimumHeight(48);
            b->setContextMenuPolicy(Qt::CustomContextMenu);
            connect(b,&QPushButton::pressed,this,[this,i]{trigger(i);});
            connect(b,&QPushButton::customContextMenuRequested,this,[this,i]{assign(i);});
            grid->addWidget(b,i/4,i%4);
        }
        auto* stop=new QPushButton("Stop all");layout->addWidget(stop);
        connect(stop,&QPushButton::clicked,this,[this]{auto* s=acquire();if(s){calldata_t d;calldata_init(&d);proc_handler_call(obs_source_get_proc_handler(s),"hyperdsp_pad_stop_v1",&d);calldata_free(&d);obs_source_release(s);}});
        connect(&timer_,&QTimer::timeout,this,[this]{if(isVisible())refresh();});timer_.start(250);refresh();
    }
    ~Panel()override{obs_weak_source_release(weak_);}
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
