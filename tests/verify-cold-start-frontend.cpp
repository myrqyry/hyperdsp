// Optional actual OBS frontend qualification: isolated host, real native filter
// dialog button dispatch and exact graph filter selection; no live profile.
#include <obs-module.h>
#include <obs-frontend-api.h>
#include <QApplication>
#include <QComboBox>
#include <QDockWidget>
#include <QFile>
#include <QPointer>
#include <QPushButton>
#include <QTimer>
#include <QLabel>
#include <QStringList>
#include <QDialog>
#include <string>
#include <memory>
OBS_DECLARE_MODULE()
namespace {
obs_source_t* sources[2]{},*filters[2]{};
int failures=0;
QString evidence;
void check(const char* name,bool ok){
    blog(ok?LOG_INFO:LOG_ERROR,"COLD_FRONTEND %s=%d",name,int(ok));if(!ok)++failures;
}
QWidget* builder(){
    for(auto* w:QApplication::allWidgets())if(w->objectName()=="hyperdspEffectBuilder")return w;
    return nullptr;
}
std::string graph(obs_source_t* source){
    auto* settings=obs_source_get_settings(source);std::string json=obs_data_get_string(settings,"graph_json");obs_data_release(settings);return json;
}
void finish(){
    for(auto* w:QApplication::topLevelWidgets())if(auto* dialog=qobject_cast<QDialog*>(w);dialog&&dialog->isVisible())dialog->close();
    for(int i=0;i<2;++i){
        if(sources[i]&&filters[i])obs_source_filter_remove(sources[i],filters[i]);
        if(filters[i])obs_source_release(filters[i]);
        if(sources[i]){obs_source_remove(sources[i]);obs_source_release(sources[i]);}
    }
    QFile receipt(evidence+"/receipt");
    if(receipt.open(QIODevice::WriteOnly))receipt.write(failures?"FAIL\n":"PASS\n");
    auto* main=static_cast<QWidget*>(obs_frontend_get_main_window());if(main)main->close();
}
void checkClap(){
    for(auto* w:QApplication::topLevelWidgets())if(auto* dialog=qobject_cast<QDialog*>(w);dialog&&dialog->isVisible())dialog->close();
    auto* settings=obs_source_get_settings(sources[1]);obs_data_set_int(settings,"engine",1002);
    obs_source_update(sources[1],settings);obs_data_release(settings);
    QTimer::singleShot(300,qApp,[]{
        obs_frontend_open_source_properties(sources[1]);
        QTimer::singleShot(850,qApp,[]{
            QPushButton* scan=nullptr;
            for(auto* w:QApplication::allWidgets())if(auto* b=qobject_cast<QPushButton*>(w);b&&b->isVisible()&&b->text()=="Scan CLAP"&&qobject_cast<QDialog*>(b->window())&&b->window()->windowTitle().contains("Cold start fixture 2")){scan=b;break;}
            check("native_clap_scan_button",scan!=nullptr);
            if(!scan){finish();return;}
            QPointer<QWidget> properties=scan->window();
            blog(LOG_INFO,"CLAP native window: %s",qPrintable(properties->windowTitle()));
            scan->click();
            auto* poll=new QTimer(qApp);poll->setInterval(100);
            auto count=std::make_shared<int>(0);
            QObject::connect(poll,&QTimer::timeout,qApp,[poll,count,properties]{
                QComboBox* found=nullptr;
                if(properties)for(auto* c:properties->findChildren<QComboBox*>())if(c->isVisible()&&c->findText("Fixture synth")>=0){found=c;break;}
                if(!found&&++*count<100)return;
                poll->stop();poll->deleteLater();
                check("clap_catalog_auto_populated",found!=nullptr);
                auto* settings=obs_source_get_settings(sources[1]);
                check("no_implicit_clap_selection",std::string(obs_data_get_string(settings,"clap_id")).empty());obs_data_release(settings);
                if(found)found->window()->grab().save(evidence+"/clap-catalog.png");
                finish();
            });
            poll->start();
        });
    });
}
void run(){
    evidence=QString::fromLocal8Bit(qgetenv("HYPERDSP_FRONTEND_EVIDENCE"));
    auto* scene=obs_frontend_get_current_scene();
    check("scene",scene!=nullptr);
    if(!scene){finish();return;}
    for(int i=0;i<2;++i){
        auto name=std::string("Cold start fixture ")+std::to_string(i+1);
        sources[i]=obs_source_create("hyperdsp_midi_instrument",name.c_str(),nullptr,nullptr);
        auto filterName=std::string("Graph fixture ")+std::to_string(i+1);
        filters[i]=obs_source_create_private("hyperdsp_graph_filter",filterName.c_str(),nullptr);
        if(sources[i]&&filters[i]){
            obs_scene_add(obs_scene_from_source(scene),sources[i]);obs_source_filter_add(sources[i],filters[i]);
        }
    }
    obs_source_release(scene);
    auto* w=builder();check("registered_dock",w&&sources[0]&&sources[1]&&filters[0]&&filters[1]);
    if(!w||!sources[0]||!sources[1]||!filters[0]||!filters[1]){finish();return;}
    auto* settings=obs_source_get_settings(sources[1]);
    check("built_in_default",obs_data_get_int(settings,"engine")==1000);obs_data_release(settings);
    for(auto* p=w->parentWidget();p;p=p->parentWidget())if(auto* host=qobject_cast<QDockWidget*>(p)){host->hide();break;}
    obs_frontend_open_source_filters(sources[1]);
    QTimer::singleShot(850,qApp,[]{
        QPushButton* open=nullptr;
        for(auto* w:QApplication::allWidgets())if(auto* b=qobject_cast<QPushButton*>(w);b&&b->isVisible()&&b->text()=="Open Effect Builder"){open=b;break;}
        check("native_filter_button",open!=nullptr);
        if(!open){finish();return;}
        auto* window=open->window();window->grab().save(evidence+"/graph-properties.png");
        auto before=graph(filters[1]);
        open->click();
        QTimer::singleShot(300,qApp,[before]{
            auto* w=builder();auto* target=w?w->findChild<QComboBox*>("target"):nullptr;
            const auto actual=target?target->currentData().toStringList():QStringList{};
            const QStringList expected{QString::fromUtf8(obs_source_get_uuid(sources[1])),QString::fromUtf8(obs_source_get_uuid(filters[1]))};
            check("dock_visible",w&&w->isVisible());
            check("exact_filter_uuid",actual==expected);
            check("live_graph_unchanged",graph(filters[1])==before);
            if(w)w->grab().save(evidence+"/effect-builder.png");
            checkClap();
        });
    });
}
void event(enum obs_frontend_event e,void*){if(e==OBS_FRONTEND_EVENT_FINISHED_LOADING)QTimer::singleShot(900,qApp,run);}
}
bool obs_module_load(){obs_frontend_add_event_callback(event,nullptr);return true;}
void obs_module_unload(){obs_frontend_remove_event_callback(event,nullptr);}
