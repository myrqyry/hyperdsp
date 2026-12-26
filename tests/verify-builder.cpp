#include <QProcess>
#include "ui/effect_builder.hpp"
#include "ui/builder_graph_edit.hpp"
#include "lv2-catalog.hpp"
#include <QApplication>
#include <QComboBox>
#include <QCheckBox>
#include <QPushButton>
#include <QMenu>
#include <QAction>
#include <QLineEdit>
#include <QListWidget>
#include <QGraphicsView>
#include <QGraphicsItem>
#include <QGraphicsScene>
#include <QGraphicsPathItem>
#include <QPalette>
#include <QGraphicsSimpleTextItem>
#include <QTableWidget>
#include <QLabel>
#include <QDoubleSpinBox>
#include <QJsonArray>
#include "widget-events.hpp"
#include <QTabWidget>
#include <QJsonObject>
#include <QJsonDocument>
#include <QFileDialog>
#include <QFileInfo>
#include <QTemporaryFile>
#include <QTemporaryDir>
#include <QDir>
#include <QDataStream>
#include <QTimer>
#include <obs-module.h>
#include <cstdio>
#include <cstdlib>
#include <util/platform.h>
#include <numbers>
#include <optional>
#include "framework/dsp/graph_monitor.hpp"
#include "framework/dsp/graph_preview.hpp"
#include "sound-signal-fixture.hpp"
#include "sight-signal-fixture.hpp"
static obs_module_t* loaded_module=nullptr;
extern "C" obs_module_t* obs_current_module(){return loaded_module;}
static const char* name(void*){return "Test audio";}
static void* create(obs_data_t*,obs_source_t*){return reinterpret_cast<void*>(1);}
static void destroy(void*){}
int main(int argc,char** argv){
    if(argc!=3)return 2;
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication app(argc,argv);
    WidgetEvents widget_events;
    if(!obs_startup("en-US",nullptr,nullptr))return 3;
    obs_audio_info ai{};ai.samples_per_sec=48000;ai.speakers=SPEAKERS_STEREO;
    if(!obs_reset_audio(&ai))return 4;
    obs_module_t* module=nullptr;
    if(obs_open_module(&module,argv[1],argv[2])!=MODULE_SUCCESS||!obs_init_module(module))return 5;
    loaded_module=module;
    obs_source_info fixture{.id="builder_test_audio",.type=OBS_SOURCE_TYPE_INPUT,.output_flags=OBS_SOURCE_AUDIO,.get_name=name,.create=create,.destroy=destroy};
    obs_register_source(&fixture);obs_register_source(&sound_fixture::info);obs_register_source(&sight_fixture::info);
    auto* source=obs_source_create("builder_test_audio","Builder test",nullptr,nullptr);
    auto* filter=obs_source_create_private("hyperdsp_graph_filter","Graph",nullptr);
    obs_source_filter_add(source,filter);
    bool ok=true;
    QTemporaryDir storage;
    {
        hyperdsp::EffectBuilder builder(nullptr,storage.path(),QString::fromUtf8(argv[2])+"/examples/graphs");
        builder.resize(880,620);builder.show();widget_events.qWait(40);
        auto* target=builder.findChild<QComboBox*>("target");
        auto* search=builder.findChild<QLineEdit*>("search");
        auto* library=builder.findChild<QListWidget*>("library");
        auto* add=builder.findChild<QPushButton*>("addNode");
        auto* apply=builder.findChild<QPushButton*>("applyGraph");
        auto* graph=builder.findChild<QGraphicsView*>("graph");
        ok=target&&search&&library&&add&&apply&&graph&&target->count()==1;
        if(ok){
            auto* other=obs_source_create_private("hyperdsp_graph_filter","Second graph",nullptr);
            obs_source_filter_add(source,other);
            const auto old=builder.draft();
            ok=builder.selectFilter(other)&&target->currentData().toStringList().value(1)==QString::fromUtf8(obs_source_get_uuid(other))&&builder.draft()==old;
            ok=builder.selectFilter(filter)&&target->currentData().toStringList().value(1)==QString::fromUtf8(obs_source_get_uuid(filter))&&ok;
            obs_source_filter_remove(source,other);obs_source_release(other);
            builder.selectFilter(filter);
            auto* props=obs_source_properties(filter);
            auto* first=obs_properties_first(props);
            ok=ok&&first&&std::string(obs_property_name(first))=="open_effect_builder";
            obs_properties_destroy(props);
#ifdef __linux__
            if(std::getenv("HYPERDSP_CLAP_CATALOG")){
                auto original=builder.draft();
                search->setText("Fixture gain clap");QApplication::processEvents();
                bool clap=library->count()==1&&builder.findChild<QPushButton*>("scanClapEffects");
                if(clap){
                    library->setCurrentRow(0);widget_events.mouseClick(add,Qt::LeftButton);
                    auto* value=builder.findChild<QDoubleSpinBox*>("param_param_17");
                    clap=value&&value->minimum()==0&&value->maximum()==2;
                    if(value)value->setValue(.5);
                    auto nodes=builder.draft().value("nodes").toArray();
                    clap=clap&&nodes.size()==1&&nodes[0].toObject().value("params").toObject().value("param_17").toDouble()==.5;
                    auto* appliedBefore=obs_source_get_settings(filter);
                    std::string acceptedBefore=obs_data_get_string(appliedBefore,"graph_json");obs_data_release(appliedBefore);
                    auto* native=builder.findChild<QPushButton*>("clapNativeEffectEditor");clap=clap&&native;
                    if(native&&qEnvironmentVariableIsSet("HYPERDSP_TEST_NATIVE_GUI")){
                        value->setValue(.25);
                        auto numeric=builder.draft();
                        native->click();
                        int clicked=QProcess::execute("python3",{QString::fromUtf8(argv[2])+"/tests/click-clap-editor.py"});
                        for(int i=0;i<250&&builder.findChild<QObject*>("clapNativeEditorJob");++i)widget_events.qWait(20);
                        auto state=hyperdsp::decode_clap_state(builder.draft().value("nodes").toArray()[0].toObject().value("clap_state").toString().toStdString());
                        double edited=0;if(state&&state->size()==sizeof(edited))std::memcpy(&edited,state->data(),sizeof(edited));
                        auto* live=obs_source_get_settings(filter);
                        bool gui=clicked==0&&edited==.75&&acceptedBefore==obs_data_get_string(live,"graph_json");
                        obs_data_release(live);
                        // Open the captured state, discard, and retain it unchanged.
                        auto captured=builder.draft();
                        native=builder.findChild<QPushButton*>("clapNativeEffectEditor");
                        if(native){
                            native->click();
                            clicked=QProcess::execute("python3",{QString::fromUtf8(argv[2])+"/tests/click-clap-editor.py","discard"});
                            for(int i=0;i<250&&builder.findChild<QObject*>("clapNativeEditorJob");++i)widget_events.qWait(20);
                            gui=gui&&clicked==0&&builder.draft()==captured;
                        }else gui=false;
                        std::printf("BUILDER_NATIVE_EDITOR_PASS=%d gain=%g\n",gui,edited);
                        clap=clap&&gui;
                        builder.setDraft(numeric);
                        auto* resetValue=builder.findChild<QDoubleSpinBox*>("param_param_17");if(resetValue)resetValue->setValue(.5);
                    }
                    auto* capture=builder.findChild<QPushButton*>("captureClapEffectState");
                    clap=clap&&capture;
                    if(capture){
                        capture->click();
                        for(int i=0;i<150&&!builder.draft().value("nodes").toArray()[0].toObject().contains("clap_state");++i)widget_events.qWait(20);
                        auto frozen=builder.draft().value("nodes").toArray()[0].toObject();
                        clap=clap&&frozen.value("clap_state").isString()&&frozen.value("params").toObject().isEmpty();
                        auto* reset=builder.findChild<QPushButton*>("clearClapEffectState");
                        clap=clap&&reset&&!builder.findChild<QDoubleSpinBox*>("param_param_17");
                        auto snapshot=builder.draft();
                        // Native state survives the existing preset document storage.
                        hyperdsp::BuilderStorage store(storage.filePath("state-preset-fixture"));
                        QString error;
                        auto saved=store.savePreset("CLAP native state",{snapshot,{},{}},error);
                        hyperdsp::BuilderDocument restored;
                        clap=clap&&!saved.isEmpty()&&store.readPreset(saved,restored,error)&&restored.graph==snapshot;
                        if(reset){reset->click();clap=clap&&!builder.draft().value("nodes").toArray()[0].toObject().contains("clap_state");}
                        builder.setDraft(snapshot);
                    }
                    auto* p=builder.findChild<QPushButton*>("runPreview");
                    auto* status=builder.findChild<QLabel*>("previewStatus");
                    auto* a=builder.findChild<QPushButton*>("renderAudition");
                    auto* astatus=builder.findChild<QLabel*>("auditionStatus");
                    auto* signal=builder.findChild<QComboBox*>("auditionSignal");
                    // Switch to the widget's containing tab, not a hidden button.
                    auto showPanel=[](QWidget* w){
                        if(!w)return false;
                        for(auto* page=w;page;page=page->parentWidget()){
                            auto* stack=page->parentWidget();
                            auto* tabs=stack?qobject_cast<QTabWidget*>(stack->parentWidget()):nullptr;
                            if(tabs&&tabs->indexOf(page)>=0){tabs->setCurrentWidget(page);return true;}
                        }
                        return false;
                    };
                    if(p&&status&&a&&astatus&&signal&&showPanel(p)){
                        p->click();
                        for(int i=0;i<150&&!p->isEnabled();++i)widget_events.qWait(20);
                        clap=clap&&p->isEnabled()&&status->text().startsWith("Tone");
                        clap=showPanel(a)&&clap;
                        signal->setCurrentIndex(0);a->click();
                        for(int i=0;i<150&&!a->isEnabled();++i)widget_events.qWait(20);
                        clap=clap&&a->isEnabled()&&astatus->text().startsWith("Ready");
                        auto* unchanged=obs_source_get_settings(filter);
                        clap=clap&&acceptedBefore==obs_data_get_string(unchanged,"graph_json");obs_data_release(unchanged);
                        showPanel(library);
                    }else clap=false;
                    widget_events.mouseClick(apply,Qt::LeftButton);
                    auto* applied=obs_source_get_settings(filter);
                    clap=clap&&std::string(obs_data_get_string(applied,"graph_json")).find("org.hyperdsp.test.gain")!=std::string::npos&&std::string(obs_data_get_string(applied,"graph_json")).find("clap_state")!=std::string::npos;
                    obs_data_release(applied);
                }
                std::printf("BUILDER_CLAP_PASS=%d\n",clap);
                if(!clap)return 10;
                builder.setDraft(original);
                widget_events.mouseClick(apply,Qt::LeftButton);
            }
#endif
#ifdef __linux__
            if(std::getenv("HYPERDSP_LV2_CATALOG")){
                auto original=builder.draft();
                const auto originalCatalog=qgetenv("HYPERDSP_LV2_CATALOG");
                const bool hadPath=qEnvironmentVariableIsSet("LV2_PATH");
                const auto originalPath=qgetenv("LV2_PATH");
                auto fixtures=hyperdsp::read_lv2_catalog();
                QTemporaryDir scanDir;
                auto* scan=builder.findChild<QPushButton*>("scanLv2Effects");
                auto* reload=builder.findChild<QPushButton*>("reloadEffects");
                bool scanned=fixtures.size()==2&&scanDir.isValid()&&scan&&reload;
                if(scanned){
                    auto path=scanDir.filePath("catalog.json");
                    qputenv("HYPERDSP_LV2_CATALOG",path.toUtf8());
                    qputenv("LV2_PATH",QByteArray::fromStdString(fixtures[0].path));
                    scan->click();
                    for(int i=0;i<250&&hyperdsp::CatalogScan::status().starts_with("Qualifying");++i)widget_events.qWait(20);
                    scanned=hyperdsp::CatalogScan::status().starts_with("Scan finished")&&QFileInfo::exists(path);
                    auto* catalogStatus=builder.findChild<QLabel*>("builderStatus");
                    for(int i=0;i<100&&catalogStatus&&!catalogStatus->text().contains("Catalog updated");++i)widget_events.qWait(20);
                    scanned=scanned&&catalogStatus&&catalogStatus->text().contains("Catalog updated")&&builder.draft()==original;
                    auto fresh=hyperdsp::read_lv2_catalog();
                    scanned=scanned&&fresh.size()==2&&fresh[0].effect_id()==fixtures[0].effect_id()&&fresh[1].effect_id()==fixtures[1].effect_id();
                    hyperdsp::CatalogScan::stop();
                    qputenv("HYPERDSP_LV2_CATALOG",originalCatalog);
                    if(hadPath)qputenv("LV2_PATH",originalPath);else qunsetenv("LV2_PATH");
                }
                std::printf("BUILDER_LV2_SCAN_PASS=%d\n",scanned);
                search->setText("HyperDSP LV2 gain");QApplication::processEvents();
                bool lv2=scanned&&library->count()==1;
                auto* before=obs_source_get_settings(filter);
                std::string acceptedBefore=obs_data_get_string(before,"graph_json");obs_data_release(before);
                if(lv2){
                    library->setCurrentRow(0);widget_events.mouseClick(add,Qt::LeftButton);
                    auto* value=builder.findChild<QDoubleSpinBox*>("param_gain");
                    auto* fault=builder.findChild<QDoubleSpinBox*>("param_fault");
                    lv2=value&&fault&&value->minimum()==0&&value->maximum()==2&&fault->decimals()==0;
                    auto* cv=builder.findChild<QDoubleSpinBox*>("param_cv");
                    lv2=lv2&&cv&&cv->minimum()==-1&&cv->maximum()==1&&
                        !builder.findChild<QWidget*>("param_sidechain")&&!builder.findChild<QWidget*>("param_cv_out");
                    if(cv)cv->setValue(.25);
                    auto* scaled=builder.findChild<QDoubleSpinBox*>("param_scaled");
                    auto* mode=builder.findChild<QComboBox*>("param_mode");
                    obs_audio_info ai{};obs_get_audio_info(&ai);
                    lv2=lv2&&scaled&&mode&&mode->count()==3&&mode->currentText()=="Normal"&&
                        std::abs(scaled->value()-ai.samples_per_sec*.25)<.001;
                    if(scaled)scaled->setValue(ai.samples_per_sec*.125);
                    if(mode)mode->setCurrentIndex(mode->findData(-1.0));
                    if(value)value->setValue(.5);
                    auto nodes=builder.draft().value("nodes").toArray();
                    auto saved=nodes[0].toObject().value("params").toObject();
                    lv2=lv2&&saved.value("scaled").toDouble()==.125&&saved.value("mode").toDouble()==-1&&saved.value("cv").toDouble()==.25;
                    lv2=lv2&&nodes.size()==1&&nodes[0].toObject().value("params").toObject().value("gain").toDouble()==.5;
                    auto* latch=builder.findChild<QDoubleSpinBox*>("param_latch");
                    auto* capture=builder.findChild<QPushButton*>("captureLv2EffectState");
                    lv2=lv2&&latch&&capture;
                    if(latch&&capture){
                        latch->setValue(.5);capture->click();
                        for(int i=0;i<150&&!builder.draft().value("nodes").toArray()[0].toObject().contains("lv2_state");++i)widget_events.qWait(20);
                        auto captured=builder.draft().value("nodes").toArray()[0].toObject();
                        lv2=lv2&&captured.value("lv2_state").isString()&&captured.value("params").toObject().value("latch").toDouble()==.5;
                        auto* newLatch=builder.findChild<QDoubleSpinBox*>("param_latch");
                        if(newLatch)newLatch->setValue(0);else lv2=false;
                        auto snapshot=builder.draft();
                        hyperdsp::BuilderStorage store(storage.filePath("lv2-state-preset-fixture"));QString error;
                        auto path=store.savePreset("LV2 state",{snapshot,{},{}},error);
                        hyperdsp::BuilderDocument restored;
                        lv2=lv2&&!path.isEmpty()&&store.readPreset(path,restored,error)&&restored.graph==snapshot;
                        auto* clear=builder.findChild<QPushButton*>("clearLv2EffectState");
                        if(clear){clear->click();lv2=lv2&&!builder.draft().value("nodes").toArray()[0].toObject().contains("lv2_state")&&builder.draft().value("nodes").toArray()[0].toObject().value("params").toObject().value("gain").toDouble()==.5;}else lv2=false;
                        builder.setDraft(snapshot);
                    }
                    std::printf("BUILDER_LV2_STATE_PASS=%d\n",lv2);
                    auto showPanel=[](QWidget* w){
                        for(auto* page=w;page;page=page->parentWidget()){
                            auto* stack=page->parentWidget();auto* tabs=stack?qobject_cast<QTabWidget*>(stack->parentWidget()):nullptr;
                            if(tabs&&tabs->indexOf(page)>=0){tabs->setCurrentWidget(page);return true;}
                        }
                        return false;
                    };
                    auto* preview=builder.findChild<QPushButton*>("runPreview");
                    auto* previewStatus=builder.findChild<QLabel*>("previewStatus");
                    auto* audition=builder.findChild<QPushButton*>("renderAudition");
                    auto* auditionStatus=builder.findChild<QLabel*>("auditionStatus");
                    auto* signal=builder.findChild<QComboBox*>("auditionSignal");
                    if(preview&&previewStatus&&audition&&auditionStatus&&signal&&showPanel(preview)){
                        preview->click();
                        for(int i=0;i<150&&!preview->isEnabled();++i)widget_events.qWait(20);
                        lv2=lv2&&preview->isEnabled()&&previewStatus->text().startsWith("Tone");
                        showPanel(audition);signal->setCurrentIndex(0);audition->click();
                        for(int i=0;i<150&&!audition->isEnabled();++i)widget_events.qWait(20);
                        lv2=lv2&&audition->isEnabled()&&auditionStatus->text().startsWith("Ready")&&auditionStatus->text().contains("latency unknown");
                        auto* unchanged=obs_source_get_settings(filter);
                        lv2=lv2&&acceptedBefore==obs_data_get_string(unchanged,"graph_json");obs_data_release(unchanged);
                        showPanel(library);
                    }else lv2=false;
                    widget_events.mouseClick(apply,Qt::LeftButton);
                    auto* applied=obs_source_get_settings(filter);
                    lv2=lv2&&std::string(obs_data_get_string(applied,"graph_json")).find("urn:hyperdsp:lv2:gain")!=std::string::npos&&std::string(obs_data_get_string(applied,"graph_json")).find("lv2_state")!=std::string::npos;
                    obs_data_release(applied);
                }
                std::printf("BUILDER_LV2_PASS=%d\n",lv2);
                if(!lv2)return 11;
                builder.setDraft(original);widget_events.mouseClick(apply,Qt::LeftButton);
            }
#endif
            if(std::getenv("HYPERDSP_CATALOG")){
                auto original=builder.draft();
                search->setText("Mono Amplifier");QApplication::processEvents();
                bool live=library->count()==1;
                if(live){
                    library->setCurrentRow(0);widget_events.mouseClick(add,Qt::LeftButton);
                    auto* gain=builder.findChild<QDoubleSpinBox*>("param_port_0");
                    auto* enabled=builder.findChild<QCheckBox*>("liveParameters");
                    live=gain&&enabled;
                    if(live){
                        gain->setValue(.5);widget_events.mouseClick(apply,Qt::LeftButton);
                        enabled->setChecked(true);live&=enabled->isChecked();
                        gain=builder.findChild<QDoubleSpinBox*>("param_port_0");
                        if(gain){gain->setValue(.75);widget_events.qWait(180);}else live=false;
                        auto* saved=obs_source_get_settings(filter);
                        auto accepted=QJsonDocument::fromJson(obs_data_get_string(saved,"graph_json")).object();
                        obs_data_release(saved);
                        auto nodes=accepted.value("nodes").toArray();
                        live&=enabled->isChecked()&&accepted==builder.draft()&&nodes.size()==1&&
                            nodes[0].toObject().value("params").toObject().value("port_0").toDouble()==.75;
                        enabled->setChecked(false);
                    }
                }
                std::printf("BUILDER_LADSPA_LIVE_PASS=%d\n",live);
                if(!live)return 12;
                builder.setDraft(original);widget_events.mouseClick(apply,Qt::LeftButton);
            }
            // Production catalog metadata supplies named note choices and
            // the real inspector serializes a discrete draft parameter.
            auto empty=builder.draft();
            search->setText("echo / delay");QApplication::processEvents();
            library->setCurrentRow(0);widget_events.mouseClick(add,Qt::LeftButton);
            auto* timing=builder.findChild<QComboBox*>("param_tempo_division");
            bool tempo=timing&&timing->count()==7&&timing->itemText(2).contains("eighth");
            if(timing)timing->setCurrentIndex(2);
            auto* retime=builder.findChild<QComboBox*>("param_retime_mode");
            tempo=tempo&&retime&&retime->count()==3&&retime->itemText(2)=="Crossfade taps";
            if(retime)retime->setCurrentIndex(2);
            auto nodes=builder.draft().value("nodes").toArray();
            tempo=tempo&&nodes.size()==1&&nodes[0].toObject().value("params").toObject().value("tempo_division").toInt()==2;
            tempo=tempo&&nodes.size()==1&&nodes[0].toObject().value("params").toObject().value("retime_mode").toInt()==2;
            std::printf("BUILDER_TEMPO_PASS=%d\n",tempo);
            builder.setDraft(empty);
            search->setText("hard clipping");QApplication::processEvents();
            ok=tempo&&library->count()==1;
            library->setCurrentRow(0);widget_events.mouseClick(add,Qt::LeftButton);
            auto draft=builder.draft();
            ok=ok&&draft.value("nodes").toArray().size()==1;
            auto* drive=builder.findChild<QDoubleSpinBox*>("param_drive");
            ok=ok&&drive;
            if(drive)drive->setValue(12);
            auto* before=obs_source_get_settings(filter);
            ok=ok&&std::string(obs_data_get_string(before,"graph_json")).find("color_filter")==std::string::npos;
            obs_data_release(before);
            auto* validate=builder.findChild<QPushButton*>("validateGraph");
            ok=ok&&validate;
            if(validate)widget_events.mouseClick(validate,Qt::LeftButton);
            before=obs_source_get_settings(filter);
            ok=ok&&std::string(obs_data_get_string(before,"graph_json")).find("color_filter")==std::string::npos;obs_data_release(before);
            widget_events.mouseClick(apply,Qt::LeftButton);
            auto* after=obs_source_get_settings(filter);
            std::string accepted=obs_data_get_string(after,"graph_json");obs_data_release(after);
            ok=ok&&accepted.find("hyperdsp_color_filter:3")!=std::string::npos&&accepted.find("12")!=std::string::npos;
            auto invalid=builder.draft();invalid.insert("output",9);
            builder.setDraft(invalid);widget_events.mouseClick(apply,Qt::LeftButton);
            after=obs_source_get_settings(filter);
            ok=ok&&accepted==obs_data_get_string(after,"graph_json");obs_data_release(after);
            builder.setDraft(draft);
            auto* inputs=builder.findChild<QTableWidget*>("inputs");
            auto* addInput=builder.findChild<QPushButton*>("addInput");
            ok=ok&&inputs&&addInput;
            // Add a second effect and create a parallel branch to its input.
            search->setText("gain weighted");library->setCurrentRow(0);widget_events.mouseClick(add,Qt::LeftButton);
            ok=ok&&builder.draft().value("nodes").toArray().size()==2;
            if(addInput)widget_events.mouseClick(addInput,Qt::LeftButton);
            ok=ok&&builder.draft().value("nodes").toArray()[1].toObject().value("inputs").toArray().size()==2;
            // Real viewport gestures: move a node, cable from output to input,
            // select a cable and delete, and reject a cycle.
            auto item=[&](const QString& role,int id,int row=-1)->QGraphicsItem*{
                for(auto* i:graph->scene()->items())
                    if(i->data(1).toString()==role&&i->data(0).toInt()==id&&(row<0||i->data(2).toInt()==row))return i;
                return nullptr;
            };
            auto center=[&](QGraphicsItem* i){return graph->mapFromScene(i->sceneBoundingRect().center());};
            // A cable can run behind a card, and viewport rounding varies
            // with Qt/font metrics. Select an exposed point on this specific
            // wire, not an assumed midpoint that might hit a node or port.
            auto cablePoint=[&](QGraphicsPathItem* wire)->std::optional<QPoint>{
                if(!wire)return {};
                for(int step=0;step<=80;++step){
                    double t=.5+(step%2?1:-1)*((step+1)/2)*.01;
                    auto point=graph->mapFromScene(wire->mapToScene(wire->path().pointAtPercent(t)));
                    if(!graph->viewport()->rect().contains(point))continue;
                    QGraphicsItem* firstCable=nullptr;bool obstructed=false;
                    for(auto* candidate:graph->items(point)){
                        auto role=candidate->data(1).toString();
                        if(role=="out"||role=="node"){obstructed=true;break;}
                        if(role=="cable"&&!firstCable)firstCable=candidate;
                    }
                    if(!obstructed&&firstCable==wire)return point;
                }
                return {};
            };
            auto drag=[&](QPoint from,QPoint to){
                widget_events.mousePress(graph->viewport(),Qt::LeftButton,Qt::NoModifier,from);
                widget_events.mouseMove(graph->viewport(),to,20);
                widget_events.mouseRelease(graph->viewport(),Qt::LeftButton,Qt::NoModifier,to);
                QApplication::processEvents();
            };
            auto* movable=item("node",0);
            auto* inputPort=item("out",-1);auto* toPort=item("in",1);
            bool canvas=movable&&inputPort&&toPort;
            if(canvas){
                auto before=builder.draft();auto pos=movable->pos();auto start=center(movable);
                drag(start,start+QPoint(0,40));
                movable=item("node",0);
                canvas=movable&&movable->pos()!=pos&&builder.draft()==before;
                std::printf("CANVAS_MOVE=%d\n",canvas);
                auto* fit=builder.findChild<QPushButton*>("fitCanvas");if(fit)widget_events.mouseClick(fit,Qt::LeftButton);
                auto* path=item("cable",1,1);
                if(path){
                    auto* cable=static_cast<QGraphicsPathItem*>(path);
                    auto point=cablePoint(cable);
                    if(point){
                        widget_events.mouseClick(graph->viewport(),Qt::LeftButton,Qt::NoModifier,*point);
                        const bool selected=graph->scene()->selectedItems().contains(cable);
                        std::printf("CANVAS_SELECTED=%d point=%d,%d\n",selected,point->x(),point->y());
                        canvas=canvas&&selected;
                        widget_events.keyClick(graph,Qt::Key_Delete);QApplication::processEvents();
                    }else{std::printf("CANVAS_NO_EXPOSED_CABLE=1\n");canvas=false;}
                }else canvas=false;
                canvas=canvas&&builder.draft().value("nodes").toArray()[1].toObject().value("inputs").toArray().size()==1;
                std::printf("CANVAS_DISCONNECT=%d\n",canvas);
                auto* out=item("out",-1);auto* in=item("in",1);
                if(out&&in)drag(center(out),center(in));else canvas=false;
                canvas=canvas&&builder.draft().value("nodes").toArray()[1].toObject().value("inputs").toArray().size()==2;
                std::printf("CANVAS_CONNECT=%d\n",canvas);
                auto valid=builder.draft();
                out=item("out",1);in=item("in",0);
                if(out&&in)drag(center(out),center(in));else canvas=false;
                canvas=canvas&&builder.draft()==valid;
                out=item("out",-1);in=item("in",1);
                if(out&&in)drag(center(out),center(in));else canvas=false;
                canvas=canvas&&builder.draft()==valid; // duplicate rejected
                // Reroute output via cable, then restore. A disconnected node
                // is legal as a draft but production validation must reject it.
                auto* terminal=item("in",-2);out=item("out",0);
                if(terminal&&out)drag(center(out),center(terminal));else canvas=false;
                canvas=canvas&&builder.draft().value("output").toInt()==0;
                auto* current=obs_source_get_settings(filter);
                auto unchanged=std::string(obs_data_get_string(current,"graph_json"));obs_data_release(current);
                widget_events.mouseClick(apply,Qt::LeftButton);
                current=obs_source_get_settings(filter);
                canvas=canvas&&unchanged==obs_data_get_string(current,"graph_json");obs_data_release(current);
                terminal=item("in",-2);out=item("out",1);
                if(terminal&&out)drag(center(out),center(terminal));else canvas=false;
                canvas=canvas&&builder.draft()==valid;
                // The only input cable on node 0 cannot be removed accidentally.
                auto* last=item("cable",0,0);
                if(last){
                    auto point=cablePoint(static_cast<QGraphicsPathItem*>(last));
                    if(point){
                        widget_events.mousePress(graph->viewport(),Qt::LeftButton,Qt::NoModifier,*point);
                        std::printf("LAST_PRESS=%d\n",graph->scene()->selectedItems().contains(last));
                        widget_events.mouseRelease(graph->viewport(),Qt::LeftButton,Qt::NoModifier,*point);
                        const bool selected=graph->scene()->selectedItems().contains(last);
                        std::printf("CANVAS_LAST_SELECTED=%d at %d,%d\n",selected,point->x(),point->y());canvas=canvas&&selected;
                        widget_events.keyClick(graph,Qt::Key_Delete);
                        canvas=canvas&&builder.draft()==valid;
                    }else {std::printf("CANVAS_LAST_NO_EXPOSED_POINT=1\n");canvas=false;}
                }else canvas=false;
                auto* node=item("node",1);
                if(node)widget_events.mouseClick(graph->viewport(),Qt::LeftButton,Qt::NoModifier,center(node));
            }
            auto beforeTheme=builder.draft();
            auto* originalNode=item("node",0);auto originalPos=originalNode->pos();
            auto originalPalette=app.palette();
            bool themed=true;
            for(bool light:{true,false}){
                QPalette p=originalPalette;
                auto bg=QColor(light?"#fff4df":"#18232e"),fg=QColor(light?"#242019":"#ecf6ff"),accent=QColor(light?"#7c237b":"#efb35e");
                p.setColor(QPalette::Window,bg);p.setColor(QPalette::Base,bg);p.setColor(QPalette::WindowText,fg);
                p.setColor(QPalette::Text,fg);p.setColor(QPalette::Highlight,accent);p.setColor(QPalette::ButtonText,fg);
                app.setPalette(p);widget_events.qWait(30);
                auto* node=static_cast<QGraphicsPathItem*>(item("node",0));
                themed=themed&&graph->backgroundBrush().color()==bg&&node&&node==originalNode&&node->pos()==originalPos&&builder.draft()==beforeTheme;
                auto* wire=static_cast<QGraphicsPathItem*>(item("cable",1,1));
                themed=themed&&wire&&wire->pen().color()==accent;
                themed=themed&&builder.styleSheet().isEmpty()&&apply->styleSheet().isEmpty();
            }
            // Widget-specific host palette overrides and style sheets can differ
            // from the top-level dock (as in OBS custom themes).
            const auto previousGraphPalette=graph->palette();
            const auto previousStyle=app.styleSheet();
            auto local=previousGraphPalette;
            const QColor localBase("#152831"),localText("#d4edea"),localAccent("#f0a948");
            local.setColor(QPalette::Base,localBase);local.setColor(QPalette::Text,localText);
            local.setColor(QPalette::Highlight,localAccent);local.setColor(QPalette::Button,QColor("#30414b"));
            graph->setPalette(local);widget_events.qWait(30);
            auto* localWire=static_cast<QGraphicsPathItem*>(item("cable",1,1));
            bool localTheme=graph->backgroundBrush().color()==localBase&&localWire&&localWire->pen().color()==localAccent;
            app.setStyleSheet(previousStyle+"\nQGraphicsView#graph { background-color: #f3e3be; color: #252119; selection-background-color: #65318c; }");
            widget_events.qWait(50);
            const QColor qssBase("#f3e3be"),qssAccent("#65318c");
            bool qssTheme=graph->palette().color(QPalette::Base)==qssBase&&graph->backgroundBrush().color()==qssBase&&localWire&&localWire->pen().color()==qssAccent;
            // Selection must remain visually distinct even with a near-flat
            // theme, without replacing graph items or mutating the draft.
            app.setStyleSheet(previousStyle);graph->setPalette(local);widget_events.qWait(30);
            auto* selected=static_cast<QGraphicsPathItem*>(item("node",1));
            graph->scene()->clearSelection();widget_events.qWait(20);auto normalPen=selected->pen();selected->setSelected(true);widget_events.qWait(20);
            bool selectedTheme=selected->pen().widthF()>normalPen.widthF()&&selected->pen().color()!=normalPen.color();
            const auto selectedItems=graph->scene()->selectedItems();auto transform=graph->transform();
            auto flat=local;flat.setColor(QPalette::Base,QColor("#333333"));flat.setColor(QPalette::Text,QColor("#363636"));flat.setColor(QPalette::Highlight,QColor("#353535"));flat.setColor(QPalette::Link,QColor("#343434"));flat.setColor(QPalette::Mid,QColor("#333333"));flat.setColor(QPalette::Button,QColor("#343434"));
            graph->setPalette(flat);widget_events.qWait(30);
            auto luminance=[](QColor c){auto linear=[](double x){return x<=.04045?x/12.92:std::pow((x+.055)/1.055,2.4);};return .2126*linear(c.redF())+.7152*linear(c.greenF())+.0722*linear(c.blueF());};
            auto contrast=[&](QColor a,QColor b){double x=luminance(a),y=luminance(b);return (std::max(x,y)+.05)/(std::min(x,y)+.05);};
            bool contrastTheme=graph->backgroundBrush().color()==QColor("#333333")&&contrast(localWire->pen().color(),graph->backgroundBrush().color())>=3&&contrast(selected->pen().color(),selected->brush().color())>=3;
            for(auto* child:selected->childItems())if(child->data(1).toString()=="label")contrastTheme=contrastTheme&&contrast(static_cast<QGraphicsSimpleTextItem*>(child)->brush().color(),selected->brush().color())>=4.5;
            bool preserved=builder.draft()==beforeTheme&&originalNode==item("node",0)&&originalNode->pos()==originalPos&&graph->scene()->selectedItems()==selectedItems&&graph->transform()==transform;
            // Actual custom plot rendering, including widgets in hidden tabs.
            auto plotStyle=previousStyle+"\nQWidget[hyperdspThemePlot=\"true\"] { background-color: #202b30; color: #222d32; }";
            app.setStyleSheet(plotStyle);widget_events.qWait(40);
            int plots=0;bool plotTheme=true;
            for(auto* widget:builder.findChildren<QWidget*>())if(widget->property("hyperdspThemePlot").toBool()){
                ++plots;widget->ensurePolished();
                auto image=widget->grab().toImage();
                const QColor background("#202b30");
                plotTheme=plotTheme&&!image.isNull()&&image.pixelColor(0,0)==background;
                // A low-contrast theme text role must not make the plot's
                // axes or idle label disappear. Check rendered pixels.
                int readablePixels=0;
                for(int y=0;y<image.height();++y)for(int x=0;x<image.width();++x)
                    if(contrast(image.pixelColor(x,y),background)>=4.0)++readablePixels;
                plotTheme=plotTheme&&readablePixels>10;
            }
            app.setStyleSheet(previousStyle);widget_events.qWait(30);
            const auto originalFont=graph->font();auto localFont=originalFont;
            localFont.setPointSizeF(13);graph->setFont(localFont);widget_events.qWait(30);
            bool fontTheme=true;for(auto* child:selected->childItems())if(child->data(1).toString()=="label")fontTheme=fontTheme&&static_cast<QGraphicsSimpleTextItem*>(child)->font().pointSizeF()==13;
            graph->setFont(originalFont);
            std::printf("BUILDER_THEME_PLOTS=%d COUNT=%d FONT=%d\n",plotTheme,plots,fontTheme);
            themed=themed&&plots==5&&plotTheme&&fontTheme;
            std::printf("BUILDER_THEME_LOCAL=%d QSS=%d SELECTION=%d CONTRAST=%d PRESERVED=%d\n",localTheme,qssTheme,selectedTheme,contrastTheme,preserved);
            themed=themed&&localTheme&&qssTheme&&selectedTheme&&contrastTheme&&preserved;
            graph->setPalette(QPalette());
            app.setPalette(originalPalette);widget_events.qWait(30);
            // Custom graph geometry follows actual host control dimensions,
            // retains Colorway's medium-radius shape, and keeps live cables
            // attached without recreating items or moving the user's layout.
            auto* card=static_cast<QGraphicsPathItem*>(item("node",0));
            auto* port=item("out",0);
            auto* wire=static_cast<QGraphicsPathItem*>(item("cable",1,0));
            const auto savedDraft=builder.draft(); // no graph edits
            const auto savedPos=card->pos();const auto savedTransform=graph->transform();
            const auto height=card->path().boundingRect().height();
            const auto hostStyle=app.styleSheet();
            auto aligned=[&]{
                return QLineF(wire->path().pointAtPercent(0),port->sceneBoundingRect().center()).length()<.01&&
                    QLineF(wire->path().pointAtPercent(1),item("in",1)->sceneBoundingRect().center()).length()<.01;
            };
            bool geometry=aligned();
            app.setStyleSheet(hostStyle+"\nQPushButton#fitCanvas { min-height: 60px; padding: 0px; }");
            widget_events.qWait(50);
            const auto tall=card->path().boundingRect().height();
            QPainterPath expected;expected.addRoundedRect(card->path().boundingRect(),9,9);
            geometry=geometry&&tall>height&&card->path()==expected&&aligned()&&
                card==item("node",0)&&port==item("out",0)&&wire==item("cable",1,0)&&
                card->pos()==savedPos&&graph->transform()==savedTransform&&builder.draft()==savedDraft;
            app.setStyleSheet(hostStyle);widget_events.qWait(50);
            geometry=geometry&&card->path().boundingRect().height()==height&&aligned()&&builder.draft()==savedDraft;
            std::printf("BUILDER_GEOMETRY base=%g tall=%g pass=%d\n",height,tall,geometry);
            themed=themed&&geometry;
            std::printf("BUILDER_THEME_PASS=%d\n",themed);ok=ok&&themed;
            std::printf("BUILDER_CANVAS_PASS=%d\n",canvas);ok=ok&&canvas;
            auto* gain=builder.findChild<QDoubleSpinBox*>("param_gain_db");ok=ok&&gain;
            if(gain)gain->setValue(-6);
            widget_events.mouseClick(apply,Qt::LeftButton);
            after=obs_source_get_settings(filter);
            ok=ok&&std::string(obs_data_get_string(after,"graph_json")).find("gain")!=std::string::npos;obs_data_release(after);
            auto* tabs=builder.findChild<QTabWidget*>("builderTabs");
            auto* macroAdd=builder.findChild<QPushButton*>("addMacro");
            auto* macroName=builder.findChild<QLineEdit*>("macroName");
            auto* macroDefault=builder.findChild<QDoubleSpinBox*>("macroDefault");
            auto* targets=builder.findChild<QComboBox*>("macroTarget");
            auto* bind=builder.findChild<QPushButton*>("addBinding");
            auto* bindings=builder.findChild<QTableWidget*>("macroBindings");
            bool macros=tabs&&macroAdd&&macroName&&macroDefault&&targets&&bind&&bindings;
            if(macros){
                tabs->setCurrentIndex(2);widget_events.mouseClick(macroAdd,Qt::LeftButton);
                macroName->setText("Intensity");widget_events.keyClick(macroName,Qt::Key_Return);
                macroDefault->setValue(.25);
                auto choose=[&](int node,const QString& key){
                    for(int i=0;i<targets->count();++i){
                        auto data=targets->itemData(i).toStringList();
                        if(data.size()==2&&data[0].toInt()==node&&data[1]==key){
                            targets->setCurrentIndex(i);widget_events.mouseClick(bind,Qt::LeftButton);return true;
                        }
                    }
                    return false;
                };
                macros=choose(0,"drive")&&choose(1,"gain_db");
                auto control=builder.draft().value("controls").toArray()[0].toObject();
                auto id=control.value("id").toString();
                macros=macros&&control.value("name")=="Intensity"&&control.value("default").toDouble()==.25&&bindings->rowCount()==2;
                auto* low=qobject_cast<QDoubleSpinBox*>(bindings->cellWidget(0,1));
                auto* high=qobject_cast<QDoubleSpinBox*>(bindings->cellWidget(0,2));
                macros=macros&&low&&high;
                if(low&&high){low->setValue(0);high->setValue(24);}
                low=qobject_cast<QDoubleSpinBox*>(bindings->cellWidget(1,1));high=qobject_cast<QDoubleSpinBox*>(bindings->cellWidget(1,2));
                if(low&&high){low->setValue(0);high->setValue(-6);}else macros=false;
                auto* data=obs_source_get_settings(filter);
                auto beforeMacro=std::string(obs_data_get_string(data,"graph_json"));obs_data_release(data);
                macros=macros&&beforeMacro.find("Intensity")==std::string::npos;
                widget_events.mouseClick(apply,Qt::LeftButton);
                auto* props=obs_source_properties(filter);
                auto key=("graph_control_"+id).toUtf8();
                auto* prop=props?obs_properties_get(props,key.constData()):nullptr;
                macros=macros&&prop&&obs_property_get_type(prop)==OBS_PROPERTY_FLOAT;
                if(props)obs_properties_destroy(props);
                data=obs_source_get_settings(filter);
                macros=macros&&std::string(obs_data_get_string(data,"graph_json")).find("Intensity")!=std::string::npos;
                obs_data_release(data);
                // Already-bound parameters cannot be bound a second time.
                for(int t=0;t<targets->count();++t){
                    auto entry=targets->itemData(t).toStringList();
                    macros=macros&&entry!=QStringList{"0","drive"}&&entry!=QStringList{"1","gain_db"}&&entry!=QStringList{"0","oversample"};
                }
                auto committed=builder.draft();
                auto* removeBinding=builder.findChild<QPushButton*>("removeBinding");
                auto* removeMacro=builder.findChild<QPushButton*>("removeMacro");
                macros=macros&&removeBinding&&removeMacro;
                if(removeBinding){
                    bindings->selectRow(1);widget_events.mouseClick(removeBinding,Qt::LeftButton);
                    macros=macros&&bindings->rowCount()==1;
                }
                auto routed=committed;
                routed["routes"]=QJsonArray{QJsonObject{{"control",id},{"source",1},{"amount",.25}}};
                builder.setDraft(routed);
                if(removeMacro)widget_events.mouseClick(removeMacro,Qt::LeftButton);
                macros=macros&&builder.draft()==routed;
                builder.setDraft(committed);
                if(removeMacro)widget_events.mouseClick(removeMacro,Qt::LeftButton);
                macros=macros&&builder.draft().value("controls").toArray().isEmpty();
                data=obs_source_get_settings(filter);
                macros=macros&&std::string(obs_data_get_string(data,"graph_json")).find("Intensity")!=std::string::npos;
                obs_data_release(data);
                builder.setDraft(committed);
            }
            std::printf("BUILDER_MACROS_PASS=%d\n",macros);ok=ok&&macros;
            auto* addRoute=builder.findChild<QPushButton*>("addRoute");
            auto* removeRoute=builder.findChild<QPushButton*>("removeRoute");
            auto* routeList=builder.findChild<QComboBox*>("routeList");
            auto* routeSource=builder.findChild<QComboBox*>("routeSource");
            auto* routeTarget=builder.findChild<QComboBox*>("routeTarget");
            auto* routeChannel=builder.findChild<QComboBox*>("routeChannel");
            auto* category=builder.findChild<QLineEdit*>("routeCategory");
            auto* amount=builder.findChild<QDoubleSpinBox*>("routeAmount");
            auto* rate=builder.findChild<QDoubleSpinBox*>("routeRate");
            auto* shape=builder.findChild<QComboBox*>("routeShape");
            bool routes=addRoute&&removeRoute&&routeList&&routeSource&&routeTarget&&routeChannel&&category&&amount&&rate&&shape;
            routes=routes&&routeSource->findData(12)>=0;
            for(int source=13;source<=20;++source)routes=routes&&routeSource->findData(source)>=0;
            if(routes){
                auto before=builder.draft();
                auto id=before.value("controls").toArray()[0].toObject().value("id").toString();
                tabs->setCurrentIndex(3);widget_events.mouseClick(addRoute,Qt::LeftButton);
                routeSource->setCurrentIndex(routeSource->findData(1));amount->setValue(-.4);rate->setValue(2.5);shape->setCurrentIndex(shape->findData(2));
                auto r=builder.draft().value("routes").toArray()[0].toObject();
                routes=routes&&r.value("control")==id&&r.value("source").toInt()==1&&r.value("amount").toDouble()==-.4&&r.value("rate").toDouble()==2.5&&r.value("shape").toInt()==2;
                auto* formula=builder.findChild<QLineEdit*>("routeFormula");
                auto* waveform=builder.findChild<QWidget*>("routeWaveform");
                bool formula_ok=formula&&waveform&&shape->findData(4)>=0;
                if(formula_ok){
                    shape->setCurrentIndex(shape->findData(4));
                    formula->setText("0.5");
                    QApplication::processEvents();
                    auto rr=builder.draft().value("routes").toArray()[0].toObject();
                    formula_ok=formula->isVisible()&&waveform->isVisible()&&waveform->property("curveValid").toBool()&&rr.value("formula").toString()=="0.5"&&rr.value("shape").toInt()==4;
                    formula->setText("sqrt(-1)");QApplication::processEvents();
                    formula_ok=formula_ok&&!waveform->property("curveValid").toBool();
                    // Capture the real painted curve, not a mock. Verify
                    // contrast and shape in both host-palette variants.
                    const auto original=app.palette();
                    for(bool light:{false,true}){
                        auto palette=original;
                        const QColor bg=light?QColor("#fafafa"):QColor("#202428");
                        const QColor fg=light?QColor("#222222"):QColor("#eeeeee");
                        const QColor accent=light?QColor("#176eaa"):QColor("#74c5ed");
                        palette.setColor(QPalette::Base,bg);palette.setColor(QPalette::Window,bg);
                        palette.setColor(QPalette::Text,fg);palette.setColor(QPalette::WindowText,fg);
                        palette.setColor(QPalette::Highlight,accent);app.setPalette(palette);
                        formula->setText("sin(2*pi*p)^3");widget_events.qWait(40);
                        auto img=waveform->grab().toImage();
                        int colored=0,above=0,below=0;
                        for(int y=0;y<img.height();++y)for(int x=0;x<img.width();++x){
                            if(img.pixelColor(x,y)!=accent)continue;
                            ++colored;if(y<img.height()/3)++above;if(y>img.height()*2/3)++below;
                        }
                        formula_ok=formula_ok&&img.width()>40&&img.height()>=66&&colored>15&&above>2&&below>2;
                        std::printf("FORMULA_PAINT light=%d size=%dx%d accent=%d upper=%d lower=%d\n",light,img.width(),img.height(),colored,above,below);
                        if(qEnvironmentVariableIsSet("HYPERDSP_BUILDER_SCREENSHOT")){
                            auto name=qEnvironmentVariable("HYPERDSP_BUILDER_SCREENSHOT")+(light?".formula-light.png":".formula-dark.png");
                            formula_ok=formula_ok&&img.save(name);
                            builder.grab().save(name+".builder.png");
                        }
                    }
                    app.setPalette(original);
                    formula->setText("0.5");
                }
                std::printf("BUILDER_FORMULA pass=%d\n",formula_ok);routes=routes&&formula_ok;
                auto* producer=obs_source_create_private("lll.sound.yamnet_classifier_source","Speech detector",nullptr);
                obs_source_filter_add(source,producer);
                auto channel=QString::fromUtf8(obs_source_get_uuid(source))+"/"+QString::fromUtf8(obs_source_get_uuid(producer));
                widget_events.mouseClick(addRoute,Qt::LeftButton);routeSource->setCurrentIndex(routeSource->findData(6));
                int idx=routeChannel->findData(channel);routes=routes&&idx>=0;
                routeChannel->setCurrentIndex(idx);category->setText("Speech");widget_events.keyClick(category,Qt::Key_Return);
                widget_events.mouseClick(addRoute,Qt::LeftButton);routeSource->setCurrentIndex(routeSource->findData(8));
                idx=routeChannel->findData("test-hand");routes=routes&&idx>=0;routeChannel->setCurrentIndex(idx);
                widget_events.mouseClick(addRoute,Qt::LeftButton);routeSource->setCurrentIndex(routeSource->findData(3));
                routes=routes&&!addRoute->isEnabled()&&builder.draft().value("routes").toArray().size()==4;
                auto* data=obs_source_get_settings(filter);auto old=std::string(obs_data_get_string(data,"graph_json"));obs_data_release(data);
                routes=routes&&old.find("\"routes\"")==std::string::npos;
                widget_events.mouseClick(apply,Qt::LeftButton);
                data=obs_source_get_settings(filter);
                auto applied=QJsonDocument::fromJson(obs_data_get_string(data,"graph_json")).object();obs_data_release(data);
                routes=routes&&applied==builder.draft();
                routeList->setCurrentIndex(0);
                if(formula){
                    formula->setText("sqrt(-1)");
                    widget_events.mouseClick(apply,Qt::LeftButton);
                    data=obs_source_get_settings(filter);
                    const bool preserved=QJsonDocument::fromJson(obs_data_get_string(data,"graph_json")).object()==applied;
                    obs_data_release(data);routes=routes&&preserved;
                    std::printf("FORMULA_INVALID_APPLY_PRESERVED=%d\n",preserved);
                    builder.setDraft(applied);
                }
                auto saved=builder.draft();obs_source_filter_remove(source,producer);obs_source_release(producer);
                builder.setDraft(saved);routeList->setCurrentIndex(1);
                routes=routes&&routeChannel->currentData().toString()==channel&&builder.draft()==saved;
                routeList->setCurrentIndex(2);routeSource->setCurrentIndex(routeSource->findData(6));
                routes=routes&&builder.draft().value("routes").toArray()[2].toObject().value("channel").toString().isEmpty();
                widget_events.mouseClick(apply,Qt::LeftButton);
                data=obs_source_get_settings(filter);
                routes=routes&&QJsonDocument::fromJson(obs_data_get_string(data,"graph_json")).object()==applied;obs_data_release(data);
                widget_events.mouseClick(removeRoute,Qt::LeftButton);
                routes=routes&&addRoute->isEnabled()&&builder.draft().value("routes").toArray().size()==3;
                builder.setDraft(saved);routeList->setCurrentIndex(0);QApplication::processEvents();
                routes=routes&&rate->isVisible()&&shape->isVisible()&&!category->isVisible()&&!routeChannel->isVisible();
                std::printf("ROUTE_VIS rate=%d shape=%d category=%d channel=%d\n",rate->isVisible(),shape->isVisible(),category->isVisible(),routeChannel->isVisible());
                routeList->setCurrentIndex(1);QApplication::processEvents();
                routes=routes&&!rate->isVisible()&&!shape->isVisible()&&category->isVisible()&&routeChannel->isVisible();
                auto* side=obs_source_create("builder_test_audio","Sidechain test source",nullptr,nullptr);
                const auto sideId=side?QString::fromUtf8(obs_source_get_uuid(side)):QString();
                routeList->setCurrentIndex(3);routeSource->setCurrentIndex(routeSource->findData(11));
                idx=routeChannel->findData(sideId);routes=routes&&side&&idx>=0&&routeSource->currentData().toInt()==11;
                if(idx>=0)routeChannel->setCurrentIndex(idx);
                routes=routes&&builder.draft().value("routes").toArray()[3].toObject().value("channel").toString()==sideId&&!category->isVisible();
                auto* flow=builder.findChild<QLabel*>("routeFlow");
                auto* direction=builder.findChild<QLabel*>("routeDirection");
                auto* quick=builder.findChild<QPushButton*>("addSidechainRoute");
                amount->setValue(-.5);
                routes=routes&&flow&&direction&&quick&&flow->text().contains("Sidechain test source")&&flow->text().contains("Intensity")&&
                    direction->text().contains("Drive: 6 dB → 0 dB (decreases)")&&
                    direction->text().contains("-1.5 dB → 0 dB (increases)")&&
                    routeList->currentText().contains("Sidechain test source");
                amount->setValue(.5);
                routes=routes&&direction&&direction->text().contains("Drive: 6 dB → 18 dB (increases)")&&
                    direction->text().contains("-1.5 dB → -4.5 dB (decreases)");
                obs_source_set_name(side,"Renamed sidechain");
                auto* refreshInputs=builder.findChild<QPushButton*>("refreshRouteChannels");
                if(refreshInputs)widget_events.mouseClick(refreshInputs,Qt::LeftButton);
                routes=routes&&flow&&flow->text().contains("Renamed sidechain")&&routeChannel->currentData().toString()==sideId;
                if(qEnvironmentVariableIsSet("HYPERDSP_BUILDER_SCREENSHOT"))
                    builder.grab().save(qEnvironmentVariable("HYPERDSP_BUILDER_SCREENSHOT")+".sidechain.png");
                widget_events.mouseClick(apply,Qt::LeftButton);
                data=obs_source_get_settings(filter);
                routes=routes&&QJsonDocument::fromJson(obs_data_get_string(data,"graph_json")).object()==builder.draft();
                obs_data_release(data);
                if(side){obs_source_remove(side);obs_source_release(side);}
                auto sideDraft=builder.draft();builder.setDraft(sideDraft);routeList->setCurrentIndex(3);
                routes=routes&&routeChannel->currentData().toString()==sideId&&builder.draft()==sideDraft;
                routes=routes&&flow&&flow->text().contains("Unavailable");
                builder.setDraft(saved);routeList->setCurrentIndex(3);widget_events.mouseClick(removeRoute,Qt::LeftButton);
                if(quick)widget_events.mouseClick(quick,Qt::LeftButton);
                auto newRoute=builder.draft().value("routes").toArray().last().toObject();
                routes=routes&&newRoute.value("source").toInt()==11&&newRoute.value("channel").toString().isEmpty()&&newRoute.value("amount").toDouble()==-.5;
                builder.setDraft(saved);widget_events.mouseClick(apply,Qt::LeftButton);
                routeList->setCurrentIndex(0);
                widget_events.qWait(50);
                auto previousSize=builder.size();builder.resize(420,640);widget_events.qWait(50);
                routes=routes&&rate->isVisible()&&shape->isVisible()&&rate->height()>12&&shape->height()>12&&rate->mapTo(&builder,QPoint()).y()>shape->mapTo(&builder,QPoint()).y()&&shape->mapTo(&builder,QPoint()).y()>amount->mapTo(&builder,QPoint()).y();
                if(qEnvironmentVariableIsSet("HYPERDSP_BUILDER_SCREENSHOT"))
                    builder.grab().save(qEnvironmentVariable("HYPERDSP_BUILDER_SCREENSHOT")+".narrow.png");
                builder.resize(previousSize);widget_events.qWait(50);
            }
            std::printf("BUILDER_ROUTES_PASS=%d\n",routes);ok=ok&&routes;
            // A first-time user can append a ducking stage without creating
            // a macro. All generated pieces remain ordinary editable graph data.
            auto* duck=builder.findChild<QPushButton*>("addDucking");
            auto* duckDepth=builder.findChild<QDoubleSpinBox*>("routeDuckingDepth");
            auto* attack=builder.findChild<QDoubleSpinBox*>("routeAttack");
            auto* release=builder.findChild<QDoubleSpinBox*>("routeRelease");
            bool duck_ok=duck&&duckDepth&&attack&&release;
            if(duck_ok){
                const auto before=QJsonDocument::fromJson(R"({"schema":1,"nodes":[{"effect":"gain","params":{"gain_db":-3},"inputs":[{"source":-1,"weight":1}]}],"output":0})").object();
                builder.setDraft(before);tabs->setCurrentIndex(3);
                auto* data=obs_source_get_settings(filter);
                auto original=QJsonDocument::fromJson(obs_data_get_string(data,"graph_json")).object();obs_data_release(data);
                auto* voice=obs_source_create("builder_test_audio","Voice for ducking",nullptr,nullptr);
                const auto voiceId=QString::fromUtf8(obs_source_get_uuid(voice));
                duck_ok=duck->isEnabled();
                widget_events.mouseClick(duck,Qt::LeftButton);
                auto draft=builder.draft();auto nodes=draft.value("nodes").toArray();
                auto controls=draft.value("controls").toArray();auto routes=draft.value("routes").toArray();
                duck_ok=duck_ok&&nodes.size()==2&&nodes[0]==before.value("nodes").toArray()[0]&&draft.value("output").toInt()==1&&
                    controls.size()==1&&routes.size()==1&&nodes[1].toObject().value("inputs").toArray()[0].toObject().value("source").toInt()==0;
                if(duck_ok){
                    auto c=controls[0].toObject(),r=routes[0].toObject(),binding=c.value("bindings").toArray()[0].toObject();
                    duck_ok=c.value("default").toDouble()==1&&binding.value("low").toDouble()==-12&&binding.value("high").toDouble()==0&&
                        r.value("source").toInt()==11&&r.value("amount").toDouble()==-1&&r.value("attack").toDouble()==20&&r.value("release").toDouble()==350&&
                        r.value("control")==c.value("id")&&duckDepth->isVisible()&&attack->isVisible()&&release->isVisible();
                    int idx=routeChannel->findData(voiceId);duck_ok=duck_ok&&idx>=0;
                    routeChannel->setCurrentIndex(idx);duckDepth->setValue(18);attack->setValue(35);release->setValue(500);
                    draft=builder.draft();c=draft.value("controls").toArray()[0].toObject();r=draft.value("routes").toArray()[0].toObject();
                    duck_ok=duck_ok&&c.value("bindings").toArray()[0].toObject().value("low").toDouble()==-18&&r.value("attack").toDouble()==35&&r.value("release").toDouble()==500&&r.value("channel").toString()==voiceId;
                    data=obs_source_get_settings(filter);
                    duck_ok=duck_ok&&QJsonDocument::fromJson(obs_data_get_string(data,"graph_json")).object()==original;obs_data_release(data);
                    widget_events.mouseClick(apply,Qt::LeftButton);
                    data=obs_source_get_settings(filter);
                    duck_ok=duck_ok&&QJsonDocument::fromJson(obs_data_get_string(data,"graph_json")).object()==draft;obs_data_release(data);

                    // Exercise the actual new sidechain widgets under both
                    // application palettes and widget-specific host QSS.
                    const auto priorPalette=app.palette();
                    const auto priorStyle=app.styleSheet();
                    auto* flow=builder.findChild<QLabel*>("routeFlow");
                    auto* detail=builder.findChild<QLabel*>("routeDirection");
                    auto* amount=builder.findChild<QDoubleSpinBox*>("routeAmount");
                    auto* quick=builder.findChild<QPushButton*>("addSidechainRoute");
                    bool sideTheme=flow&&detail&&amount&&quick&&flow->property("class").toString()=="frame-notice";
                    if(sideTheme){
                        const auto text=flow->text(),description=detail->text();
                        for(bool light:{true,false}){
                            auto palette=priorPalette;
                            const QColor bg(light?"#fff1d8":"#202b36"),fg(light?"#29241e":"#e8f4fa"),accent(light?"#7a326c":"#e7b55d");
                            palette.setColor(QPalette::Window,bg);palette.setColor(QPalette::Base,bg);
                            palette.setColor(QPalette::WindowText,fg);palette.setColor(QPalette::Text,fg);
                            palette.setColor(QPalette::Button,bg);palette.setColor(QPalette::ButtonText,fg);
                            palette.setColor(QPalette::Highlight,accent);
                            app.setPalette(palette);widget_events.qWait(40);
                            for(auto* label:{flow,detail})
                                sideTheme=sideTheme&&label->palette().color(QPalette::WindowText)==fg&&label->styleSheet().isEmpty();
                            for(auto* spin:{duckDepth,amount,attack,release})
                                sideTheme=sideTheme&&spin->palette().color(QPalette::Text)==fg&&spin->palette().color(QPalette::Base)==bg&&spin->styleSheet().isEmpty();
                            for(auto* button:{duck,quick})
                                sideTheme=sideTheme&&button->palette().color(QPalette::ButtonText)==fg&&button->styleSheet().isEmpty();
                            sideTheme=sideTheme&&routeChannel->palette().color(QPalette::ButtonText)==fg&&routeChannel->styleSheet().isEmpty();
                            sideTheme=sideTheme&&builder.draft()==draft&&routeChannel->currentData().toString()==voiceId&&
                                duckDepth->value()==18&&attack->value()==35&&release->value()==500&&flow->text()==text&&detail->text()==description;
                            if(qEnvironmentVariableIsSet("HYPERDSP_BUILDER_SCREENSHOT"))
                                builder.grab().save(qEnvironmentVariable("HYPERDSP_BUILDER_SCREENSHOT")+(light?".duck-light.png":".duck-dark.png"));
                        }
                        app.setStyleSheet(priorStyle+"\nQLabel#routeFlow, QLabel#routeDirection { color: #b5e8ce; background-color: #20372c; } QDoubleSpinBox#routeDuckingDepth { color: #b5e8ce; background-color: #20372c; } QPushButton#addDucking { color: #b5e8ce; background-color: #20372c; }");
                        widget_events.qWait(40);
                        const QColor textColor("#b5e8ce"),background("#20372c");
                        sideTheme=sideTheme&&flow->palette().color(QPalette::WindowText)==textColor&&
                            detail->palette().color(QPalette::WindowText)==textColor&&
                            duckDepth->palette().color(QPalette::Text)==textColor&&duckDepth->palette().color(QPalette::Base)==background&&
                            duck->palette().color(QPalette::ButtonText)==textColor&&builder.draft()==draft;
                        auto rendered=flow->grab().toImage();
                        int readable=0;
                        for(int y=0;y<rendered.height();++y)for(int x=0;x<rendered.width();++x)
                            if(contrast(rendered.pixelColor(x,y),background)>=4.0)++readable;
                        sideTheme=sideTheme&&!rendered.isNull()&&readable>10;
                    }
                    app.setStyleSheet(priorStyle);app.setPalette(priorPalette);widget_events.qWait(40);
                    // Optional integration check with a stylesheet already
                    // resolved by an isolated native OBS process. Do not
                    // parse OBS theme variables or require Colorway in CI.
                    if(qEnvironmentVariableIsSet("HYPERDSP_HOST_QSS")){
                        const auto qssPath=qEnvironmentVariable("HYPERDSP_HOST_QSS");
                        QFile qss(qssPath);
                        const auto priorPaths=QDir::searchPaths("theme");
                        bool nativeTheme=qss.open(QIODevice::ReadOnly);
                        if(nativeTheme){
                            QDir::setSearchPaths("theme",{QFileInfo(qssPath).absolutePath()+"/obs-studio/themes"});
                            if(qEnvironmentVariableIsSet("HYPERDSP_HOST_PALETTE")){
                                QFile paletteFile(qEnvironmentVariable("HYPERDSP_HOST_PALETTE"));
                                if(paletteFile.open(QIODevice::ReadOnly)){
                                    QPalette hostPalette;QDataStream stream(&paletteFile);stream>>hostPalette;
                                    nativeTheme=nativeTheme&&stream.status()==QDataStream::Ok;
                                    app.setPalette(hostPalette);
                                }else nativeTheme=false;
                            }
                            app.setStyleSheet(QString::fromUtf8(qss.readAll()));widget_events.qWait(60);
                            auto* node=static_cast<QGraphicsPathItem*>(item("node",1));
                            auto* fit=builder.findChild<QPushButton*>("fitCanvas");
                            const int expectedHeight=std::clamp(std::max(fit->sizeHint().height(),graph->fontMetrics().height())+12,36,86);
                            auto flowImage=flow->grab().toImage();
                            nativeTheme=nativeTheme&&node&&node->path().boundingRect().height()==expectedHeight&&builder.draft()==draft&&
                                routeChannel->currentData().toString()==voiceId&&duckDepth->value()==18&&
                                !flowImage.isNull()&&(!qEnvironmentVariableIsSet("HYPERDSP_HOST_NOTICE_COLOR")||
                                    flow->palette().color(QPalette::Window)==QColor(qEnvironmentVariable("HYPERDSP_HOST_NOTICE_COLOR")));
                            std::printf("BUILDER_NATIVE_THEME card=%d control=%d notice=%s pass=%d\n",expectedHeight,fit->sizeHint().height(),
                                flow->palette().color(QPalette::Window).name().toUtf8().constData(),nativeTheme);
                            if(qEnvironmentVariableIsSet("HYPERDSP_BUILDER_SCREENSHOT"))
                                builder.grab().save(qEnvironmentVariable("HYPERDSP_BUILDER_SCREENSHOT")+".native.png");
                        }
                        app.setStyleSheet(priorStyle);QDir::setSearchPaths("theme",priorPaths);
                        app.setPalette(priorPalette);widget_events.qWait(40);
                        sideTheme=sideTheme&&nativeTheme;
                    }
                    std::printf("BUILDER_SIDECHAIN_THEME_PASS=%d\n",sideTheme);
                    duck_ok=duck_ok&&sideTheme;
                }
                obs_source_remove(voice);obs_source_release(voice);
            }
            std::printf("BUILDER_DUCKING_PASS=%d\n",duck_ok);ok=ok&&duck_ok;
            auto* meter=builder.findChild<QWidget*>("graphMonitor");
            auto* monitorStatus=builder.findChild<QLabel*>("monitorStatus");
            bool monitored=meter&&monitorStatus;
            if(monitored){
                builder.setDraft(QJsonDocument::fromJson(R"({"schema":1,"nodes":[{"effect":"gain","params":{"gain_db":-6},"inputs":[{"source":-1,"weight":1}]}],"output":0})").object());
                widget_events.mouseClick(apply,Qt::LeftButton);tabs->setCurrentIndex(4);widget_events.qWait(100);
                std::array<float,480> l{},r{};uint64_t start=os_gettime_ns();
                for(unsigned k=0;k<10;++k){
                    for(unsigned j=0;j<480;++j){l[j]=.4f*std::sin(2*std::numbers::pi*(k*480+j)*1500/48000);r[j]=-l[j];}
                    obs_source_audio a{};a.data[0]=(uint8_t*)l.data();a.data[1]=(uint8_t*)r.data();
                    a.frames=480;a.speakers=SPEAKERS_STEREO;a.format=AUDIO_FORMAT_FLOAT_PLANAR;a.samples_per_sec=48000;
                    a.timestamp=start+k*10000000ULL;obs_source_output_audio(source,&a);widget_events.qWait(10);
                }
                widget_events.qWait(80);
                monitored=monitored&&monitorStatus->text().startsWith("Live")&&meter->property("hasFrame").toBool();
                if(qEnvironmentVariableIsSet("HYPERDSP_BUILDER_SCREENSHOT"))
                    builder.grab().save(qEnvironmentVariable("HYPERDSP_BUILDER_SCREENSHOT")+".monitor.png");
                auto* view=builder.findChild<QComboBox*>("monitorView");
                auto* detail=builder.findChild<QLabel*>("monitorDetail");
                monitored=monitored&&view&&detail;
                if(view&&detail){
                    view->setCurrentIndex(1);widget_events.qWait(30);
                    monitored=monitored&&detail->text().contains("-1.000")&&detail->text().contains("-120.0");
                    if(qEnvironmentVariableIsSet("HYPERDSP_BUILDER_SCREENSHOT"))
                        builder.grab().save(qEnvironmentVariable("HYPERDSP_BUILDER_SCREENSHOT")+".stereo.png");
                    view->setCurrentIndex(2);widget_events.qWait(30);
                    monitored=monitored&&detail->text().contains("not a transfer function");
                    if(qEnvironmentVariableIsSet("HYPERDSP_BUILDER_SCREENSHOT"))
                        builder.grab().save(qEnvironmentVariable("HYPERDSP_BUILDER_SCREENSHOT")+".difference.png");
                    view->setCurrentIndex(1);
                }
                auto oldSize=builder.size();builder.resize(420,640);widget_events.qWait(40);
                if(qEnvironmentVariableIsSet("HYPERDSP_BUILDER_SCREENSHOT"))
                    builder.grab().save(qEnvironmentVariable("HYPERDSP_BUILDER_SCREENSHOT")+".monitor-narrow.png");
                builder.resize(oldSize);
                widget_events.qWait(600);
                monitored=monitored&&!meter->property("hasFrame").toBool()&&monitorStatus->text().contains("Waiting")&&detail&&detail->text().isEmpty();
                builder.setDraft(QJsonDocument::fromJson(R"({"schema":1,"nodes":[{"effect":"native:hyperdsp_dynamic_eq_filter:1","params":{"frequency":1500,"threshold":-30,"range_db":-9},"inputs":[{"source":-1,"weight":1}]},{"effect":"native:hyperdsp_dynamics_filter:1","params":{"threshold":-30,"ratio":4},"inputs":[{"source":-1,"weight":1}]},{"effect":"native:hyperdsp_multiband_filter:1","params":{"mid_threshold":-30,"mid_ratio":4,"low_ratio":1,"high_ratio":1},"inputs":[{"source":-1,"weight":1}]},{"effect":"gain","inputs":[{"source":0,"weight":0.3},{"source":1,"weight":0.3},{"source":2,"weight":0.3}]}],"output":3})").object());
                widget_events.mouseClick(apply,Qt::LeftButton);widget_events.qWait(80);
                if(view)view->setCurrentIndex(3);
                for(unsigned k=0;k<100;++k){
                    for(unsigned j=0;j<480;++j){l[j]=.4f*std::sin(2*std::numbers::pi*(k*480+j)*1500/48000);r[j]=-l[j];}
                    obs_source_audio a{};a.data[0]=(uint8_t*)l.data();a.data[1]=(uint8_t*)r.data();
                    a.frames=480;a.speakers=SPEAKERS_STEREO;a.format=AUDIO_FORMAT_FLOAT_PLANAR;a.samples_per_sec=48000;
                    a.timestamp=start+(100+k)*10000000ULL;obs_source_output_audio(source,&a);
                }
                widget_events.qWait(80);
                auto* node=builder.findChild<QComboBox*>("monitorNode");
                monitored=monitored&&node&&node->count()>=3&&node->currentText().contains("Dynamic EQ")&&detail&&detail->text().contains("-9.0 dB");
                if(qEnvironmentVariableIsSet("HYPERDSP_BUILDER_SCREENSHOT"))builder.grab().save(qEnvironmentVariable("HYPERDSP_BUILDER_SCREENSHOT")+".node.png");
                if(node&&node->count()>=3){
                    node->setCurrentIndex(1);widget_events.qWait(20);
                    monitored=monitored&&detail->text().contains("-16.5 dB");
                    node->setCurrentIndex(2);widget_events.qWait(20);
                    monitored=monitored&&detail->text().contains("250 / 2500 Hz");
                    auto normal=builder.size();builder.resize(420,640);widget_events.qWait(30);
                    if(qEnvironmentVariableIsSet("HYPERDSP_BUILDER_SCREENSHOT"))builder.grab().save(qEnvironmentVariable("HYPERDSP_BUILDER_SCREENSHOT")+".bands-narrow.png");
                    builder.resize(normal);
                }
                widget_events.qWait(600);
                monitored=monitored&&node&&node->count()==0&&detail&&detail->text().isEmpty();
                tabs->setCurrentIndex(3);
            }
            std::printf("BUILDER_MONITOR_PASS=%d\n",monitored);ok=ok&&monitored;
            auto* preview=builder.findChild<QPushButton*>("runPreview");
            auto* previewStatus=builder.findChild<QLabel*>("previewStatus");
            auto* previewMode=builder.findChild<QComboBox*>("previewMode");
            bool previewed=preview&&previewStatus&&previewMode;
            if(previewed){
                auto* data=obs_source_get_settings(filter);auto accepted=std::string(obs_data_get_string(data,"graph_json"));obs_data_release(data);
                auto low=QJsonDocument::fromJson(R"({"schema":1,"nodes":[{"effect":"native:hyperdsp_native_filter:1","params":{"frequency":1000},"inputs":[{"source":-1,"weight":1}]}],"output":0})").object();
                builder.setDraft(low);tabs->setCurrentIndex(5);widget_events.mouseClick(preview,Qt::LeftButton);
                auto complete=[&](){for(int i=0;i<100&&!preview->isEnabled();++i)widget_events.qWait(20);return preview->isEnabled();};
                previewed=complete()&&previewStatus->text().contains("Response")&&previewMode->currentData().toInt()==0&&previewMode->count()==2;
                if(qEnvironmentVariableIsSet("HYPERDSP_BUILDER_SCREENSHOT"))
                    builder.grab().save(qEnvironmentVariable("HYPERDSP_BUILDER_SCREENSHOT")+".preview.png");
                previewMode->setCurrentIndex(1);widget_events.qWait(40);
                if(qEnvironmentVariableIsSet("HYPERDSP_BUILDER_SCREENSHOT"))
                    builder.grab().save(qEnvironmentVariable("HYPERDSP_BUILDER_SCREENSHOT")+".tone.png");
                auto clip=QJsonDocument::fromJson(R"({"schema":1,"nodes":[{"effect":"native:hyperdsp_color_filter:3","params":{"drive":24},"inputs":[{"source":-1,"weight":1}]}],"output":0})").object();
                builder.setDraft(clip);widget_events.qWait(180);
                previewed=previewed&&previewStatus->text().contains("changed");
                widget_events.mouseClick(preview,Qt::LeftButton);
                previewed=complete()&&previewed&&previewMode->count()==1&&previewStatus->text().contains("Tone");
                auto invalid=clip;invalid["output"]=9;builder.setDraft(invalid);widget_events.mouseClick(preview,Qt::LeftButton);
                previewed=complete()&&previewed&&previewStatus->text().startsWith("Error");
                data=obs_source_get_settings(filter);previewed=previewed&&accepted==obs_data_get_string(data,"graph_json");obs_data_release(data);
            }
            std::printf("BUILDER_PREVIEW_PASS=%d\n",previewed);ok=ok&&previewed;
            auto* renderAudition=builder.findChild<QPushButton*>("renderAudition");
            auto* dry=builder.findChild<QPushButton*>("playDry");
            auto* wet=builder.findChild<QPushButton*>("playWet");
            auto* stop=builder.findChild<QPushButton*>("stopAudition");
            auto* signal=builder.findChild<QComboBox*>("auditionSignal");
            auto* device=builder.findChild<QComboBox*>("auditionDevice");
            auto* auditionStatus=builder.findChild<QLabel*>("auditionStatus");
            bool auditioned=renderAudition&&dry&&wet&&stop&&signal&&device&&auditionStatus;
            if(auditioned){
                auto* data=obs_source_get_settings(filter);auto accepted=std::string(obs_data_get_string(data,"graph_json"));obs_data_release(data);
                auto draft=QJsonDocument::fromJson(R"({"schema":1,"nodes":[{"effect":"gain","params":{"gain_db":-6},"inputs":[{"source":-1,"weight":1}]}],"output":0})").object();
                builder.setDraft(draft);tabs->setCurrentIndex(6);signal->setCurrentIndex(1);
                widget_events.mouseClick(renderAudition,Qt::LeftButton);
                for(int i=0;i<150&&!renderAudition->isEnabled();++i)widget_events.qWait(20);
                auditioned=auditionStatus->text().startsWith("Ready")&&!dry->isEnabled()&&!wet->isEnabled();
                // Once explicitly rendered, draft edits regenerate isolated A/B without playing.
                auto changed=draft;auto nodes=changed.value("nodes").toArray();auto node=nodes[0].toObject();auto params=node["params"].toObject();params["gain_db"]=-12;node["params"]=params;nodes[0]=node;changed["nodes"]=nodes;
                builder.setDraft(changed);widget_events.qWait(120);
                auditioned=auditioned&&!dry->isEnabled()&&!wet->isEnabled()&&!stop->isEnabled();
                for(int i=0;i<150&&!auditionStatus->text().startsWith("Ready");++i)widget_events.qWait(20);
                auditioned=auditioned&&auditionStatus->text().startsWith("Ready")&&!stop->isEnabled();
                // Missing or stale output identities must fail closed, never
                // fall through to the system default. No physical device opened.
                auto* refreshDevices=builder.findChild<QPushButton*>("refreshAuditionDevices");
                for(int i=0;i<300&&refreshDevices&&!refreshDevices->isEnabled();++i)widget_events.qWait(20);
                auditioned=auditioned&&refreshDevices&&refreshDevices->isEnabled()&&device->currentIndex()==0;
                device->addItem("Missing test output","hyperdsp-nonexistent-device-id");
                device->setCurrentIndex(device->count()-1);
                auditioned=auditioned&&dry->isEnabled();
                widget_events.mouseClick(dry,Qt::LeftButton);
                for(int i=0;i<150&&!auditionStatus->text().startsWith("Error");++i)widget_events.qWait(20);
                auditioned=auditioned&&auditionStatus->text().startsWith("Error")&&!stop->isEnabled();
                device->setCurrentIndex(0);device->removeItem(device->count()-1);
                if(qEnvironmentVariableIsSet("HYPERDSP_AUDITION_TEST_SINK")){
                    auto sink=qEnvironmentVariable("HYPERDSP_AUDITION_TEST_SINK");
                    for(int i=0;i<100&&device->findData(sink)<0;++i)widget_events.qWait(20);
                    int index=device->findData(sink);auditioned=auditioned&&index>=0;
                    if(index>=0){
                        device->setCurrentIndex(index);auditioned=auditioned&&dry->isEnabled()&&wet->isEnabled();
                        widget_events.mouseClick(dry,Qt::LeftButton);
                        for(int i=0;i<300&&!auditionStatus->text().startsWith("Finished");++i)widget_events.qWait(20);
                        std::printf("AUDITION_DRY %s\n",qPrintable(auditionStatus->text()));std::fflush(stdout);
                        auditioned=auditioned&&auditionStatus->text().startsWith("Finished");
                        widget_events.mouseClick(wet,Qt::LeftButton);widget_events.qWait(120);
                        tabs->setCurrentIndex(5);widget_events.qWait(200);tabs->setCurrentIndex(6);
                        auditioned=auditioned&&!stop->isEnabled();
                        for(int i=0;i<300&&refreshDevices&&!refreshDevices->isEnabled();++i)widget_events.qWait(20);
                        auditioned=auditioned&&device->currentData().toString()==sink;
                    }
                }
                QTemporaryFile wave(QDir::tempPath()+"/hyperdsp-XXXXXX.wav");
                bool made=wave.open();
                if(made){
                    QDataStream wav(&wave);wav.setByteOrder(QDataStream::LittleEndian);
                    wav.writeRawData("RIFF",4);wav<<quint32(36+1600);wav.writeRawData("WAVEfmt ",8);
                    wav<<quint32(16)<<quint16(1)<<quint16(1)<<quint32(8000)<<quint32(16000)<<quint16(2)<<quint16(16);
                    wav.writeRawData("data",4);wav<<quint32(1600);
                    for(int j=0;j<800;++j)wav<<qint16(8192*std::sin(2*std::numbers::pi*j/16));
                    wave.flush();wave.close();
                    signal->setCurrentIndex(3);
                    auto* choose=builder.findChild<QPushButton*>("chooseAuditionFile");
                    auditioned=auditioned&&choose;
                    if(choose){
                        QTimer select;select.setInterval(100);
                        int tries=0;
                        QObject::connect(&select,&QTimer::timeout,&builder,[&]{
                            ++tries;
                            for(auto* widget:QApplication::topLevelWidgets()){
                                auto* dialog=qobject_cast<QFileDialog*>(widget);
                                if(!dialog||!dialog->isVisible())continue;
                                if(tries>30){dialog->reject();return;}
                                dialog->setDirectory(QFileInfo(wave.fileName()).absolutePath());
                                dialog->selectFile(QFileInfo(wave.fileName()).fileName());
                                if(auto* edit=dialog->findChild<QLineEdit*>("fileNameEdit"))edit->setText(wave.fileName());
                                QMetaObject::invokeMethod(dialog,"accept",Qt::QueuedConnection);
                                return;
                            }
                        });
                        select.start();
                        widget_events.mouseClick(choose,Qt::LeftButton);
                        select.stop();
                        widget_events.mouseClick(renderAudition,Qt::LeftButton);
                        for(int i=0;i<150&&!renderAudition->isEnabled();++i)widget_events.qWait(20);
                        std::printf("AUDITION_FILE %s\n",qPrintable(auditionStatus->text()));std::fflush(stdout);
                        auditioned=auditioned&&auditionStatus->text().startsWith("Ready")&&auditionStatus->text().contains("8 kHz")&&auditionStatus->text().contains("1 ch");
                        if(qEnvironmentVariableIsSet("HYPERDSP_AUDITION_TEST_SINK")&&wet->isEnabled()){
                            widget_events.mouseClick(wet,Qt::LeftButton);
                            for(int i=0;i<150&&!auditionStatus->text().startsWith("Finished");++i)widget_events.qWait(20);
                            auditioned=auditioned&&auditionStatus->text().startsWith("Finished");
                        }
                    }
                }else auditioned=false;
                if(qEnvironmentVariableIsSet("HYPERDSP_BUILDER_SCREENSHOT"))
                    builder.grab().save(qEnvironmentVariable("HYPERDSP_BUILDER_SCREENSHOT")+".audition.png");
                draft["output"]=9;builder.setDraft(draft);widget_events.qWait(150);
                auditioned=auditioned&&!dry->isEnabled()&&!wet->isEnabled()&&!stop->isEnabled();
                for(int i=0;i<150&&!auditionStatus->text().startsWith("Error");++i)widget_events.qWait(20);
                auditioned=auditioned&&auditionStatus->text().startsWith("Error");
                data=obs_source_get_settings(filter);auditioned=auditioned&&accepted==obs_data_get_string(data,"graph_json");obs_data_release(data);
            }
            std::printf("BUILDER_AUDITION_PASS=%d\n",auditioned);ok=ok&&auditioned;
            widget_events.qWait(80);
            if(qEnvironmentVariableIsSet("HYPERDSP_BUILDER_SCREENSHOT"))builder.grab().save(qEnvironmentVariable("HYPERDSP_BUILDER_SCREENSHOT"));
        }
    }
    bool persisted=storage.isValid();
    QJsonObject saved=QJsonDocument::fromJson(R"({"schema":1,"nodes":[{"effect":"gain","params":{"gain_db":-3},"inputs":[{"source":-1,"weight":1}]}],"output":0})").object();
    QPointF position;
    {
        hyperdsp::EffectBuilder editor(nullptr,storage.path(),QString::fromUtf8(argv[2])+"/examples/graphs");
        editor.resize(880,620);editor.show();editor.setDraft(saved);widget_events.qWait(40);
        auto* graph=editor.findChild<QGraphicsView*>("graph");
        auto* tabs=editor.findChild<QTabWidget*>("builderTabs");
        auto* name=editor.findChild<QLineEdit*>("presetName");
        auto* list=editor.findChild<QListWidget*>("presetList");
        auto* save=editor.findChild<QPushButton*>("savePreset");
        auto* load=editor.findChild<QPushButton*>("loadPreset");
        auto* fresh=editor.findChild<QPushButton*>("newDraft");
        auto* previous=editor.findChild<QPushButton*>("previousDraft");
        persisted=persisted&&graph&&tabs&&name&&list&&save&&load&&fresh&&previous;
        if(persisted){
            QGraphicsItem* node=nullptr;
            for(auto* i:graph->scene()->items())if(i->data(1)=="node"&&i->data(0).toInt()==0)node=i;
            persisted=persisted&&node;
            if(node){
                auto start=graph->mapFromScene(node->sceneBoundingRect().center());
                auto pos=node->pos();
                widget_events.mousePress(graph->viewport(),Qt::LeftButton,Qt::NoModifier,start);
                widget_events.mouseMove(graph->viewport(),start+QPoint(0,48),20);
                widget_events.mouseRelease(graph->viewport(),Qt::LeftButton,Qt::NoModifier,start+QPoint(0,48));
                position=node->pos();persisted=persisted&&position!=pos;
            }
            tabs->setCurrentIndex(7);name->setText("Local example");widget_events.mouseClick(save,Qt::LeftButton);
            int row=-1;for(int i=0;i<list->count();++i)if(list->item(i)->text().contains("Local example"))row=i;
            persisted=persisted&&row>=0&&list->count()>=12;
            widget_events.mouseClick(fresh,Qt::LeftButton);
            persisted=persisted&&editor.draft().value("nodes").toArray().isEmpty();
            widget_events.mouseClick(previous,Qt::LeftButton);
            persisted=persisted&&editor.draft()==saved;
            widget_events.mouseClick(fresh,Qt::LeftButton);
            if(row>=0){list->setCurrentRow(row);widget_events.mouseClick(load,Qt::LeftButton);}
            persisted=persisted&&editor.draft()==saved;
            auto* append=editor.findChild<QPushButton*>("appendRack");
            auto* insert=editor.findChild<QPushButton*>("insertRack");
            auto* undo=editor.findChild<QPushButton*>("undoDraft");
            auto* redo=editor.findChild<QPushButton*>("redoDraft");
            bool rackOk=append&&insert&&undo&&redo&&row>=0;
            if(rackOk){
                auto* live=obs_source_get_settings(filter);std::string accepted=obs_data_get_string(live,"graph_json");obs_data_release(live);
                list->setCurrentRow(row);append->click();
                auto expanded=editor.draft();
                rackOk=expanded.value("nodes").toArray().size()==2&&expanded.value("output")==1;
                auto verifyRackAudio=[&](const QJsonObject& draft){
                    auto raw=QJsonDocument(draft).toJson(QJsonDocument::Compact);
                    auto response=hyperdsp::preview_graph(raw.toStdString(),48000,2,1000,-12);
                    calldata_t data;calldata_init(&data);
                    calldata_set_string(&data,"graph",raw.constData());calldata_set_bool(&data,"validate_only",true);
                    bool valid=proc_handler_call(obs_source_get_proc_handler(filter),"hyperdsp_graph_apply_v1",&data)&&calldata_bool(&data,"ok");
                    calldata_free(&data);
                    return valid&&response.ok&&std::abs(response.output_rms_db-response.input_rms_db+6)<.001;
                };
                rackOk=rackOk&&verifyRackAudio(expanded);
                auto* groups=editor.findChild<QListWidget*>("rackGroupList");
                auto* toggle=editor.findChild<QPushButton*>("toggleRackGroup");
                auto* wrap=editor.findChild<QPushButton*>("groupEntireGraph");
                rackOk=rackOk&&groups&&toggle&&wrap;
                if(groups&&toggle&&wrap){
                    tabs->setCurrentIndex(8);
                    rackOk=rackOk&&groups->count()==1;
                    wrap->click();rackOk=rackOk&&groups->count()==2;
                    auto* bypass=editor.findChild<QPushButton*>("bypassRackGroup");
                    rackOk=rackOk&&bypass;
                    if(bypass){
                        groups->setCurrentRow(0);bypass->click();
                        auto dry=editor.draft();
                        auto response=hyperdsp::preview_graph(QJsonDocument(dry).toJson(QJsonDocument::Compact).toStdString(),48000,2,1000,-12);
                        rackOk=rackOk&&dry.value("bypass_racks").toArray()==QJsonArray{QJsonValue(QJsonArray{0,1})}&&response.ok&&
                            std::abs(response.output_rms_db-response.input_rms_db)<.001;
                        auto* live=obs_source_get_settings(filter);
                        rackOk=rackOk&&accepted==obs_data_get_string(live,"graph_json");obs_data_release(live);
                        undo->click();rackOk=rackOk&&editor.draft()==expanded;
                        redo->click();rackOk=rackOk&&editor.draft()==dry;
                        bypass->click();rackOk=rackOk&&editor.draft()==expanded;
                        // Drop the bypass toggle history so the original
                        // group/collapse checks retain their expected steps.
                        undo->click();undo->click();
                    }

                    // Outer group is listed first, with the nested rack indented.
                    groups->setCurrentRow(0);toggle->click();
                    unsigned cards=0,visible=0,boundary=0;
                    for(auto* i:graph->scene()->items()){
                        cards+=i->data(1)=="rack";
                        visible+=i->data(1)=="node"&&i->data(0).toInt()>=0;
                        boundary+=i->data(1)=="rackCable";
                    }
                    rackOk=rackOk&&cards==1&&visible==0&&boundary==2&&editor.draft()==expanded;
                    rackOk=rackOk&&verifyRackAudio(editor.draft());
                    // Recovery of the nested collapse state in a fresh editor.
                    widget_events.qWait(650);
                    hyperdsp::BuilderStorage recovery(storage.path());hyperdsp::BuilderDocument restored;QString err;
                    rackOk=rackOk&&recovery.readRecovery(restored,err)&&restored.groups.size()==2&&restored.groups.back().collapsed;
                    if(restored.groups.size()==2){
                        QTemporaryDir groupedStorage;
                        hyperdsp::BuilderStorage grouped(groupedStorage.path());
                        rackOk=rackOk&&grouped.saveRecovery(restored,err);
                        hyperdsp::EffectBuilder reopened(nullptr,groupedStorage.path(),QString::fromUtf8(argv[2])+"/examples/graphs");
                        reopened.resize(880,620);reopened.show();widget_events.qWait(40);
                        auto* view=reopened.findChild<QGraphicsView*>("graph");QGraphicsItem* card=nullptr;
                        if(view)for(auto* item:view->scene()->items())if(item->data(1)=="rack")card=item;
                        rackOk=rackOk&&card&&reopened.draft()==expanded;
                        if(card){
                            auto point=view->mapFromScene(card->sceneBoundingRect().center());
                            QMouseEvent event(QEvent::MouseButtonDblClick,QPointF(point),QPointF(view->viewport()->mapToGlobal(point)),Qt::LeftButton,Qt::LeftButton,Qt::NoModifier);
                            QApplication::sendEvent(view->viewport(),&event);widget_events.qWait(40);
                            unsigned restoredNodes=0;
                            for(auto* i:view->scene()->items())restoredNodes+=i->data(1)=="node"&&i->data(0).toInt()>=0;
                            rackOk=rackOk&&restoredNodes==2&&reopened.draft()==expanded;
                        }
                    }
                    undo->click();rackOk=rackOk&&editor.draft()==expanded&&groups->count()==2;
                    undo->click();rackOk=rackOk&&editor.draft()==expanded&&groups->count()==1;
                    tabs->setCurrentIndex(7);
                }

                undo->click();rackOk=rackOk&&editor.draft()==saved;
                redo->click();rackOk=rackOk&&editor.draft()==expanded;
                undo->click();
                // Select the original input cable and insert the saved rack.
                QGraphicsItem* cable=nullptr;
                for(auto* item:graph->scene()->items())if(item->data(1)=="cable"&&item->data(0).toInt()==0)cable=item;
                graph->scene()->clearSelection();if(cable)cable->setSelected(true);
                tabs->setCurrentIndex(7);insert->click();auto spliced=editor.draft();auto nodes=spliced.value("nodes").toArray();
                rackOk=rackOk&&cable&&nodes.size()==2&&spliced.value("output")==0;
                if(nodes.size()==2)rackOk=rackOk&&nodes[0].toObject().value("inputs").toArray()[0].toObject().value("source")==1;
                rackOk=rackOk&&verifyRackAudio(spliced);
                undo->click();rackOk=rackOk&&editor.draft()==saved;
                live=obs_source_get_settings(filter);rackOk=rackOk&&accepted==obs_data_get_string(live,"graph_json");obs_data_release(live);
            }
            std::printf("BUILDER_RACK_WIDGET_PASS=%d\n",rackOk);persisted=persisted&&rackOk;
            if(qEnvironmentVariableIsSet("HYPERDSP_BUILDER_SCREENSHOT"))editor.grab().save(qEnvironmentVariable("HYPERDSP_BUILDER_SCREENSHOT")+".presets.png");
            int bundled=-1;
            for(int i=0;i<list->count();++i)if(list->item(i)->data(Qt::UserRole+1).toBool()&&list->item(i)->text().startsWith("Envelope Wah"))bundled=i;
            persisted=persisted&&bundled>=0;
            if(bundled>=0){
                auto* before=obs_source_get_settings(filter);auto accepted=std::string(obs_data_get_string(before,"graph_json"));obs_data_release(before);
                list->setCurrentRow(bundled);widget_events.mouseClick(load,Qt::LeftButton);
                persisted=persisted&&editor.draft().value("routes").toArray().size()==1&&editor.draft().value("nodes").toArray().size()==3;
                auto* after=obs_source_get_settings(filter);persisted=persisted&&accepted==obs_data_get_string(after,"graph_json");obs_data_release(after);
                widget_events.mouseClick(previous,Qt::LeftButton);persisted=persisted&&editor.draft()==saved;
            }
            widget_events.qWait(650); // autosave without Apply
            hyperdsp::BuilderStorage store(storage.path());hyperdsp::BuilderDocument doc;QString error;
            persisted=persisted&&store.readRecovery(doc,error)&&doc.graph==saved&&doc.positions.at(0)==position;
        }
    }
    {
        hyperdsp::EffectBuilder recovered(nullptr,storage.path(),QString::fromUtf8(argv[2])+"/examples/graphs");
        auto* graph=recovered.findChild<QGraphicsView*>("graph");auto* target=recovered.findChild<QComboBox*>("target");
        persisted=persisted&&recovered.draft()==saved&&target&&target->currentIndex()==-1&&graph;
        bool layout=false;
        if(graph)for(auto* i:graph->scene()->items())if(i->data(1)=="node"&&i->data(0).toInt()==0)layout=i->pos()==position;
        persisted=persisted&&layout;
        auto* refresh=recovered.findChild<QPushButton*>("refreshTargets");
        if(refresh)refresh->click();
        persisted=persisted&&refresh&&target->currentIndex()==-1;
    }
    const QByteArray corruptBytes="{not a recovery document";
    {
        QFile bad(storage.filePath("recovery.json"));
        persisted=persisted&&bad.open(QIODevice::WriteOnly)&&bad.write(corruptBytes)==corruptBytes.size();bad.close();
        hyperdsp::EffectBuilder editor(nullptr,storage.path(),QString::fromUtf8(argv[2])+"/examples/graphs");
        editor.setDraft(saved);widget_events.qWait(550);
        persisted=persisted&&bad.open(QIODevice::ReadOnly)&&bad.readAll()==corruptBytes;bad.close();
        auto* fresh=editor.findChild<QPushButton*>("newDraft");
        if(fresh)fresh->click();
        auto backups=QDir(storage.path()).entryList({"recovery-unreadable-*.json"},QDir::Files);
        persisted=persisted&&fresh&&backups.size()==1;
        if(backups.size()==1){QFile backup(storage.filePath(backups.first()));persisted=persisted&&backup.open(QIODevice::ReadOnly)&&backup.readAll()==corruptBytes;}
        hyperdsp::BuilderStorage store(storage.path());hyperdsp::BuilderDocument doc;QString error;
        persisted=persisted&&store.readRecovery(doc,error)&&doc.graph.value("nodes").toArray().isEmpty();
    }
    std::printf("BUILDER_PERSISTENCE_PASS=%d\n",persisted);ok=ok&&persisted;
    {
        using namespace hyperdsp;
        auto parse=[](const char* json){return QJsonDocument::fromJson(json).object();};
        // Fan-out distributes every upstream signed weight into downstream
        // edges and remaps surviving indices, bindings and saved positions.
        BuilderDocument d{parse(R"({"schema":1,"nodes":[{"effect":"gain","inputs":[{"source":-1,"weight":1}]},{"effect":"gain","inputs":[{"source":-1,"weight":0.5},{"source":0,"weight":-2}]},{"effect":"gain","inputs":[{"source":1,"weight":0.5}]},{"effect":"gain","inputs":[{"source":1,"weight":-1},{"source":2,"weight":1}]}],"output":3,"controls":[{"id":"shared","bindings":[{"node":1},{"node":3}]}],"routes":[{"control":"shared"}]})"),{{-1,{0,0}},{-2,{800,0}},{0,{100,0}},{1,{200,0}},{2,{300,0}},{3,{400,0}}},{}};
        QString error;
        bool core=builder_edit::eraseNode(d,1,error);
        QJsonObject script{{"effect","faust:/reviewed.dsp"},{"trusted",true},{"params",QJsonObject{{"gain",.5}}}};
        builder_edit::replaceScriptIdentity(script,"faust:/reviewed.dsp");
        core&=script.value("trusted").toBool();
        builder_edit::replaceScriptIdentity(script,"faust:/different.dsp");
        core&=script.value("effect").toString()=="faust:/different.dsp"&&!script.contains("trusted")&&
              script.value("params").toObject().value("gain").toDouble()==.5;
        auto n=d.graph.value("nodes").toArray();
        core&=n.size()==3&&d.graph.value("output")==2&&d.positions.at(1)==QPointF(300,0)&&d.positions.at(2)==QPointF(400,0)&&d.positions.size()==5;
        if(n.size()==3){
            core&=n[1].toObject().value("inputs")==QJsonArray{QJsonObject{{"source",-1},{"weight",.25}},QJsonObject{{"source",0},{"weight",-1}}};
            core&=n[2].toObject().value("inputs")==QJsonArray{QJsonObject{{"source",-1},{"weight",-.5}},QJsonObject{{"source",0},{"weight",2}},QJsonObject{{"source",1},{"weight",1}}};
        }
        core&=d.graph.value("controls").toArray()[0].toObject().value("bindings")==QJsonArray{QJsonObject{{"node",2}}}&&d.graph.value("routes").toArray().size()==1;
        // Invalid rewrites must not mutate a draft or its layout.
        auto overflow=parse(R"({"schema":1,"nodes":[{"effect":"gain","inputs":[{"source":-1,"weight":4}]},{"effect":"gain","inputs":[{"source":0,"weight":2}]}],"output":1})");
        BuilderDocument invalid{overflow,{{0,{100,100}}},{}};
        auto prior=invalid;
        core&=!builder_edit::eraseNode(invalid,0,error)&&invalid.graph==prior.graph&&invalid.positions==prior.positions;
        core&=!builder_edit::eraseNode(invalid,1,error)&&invalid.graph==prior.graph;
        auto cyclic=parse(R"({"schema":1,"nodes":[{"effect":"gain","inputs":[{"source":1,"weight":1}]},{"effect":"gain","inputs":[{"source":0,"weight":1}]}],"output":1})");
        invalid.graph=cyclic;prior=invalid;
        core&=!builder_edit::layout(invalid,error)&&invalid.positions==prior.positions;
        core&=!builder_edit::splice(invalid,0,0,"gain",error)&&invalid.graph==prior.graph;
        // Malformed imported bindings are not silently deleted or converted.
        invalid.graph=parse(R"({"schema":1,"nodes":[{"effect":"gain","inputs":[{"source":-1,"weight":1}]},{"effect":"gain","inputs":[{"source":0,"weight":1}]}],"output":1})");invalid.graph["controls"]="malformed";prior=invalid;
        core&=!builder_edit::eraseNode(invalid,0,error)&&invalid.graph==prior.graph;
        invalid.graph=parse(R"({"schema":1,"nodes":[{"effect":"gain","inputs":[{"source":-1,"weight":1}]},{"effect":"gain","inputs":[{"source":0,"weight":1}]}],"output":1,"controls":[{"id":"bad","bindings":[{"node":999}]}]})");
        prior=invalid;
        core&=!builder_edit::eraseNode(invalid,0,error)&&invalid.graph==prior.graph;
        // The direct input/output cable can accept the first effect.
        BuilderDocument empty{parse(R"({"schema":1,"nodes":[],"output":-1})"),{{-1,{10,28}},{-2,{142,28}}},{}};
        core&=builder_edit::splice(empty,-2,-1,"gain",error)&&empty.graph.value("output")==0&&empty.graph.value("nodes").toArray().size()==1;
        core&=builder_edit::eraseNode(empty,0,error)&&empty.graph.value("output")==-1&&empty.graph.value("nodes").toArray().isEmpty();
        // A complete 16-node chain cannot accept another insert.
        QJsonArray limit;
        for(int i=0;i<16;++i)limit.append(QJsonObject{{"effect","gain"},{"inputs",QJsonArray{QJsonObject{{"source",i-1},{"weight",1}}}}});
        BuilderDocument full{{{"schema",1},{"nodes",limit},{"output",15}},{},{}};
        prior=full;core&=!builder_edit::splice(full,-2,-1,"gain",error)&&full.graph==prior.graph;
        std::printf("BUILDER_EDIT_CORE_PASS=%d\n",core);ok&=core;
    }

    {
        // Non-topological node indices, signed weighted fan-out, and controls.
        QTemporaryDir editStorage;
        hyperdsp::EffectBuilder editor(nullptr,editStorage.path(),QString::fromUtf8(argv[2])+"/examples/graphs");
        editor.resize(1000,720);editor.show();widget_events.qWait(40);
        auto draft=QJsonDocument::fromJson(R"({"schema":1,"nodes":[{"effect":"gain","inputs":[{"source":2,"weight":-0.5},{"source":1,"weight":0.25}]},{"effect":"gain","inputs":[{"source":-1,"weight":1}]},{"effect":"gain","inputs":[{"source":1,"weight":2}]}],"output":0,"controls":[{"id":"keep","name":"Keep","default":0.5,"bindings":[{"node":1,"parameter":"gain_db","low":-6,"high":0}]},{"id":"drop","name":"Drop","default":0.5,"bindings":[{"node":2,"parameter":"gain_db","low":-6,"high":0}]}],"routes":[{"control":"drop","source":1,"amount":0.5}]})").object();
        editor.setDraft(draft);
        auto* view=editor.findChild<QGraphicsView*>("graph");
        auto* remove=editor.findChild<QPushButton*>("removeNode");
        auto* undo=editor.findChild<QPushButton*>("undoDraft");
        auto* redo=editor.findChild<QPushButton*>("redoDraft");
        auto* layout=editor.findChild<QPushButton*>("autoLayout");
        auto* insert=editor.findChild<QPushButton*>("insertNode");
        auto* tabs=editor.findChild<QTabWidget*>("builderTabs");
        auto* search=editor.findChild<QLineEdit*>("search");
        auto* library=editor.findChild<QListWidget*>("library");
        auto* apply=editor.findChild<QPushButton*>("applyGraph");
        auto find=[&](QString role,int id,int row=-1)->QGraphicsItem*{
            if(view)for(auto* i:view->scene()->items())
                if(i->data(1)==role&&i->data(0).toInt()==id&&(row<0||i->data(2).toInt()==row))return i;
            return nullptr;
        };
        auto select=[&](QGraphicsItem* i){if(!i)return false;view->scene()->clearSelection();i->setSelected(true);return true;};
        auto live=[&]{auto* s=obs_source_get_settings(filter);auto value=QByteArray(obs_data_get_string(s,"graph_json"));obs_data_release(s);return value;};
        const auto accepted=live();
        bool edit=remove&&view&&select(find("node",2));
        if(remove)remove->click();
        auto removed=editor.draft();auto nodes=removed.value("nodes").toArray();
        bool deleted=nodes.size()==2&&nodes[0].toObject().value("inputs").toArray()==QJsonArray{QJsonObject{{"source",1},{"weight",-.75}}}&&removed.value("controls").toArray().size()==1&&removed.value("routes").toArray().isEmpty()&&live()==accepted;
        std::printf("BUILDER_DELETE_INTERIOR=%d\n",deleted);edit&=deleted;
        edit&=undo&&redo&&layout&&insert&&tabs&&search&&library&&apply;
        if(undo&&redo&&layout&&insert&&tabs&&search&&library&&apply){
            undo->click();edit&=editor.draft()==draft;
            redo->click();edit&=editor.draft()==removed;
            undo->click();
            // Auto-layout follows dependencies, not node index.
            layout->click();
            bool ranks=find("node",1)&&find("node",2)&&find("node",0)&&find("node",1)->x()<find("node",2)->x()&&find("node",2)->x()<find("node",0)->x();
            edit&=ranks;
            if(qEnvironmentVariableIsSet("HYPERDSP_BUILDER_SCREENSHOT"))
                editor.grab().save(qEnvironmentVariable("HYPERDSP_BUILDER_SCREENSHOT")+".layout.png");
            undo->click();edit&=editor.draft()==draft;
            redo->click();edit&=find("node",1)->x()<find("node",2)->x();
            // Insert Gain on a signed cable. Original weight is retained
            // upstream of the inserted effect; downstream cable is unity.
            // The inspector follows the cable destination, but the node
            // removal button must not silently remove that node.
            edit&=select(find("cable",2,0));remove->click();edit&=editor.draft()==draft;
            edit&=select(find("cable",0,0));
            tabs->setCurrentIndex(0);search->setText("gain weighted");library->setCurrentRow(0);
            insert->click();
            auto spliced=editor.draft();auto newNodes=spliced.value("nodes").toArray();
            bool splice=newNodes.size()==4&&newNodes[3].toObject().value("inputs").toArray()==QJsonArray{QJsonObject{{"source",2},{"weight",-.5}}}&&newNodes[0].toObject().value("inputs").toArray()[0].toObject()==QJsonObject{{"source",3},{"weight",1}}&&live()==accepted;
            edit&=splice;
            undo->click();edit&=editor.draft()==draft;
            redo->click();edit&=editor.draft()==spliced;
            // Undo is draft-only even after a real Apply.
            apply->click();const auto applied=live();
            edit&=QJsonDocument::fromJson(applied).object()==spliced;
            undo->click();edit&=editor.draft()==draft&&live()==applied;
            // A new edit discards the redo branch.
            edit&=select(find("node",2));remove->click();
            edit&=editor.draft()==removed&&!redo->isEnabled();

            // Parameter history, canvas shortcut, and one history step per drag.
            editor.setDraft(draft);
            edit&=select(find("node",0));
            auto* gain=editor.findChild<QDoubleSpinBox*>("param_gain_db");
            if(gain){gain->setValue(3);edit&=editor.draft()!=draft;undo->click();edit&=editor.draft()==draft;redo->click();edit&=editor.draft()!=draft;}
            else edit=false;
            editor.setDraft(draft);
            auto* node=find("node",0);
            if(node){
                const auto pos=node->pos();const auto start=view->mapFromScene(node->sceneBoundingRect().center());
                widget_events.mousePress(view->viewport(),Qt::LeftButton,Qt::NoModifier,start);
                widget_events.mouseMove(view->viewport(),start+QPoint(0,20),15);
                widget_events.mouseMove(view->viewport(),start+QPoint(0,40),15);
                widget_events.mouseRelease(view->viewport(),Qt::LeftButton,Qt::NoModifier,start+QPoint(0,40));
                const auto moved=find("node",0)->pos();edit&=moved!=pos;
                widget_events.keyClick(view,Qt::Key_Z,Qt::ControlModifier);
                edit&=find("node",0)->pos()==pos&&!undo->isEnabled();
                redo->click();edit&=find("node",0)->pos()==moved&&editor.draft()==draft;
            }else edit=false;
            editor.setDraft(draft);
            // Delete on a selected node is the same reversible draft operation
            // as the Remove node button; cable Delete remains disconnect.
            edit&=select(find("node",2));
            widget_events.keyClick(view,Qt::Key_Delete);
            edit&=editor.draft()==removed;
            undo->click();edit&=editor.draft()==draft;
            // Exercise the actual production audio filter after insertion
            // and undo, not just the accepted settings object.
            auto dry=QJsonDocument::fromJson(R"({"schema":1,"nodes":[{"effect":"gain","inputs":[{"source":-1,"weight":1}]}],"output":0})").object();
            editor.setDraft(dry);apply->click();
            auto signalMatches=[&](float expected){
                hyperdsp::GraphMonitorFrame frame;
                auto read=[&]{
                    calldata_t call{};calldata_set_ptr(&call,"frame",&frame);
                    bool ready=proc_handler_call(obs_source_get_proc_handler(filter),"hyperdsp_graph_monitor_v1",&call)&&calldata_bool(&call,"available");
                    calldata_free(&call);return ready;
                };
                read();const auto old=frame.sequence;
                std::array<float,480> l{},r{};uint64_t start=os_gettime_ns();
                for(unsigned k=0;k<10;++k){
                    for(unsigned j=0;j<l.size();++j){l[j]=.4f*std::sin(2*std::numbers::pi*(k*480+j)*1500/48000);r[j]=-l[j];}
                    obs_source_audio a{};a.data[0]=(uint8_t*)l.data();a.data[1]=(uint8_t*)r.data();
                    a.frames=480;a.speakers=SPEAKERS_STEREO;a.format=AUDIO_FORMAT_FLOAT_PLANAR;a.samples_per_sec=48000;
                    a.timestamp=start+k*10000000ULL;obs_source_output_audio(source,&a);widget_events.qWait(10);
                }
                if(!read()||frame.sequence==old)return false;
                double error=0,energy=0;
                for(unsigned i=0;i<frame.input.size();++i){
                    error=std::max(error,double(std::abs(frame.output[i]-expected*frame.input[i])));
                    energy+=double(frame.input[i])*frame.input[i];
                }
                return energy>1&&error<1e-5;
            };
            bool audio=signalMatches(1.f);
            edit&=select(find("cable",-2));
            tabs->setCurrentIndex(0);search->setText("gain weighted");library->setCurrentRow(0);insert->click();
            auto* inserted=editor.findChild<QDoubleSpinBox*>("param_gain_db");
            if(inserted)inserted->setValue(-6);else audio=false;
            audio&=signalMatches(1.f);apply->click();audio&=signalMatches(std::pow(10.f,-6.f/20.f));
            undo->click();audio&=signalMatches(std::pow(10.f,-6.f/20.f));
            apply->click();audio&=signalMatches(1.f);
            std::printf("BUILDER_EDIT_AUDIO_PASS=%d\n",audio);edit&=audio;
            // Live editing is explicitly armed against the applied draft.
            auto* liveEdit=editor.findChild<QCheckBox*>("liveParameters");
            bool live_ok=liveEdit&&!liveEdit->isChecked();
            if(liveEdit){
                liveEdit->setChecked(true);live_ok&=liveEdit->isChecked();
                edit&=select(find("node",1));
                auto* gain=editor.findChild<QDoubleSpinBox*>("param_gain_db");
                if(gain){
                    gain->setValue(-3);gain->setValue(-12);widget_events.qWait(180);
                    live_ok&=liveEdit->isChecked()&&signalMatches(std::pow(10.f,-12.f/20));
                    live_ok&=QJsonDocument::fromJson(live()).object()==editor.draft();
                    undo->click();live_ok&=!liveEdit->isChecked()&&signalMatches(std::pow(10.f,-12.f/20));
                    // A dirty draft cannot arm a live transaction.
                    liveEdit->setChecked(true);live_ok&=!liveEdit->isChecked();
                    apply->click();live_ok&=signalMatches(std::pow(10.f,-3.f/20));
                    liveEdit->setChecked(true);live_ok&=liveEdit->isChecked();
                    // External graph edit wins; stale live request must not
                    // write over a change made in native OBS properties.
                    auto external=editor.draft();auto nodes=external.value("nodes").toArray();
                    auto node=nodes[1].toObject();node["params"]=QJsonObject{{"gain_db",-9}};nodes[1]=node;external["nodes"]=nodes;
                    auto* settings=obs_source_get_settings(filter);
                    auto bytes=QJsonDocument(external).toJson(QJsonDocument::Compact);
                    obs_data_set_string(settings,"graph_json",bytes.constData());obs_source_update(filter,settings);obs_data_release(settings);
                    edit&=select(find("node",1));gain=editor.findChild<QDoubleSpinBox*>("param_gain_db");
                    if(gain)gain->setValue(-18);else live_ok=false;
                    widget_events.qWait(180);
                    live_ok&=!liveEdit->isChecked()&&QJsonDocument::fromJson(live()).object()==external&&signalMatches(std::pow(10.f,-9.f/20));
                    editor.setDraft(external);liveEdit->setChecked(true);live_ok&=liveEdit->isChecked();
                    edit&=select(find("node",1));gain=editor.findChild<QDoubleSpinBox*>("param_gain_db");
                    if(gain)gain->setValue(-24);else live_ok=false;
                    undo->click();widget_events.qWait(180);
                    live_ok&=!liveEdit->isChecked()&&QJsonDocument::fromJson(live()).object()==external;
                    // Keep the user's live intent through a structural draft,
                    // but never send numeric patches until explicit Apply.
                    liveEdit->setChecked(true);
                    tabs->setCurrentIndex(0);search->setText("gain weighted");library->setCurrentRow(0);
                    auto* add=editor.findChild<QPushButton*>("addNode");
                    bool resume=add&&liveEdit->isChecked();
                    if(add){
                        add->click();
                        resume&=liveEdit->isChecked()&&liveEdit->text().contains("paused",Qt::CaseInsensitive);
                        gain=editor.findChild<QDoubleSpinBox*>("param_gain_db");
                        if(gain)gain->setValue(-6);else resume=false;
                        widget_events.qWait(180);
                        resume&=QJsonDocument::fromJson(live()).object()==external&&signalMatches(std::pow(10.f,-9.f/20));
                        apply->click();
                        resume&=liveEdit->isChecked()&&!liveEdit->text().contains("paused",Qt::CaseInsensitive)&&signalMatches(std::pow(10.f,-15.f/20));
                        gain=editor.findChild<QDoubleSpinBox*>("param_gain_db");
                        if(gain)gain->setValue(-3);else resume=false;
                        widget_events.qWait(180);
                        resume&=signalMatches(std::pow(10.f,-12.f/20));
                        // Opting out while paused must not re-arm on Apply.
                        add->click();
                        resume&=liveEdit->isChecked()&&liveEdit->text().contains("paused",Qt::CaseInsensitive);
                        liveEdit->setChecked(false);apply->click();
                        resume&=!liveEdit->isChecked()&&signalMatches(std::pow(10.f,-12.f/20));
                        // A failed structural Apply must not arm a rejected draft.
                        const auto accepted=editor.draft();
                        liveEdit->setChecked(true);resume&=liveEdit->isChecked();
                        auto* outputPicker=editor.findChild<QComboBox*>("outputNode");
                        if(outputPicker){
                            outputPicker->setCurrentIndex(outputPicker->findData(0));
                            resume&=liveEdit->isChecked()&&liveEdit->text().contains("paused",Qt::CaseInsensitive);
                            apply->click();
                            resume&=!liveEdit->isChecked()&&QJsonDocument::fromJson(live()).object()==accepted;
                        }else resume=false;
                        editor.setDraft(accepted);liveEdit->setChecked(true);
                        add->click();
                        resume&=liveEdit->isChecked()&&liveEdit->text().contains("paused",Qt::CaseInsensitive);
                        auto* targetPicker=editor.findChild<QComboBox*>("target");
                        if(targetPicker){
                            const auto index=targetPicker->currentIndex();
                            targetPicker->setCurrentIndex(-1);
                            targetPicker->setCurrentIndex(index);
                            resume&=!liveEdit->isChecked()&&QJsonDocument::fromJson(live()).object()==accepted;
                        }else resume=false;
                    }
                    std::printf("BUILDER_LIVE_RESUME_PASS=%d\n",resume);live_ok&=resume;
                }else live_ok=false;
            }
            std::printf("BUILDER_LIVE_PARAMETER_PASS=%d\n",live_ok);edit&=live_ok;

            std::printf("BUILDER_LAYOUT=%d SPLICE=%d\n",ranks,splice);
        }
        std::printf("BUILDER_GRAPH_EDIT_PASS=%d\n",edit);ok&=edit;
    }

    {
        QTemporaryDir attachStorage;
        auto* parent=obs_source_create("builder_test_audio","Attach test audio",nullptr,nullptr);
        hyperdsp::EffectBuilder editor(nullptr,attachStorage.path(),QString::fromUtf8(argv[2])+"/examples/graphs");
        editor.show();
        auto* attach=editor.findChild<QPushButton*>("attachGraph");
        auto* target=editor.findChild<QComboBox*>("target");
        auto* apply=editor.findChild<QPushButton*>("applyGraph");
        const QJsonObject authored{{"schema",1},{"nodes",QJsonArray{QJsonObject{
            {"effect","gain"},{"inputs",QJsonArray{QJsonObject{{"source",-1},{"weight",1}}}},
            {"params",QJsonObject{{"gain_db",-6}}}}}},{"output",0}};
        editor.setDraft(authored);
        auto* appliedStatus=editor.findChild<QLabel*>("appliedGraphStatus");
        bool attached=parent&&attach&&attach->menu()&&target&&apply&&appliedStatus;
        if(attached){
            auto* menu=attach->menu();
            QMetaObject::invokeMethod(menu,"aboutToShow",Qt::DirectConnection);
            QAction* choice=nullptr;
            for(auto* action:menu->actions())
                if(action->text()=="Attach test audio")choice=action;
            attached=choice!=nullptr;
            if(choice)choice->trigger();
            auto* added=obs_source_get_filter_by_name(parent,"HyperDSP Graph");
            attached&=added&&editor.draft()==authored&&target->currentData().toStringList().size()==2;
            if(added){
                auto* settings=obs_source_get_settings(added);
                auto initial=QJsonDocument::fromJson(obs_data_get_string(settings,"graph_json")).object();
                obs_data_release(settings);
                attached&=initial.value("nodes").toArray().isEmpty()&&initial.value("output").toInt()==-1;
                attached&=target->currentData().toStringList().last()==QString::fromUtf8(obs_source_get_uuid(added));
                // Attaching does not apply the draft; the usual Apply path is explicit.
                apply->click();
                settings=obs_source_get_settings(added);
                const auto applied=QJsonDocument::fromJson(obs_data_get_string(settings,"graph_json")).object();
                obs_data_release(settings);
                attached&=applied==authored;
                attached&=appliedStatus->text().contains("Draft matches accepted graph");
                settings=obs_source_get_settings(added);
                obs_data_set_int(settings,"graph_latency_samples",512);
                obs_source_update(added,settings);
                obs_data_release(settings);
                widget_events.qWait(1100);
                attached&=appliedStatus->text().contains("10.7 ms")&&appliedStatus->text().contains("512 samples");
                auto invalid=authored;invalid["output"]=9;
                editor.setDraft(invalid);apply->click();
                attached&=appliedStatus->text().contains("Draft rejected")&&appliedStatus->text().contains("512 samples");
                settings=obs_source_get_settings(added);
                attached&=QJsonDocument::fromJson(obs_data_get_string(settings,"graph_json")).object()==authored;
                obs_data_release(settings);
                editor.setDraft(authored);
                attached&=appliedStatus->text().contains("Draft matches accepted graph")&&!appliedStatus->text().contains("Draft rejected");
                obs_source_set_enabled(added,false);widget_events.qWait(1100);
                attached&=appliedStatus->text().contains("Disabled");
                obs_source_set_enabled(added,true);
                // A second deliberate attachment has its own identity and
                // does not replace the already applied filter.
                QMetaObject::invokeMethod(menu,"aboutToShow",Qt::DirectConnection);
                QAction* secondChoice=nullptr;
                for(auto* action:menu->actions())
                    if(action->text()=="Attach test audio")secondChoice=action;
                if(secondChoice)secondChoice->trigger();
                auto* second=obs_source_get_filter_by_name(parent,"HyperDSP Graph 2");
                attached&=second&&editor.draft()==authored;
                if(second){
                    attached&=target->currentData().toStringList().last()==QString::fromUtf8(obs_source_get_uuid(second));
                    obs_source_filter_remove(parent,second);obs_source_release(second);
                }
                settings=obs_source_get_settings(added);
                attached&=QJsonDocument::fromJson(obs_data_get_string(settings,"graph_json")).object()==authored;
                obs_data_release(settings);
                obs_source_filter_remove(parent,added);obs_source_release(added);
                widget_events.qWait(1200);
                attached&=target->currentIndex()==-1;
                widget_events.qWait(1200);
                attached&=target->currentIndex()==-1;
            }
        }
        std::printf("BUILDER_ATTACH_PASS=%d\n",attached);ok&=attached;
        if(parent)obs_source_release(parent);
    }
    {
        bool engines_ok=true;
        hyperdsp::EffectBuilder catalogBuilder;
        auto* search=catalogBuilder.findChild<QLineEdit*>("search");
        auto* lib=catalogBuilder.findChild<QListWidget*>("library");
        auto* add=catalogBuilder.findChild<QPushButton*>("addNode");
        auto hasEntry=[&](const QString& q,const QString& expectedId){
            if(!search||!lib)return false;
            search->setText(q);
            for(int i=0;i<lib->count();++i)
                if(lib->item(i)->data(Qt::UserRole).toString()==expectedId&&lib->item(i)->flags()&Qt::ItemIsEnabled)return true;
            return false;
        };
        engines_ok&=hasEntry("vocoder","native:hyperdsp_vocoder_filter:1");
        if(engines_ok&&add){
            search->setText("vocoder");
            for(int i=0;i<lib->count();++i)if(lib->item(i)->data(Qt::UserRole).toString()=="native:hyperdsp_vocoder_filter:1"){lib->setCurrentRow(i);break;}
            add->click();
            engines_ok&=catalogBuilder.findChild<QDoubleSpinBox*>("param_bands")&&
                        catalogBuilder.findChild<QComboBox*>("param_carrier")&&
                        catalogBuilder.findChild<QComboBox*>("param_pitch_mode")&&
                        catalogBuilder.findChild<QDoubleSpinBox*>("param_wet");
            auto nodes=catalogBuilder.draft().value("nodes").toArray();
            engines_ok&=!nodes.isEmpty()&&nodes.last().toObject().value("effect").toString()=="native:hyperdsp_vocoder_filter:1";
        }
#ifdef HYPERDSP_RETRO_SPACE_GRAPH
        engines_ok&=hasEntry("retro space","native:hyperdsp_retro_space_filter:1");
#endif
#ifdef HYPERDSP_CONVOLUTION_GRAPH
        engines_ok&=hasEntry("convolution","native:hyperdsp_convolution_filter:1");
#endif
#ifdef HYPERDSP_FAUST_GRAPH
        engines_ok&=hasEntry("faust","faust:");
#endif
#ifdef HYPERDSP_CSOUND_GRAPH
        engines_ok&=hasEntry("csound","csound:");
#endif
        bool staleHint=false;
        for(auto* label:catalogBuilder.findChildren<QLabel*>())
            if(label->text().contains("Enable bypassed racks before editing connections"))staleHint=true;
        engines_ok&=!staleHint;
        std::printf("BUILDER_GRAPH_ENGINES_PASS=%d\n",engines_ok);ok&=engines_ok;
    }
    obs_source_filter_remove(source,filter);obs_source_release(filter);obs_source_release(source);obs_shutdown();
    std::printf("BUILDER_WIDGET_PASS=%d\n",ok);return ok?0:1;
}
