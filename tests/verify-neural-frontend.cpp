#include <obs-module.h>
#include <obs-frontend-api.h>
#include <QApplication>
#include <QComboBox>
#include <QDialog>
#include <QFile>
#include <QTimer>
#include <QLabel>
#include <QPlainTextEdit>
OBS_DECLARE_MODULE()
namespace {
obs_source_t *source=nullptr,*filter=nullptr;
int failures=0;
void check(const char* name,bool ok){blog(ok?LOG_INFO:LOG_ERROR,"NEURAL_FRONTEND %s=%d",name,int(ok));if(!ok)++failures;}
void finish(){
 for(auto* w:QApplication::topLevelWidgets())if(auto* d=qobject_cast<QDialog*>(w);d&&d->isVisible())d->close();
 if(source&&filter)obs_source_filter_remove(source,filter);
 if(filter)obs_source_release(filter);
 if(source){obs_source_remove(source);obs_source_release(source);}
 QFile receipt(QString::fromLocal8Bit(qgetenv("HYPERDSP_FRONTEND_EVIDENCE"))+"/receipt");
 if(receipt.open(QIODevice::WriteOnly))receipt.write(failures?"FAIL\n":"PASS\n");
 if(auto* main=static_cast<QWidget*>(obs_frontend_get_main_window()))main->close();
}
void editGraph(bool invalid){
 QPlainTextEdit* edit=nullptr;
 for(auto* w:QApplication::allWidgets())if(auto* e=qobject_cast<QPlainTextEdit*>(w);e&&qobject_cast<QDialog*>(e->window())&&e->window()->isVisible()&&
    (e->toPlainText().contains("\"nodes\"")||e->toPlainText()=="invalid graph")){edit=e;break;}
 check("graph_editor",edit!=nullptr);
 if(!edit){finish();return;}
 const QString json=invalid?"invalid graph":"{\"schema\":1,\"nodes\":[],\"output\":-1}";
 edit->setPlainText(json);
 QTimer::singleShot(1000,qApp,[invalid,json]{
  auto* s=obs_source_get_settings(filter);
  check("graph_edit_applied",QString::fromUtf8(obs_data_get_string(s,"graph_json"))==json);
  obs_data_release(s);
  bool error=false;
  for(auto* w:QApplication::allWidgets())if(auto* l=qobject_cast<QLabel*>(w);l&&l->isVisible()&&l->text().startsWith("Graph error:")){error=true;break;}
  check("graph_status_matches",error==invalid);
  if(invalid)editGraph(false);else finish();
 });
}
void graphFixture(){
 for(auto* w:QApplication::topLevelWidgets())if(auto* d=qobject_cast<QDialog*>(w);d&&d->isVisible())d->close();
 obs_source_filter_remove(source,filter);obs_source_release(filter);
 filter=obs_source_create_private("hyperdsp_graph_filter","Graph refresh regression fixture",nullptr);
 check("graph_fixture",filter!=nullptr);
 if(!filter){finish();return;}
 obs_source_filter_add(source,filter);
 QTimer::singleShot(200,qApp,[]{
  obs_frontend_open_source_filters(source);
  QTimer::singleShot(850,qApp,[]{editGraph(true);});
 });
}
void select(int mode){
 QComboBox* model=nullptr;
 for(auto* w:QApplication::allWidgets())if(auto* c=qobject_cast<QComboBox*>(w);c&&c->isVisible()&&c->findText("NNComp RNN 8")>=0&&c->findText("NNComp LSTM 8")>=0){model=c;break;}
 check("model_dropdown",model!=nullptr);
 if(!model){finish();return;}
 const char* names[]={"Bypass","NNComp RNN 8","NNComp GRU 8","NNComp LSTM 8"};
 const auto index=model->findText(names[mode]);
 check("model_option",index>=0);
 if(index<0){finish();return;}
 model->setCurrentIndex(index);
 QTimer::singleShot(350,qApp,[mode]{
  auto* s=obs_source_get_settings(filter);check("model_selected",obs_data_get_int(s,"mode")==mode);obs_data_release(s);
  bool ready=false;
  for(auto* w:QApplication::allWidgets())if(auto* l=qobject_cast<QLabel*>(w);l&&l->isVisible()&&((l->text().contains("units,")&&l->text().contains("48 kHz"))||l->text().startsWith("Rejected:"))){ready=true;break;}
  check("status_visible",ready);
  if(mode<3)select(mode+1);else graphFixture();
 });
}
void run(){
 auto* scene=obs_frontend_get_current_scene();
 source=obs_source_create("hyperdsp_midi_instrument","Neural frontend fixture",nullptr,nullptr);
 filter=obs_source_create_private("hyperdsp_neural_filter","Neural regression fixture",nullptr);
 check("fixture",scene&&source&&filter);
 if(!scene||!source||!filter){if(scene)obs_source_release(scene);finish();return;}
 obs_scene_add(obs_scene_from_source(scene),source);obs_source_release(scene);obs_source_filter_add(source,filter);
 obs_frontend_open_source_filters(source);
 QTimer::singleShot(850,qApp,[]{select(1);});
}
void event(enum obs_frontend_event e,void*){if(e==OBS_FRONTEND_EVENT_FINISHED_LOADING)QTimer::singleShot(900,qApp,run);}
}
bool obs_module_load(){obs_frontend_add_event_callback(event,nullptr);return true;}
void obs_module_unload(){obs_frontend_remove_event_callback(event,nullptr);}
