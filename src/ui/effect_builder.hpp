#pragma once
#include <QWidget>
#include <QJsonObject>
#include <QJsonArray>
#include <QPointer>
#include <vector>
#include <map>
#include <QPointF>
#include "builder_storage.hpp"
#include <QTimer>
#include <QStringList>
struct obs_source;
class QCheckBox;class QPainterPath;class QVBoxLayout;class QDoubleSpinBox;class QPushButton;class QComboBox;class QLineEdit;class QListWidget;class QGraphicsView;class QGraphicsScene;class QLabel;class QFormLayout;class QTableWidget;class QScrollArea;
namespace hyperdsp {
class EffectBuilder final:public QWidget {
public:
    explicit EffectBuilder(QWidget* parent=nullptr,QString storagePath={},QString bundledPath={});
    ~EffectBuilder() override;
    QJsonObject draft()const{return draft_;}
    void setDraft(const QJsonObject&);
    void refreshTheme();
    bool selectFilter(obs_source* source);
protected:
    void changeEvent(QEvent*) override;
private:
    QJsonObject draft_;
    BuilderStorage storage_;
    QString bundledPath_;
    QTimer autosave_;
    QByteArray lastSaved_;
    bool recoveryWritable_=true,requireExplicitTarget_=false;
    QListWidget* presets_=nullptr;
    QLineEdit* presetName_=nullptr;
    QPushButton* previousDraft_=nullptr;
    QLabel* recoveryStatus_=nullptr;
    BuilderDocument document()const;
    std::vector<BuilderDocument> undoHistory_,redoHistory_;
    QPushButton *undoDraft_=nullptr,*redoDraft_=nullptr;
    QCheckBox* liveEdit_=nullptr;
    QTimer liveEditTimer_;
    QByteArray liveExpected_;
    bool resumeLiveAfterApply_=false;
    void refreshLiveMode();
    void disarmLiveEdit();
    void armLiveEdit(bool checked);
    void publishLiveEdit();
    bool sendLiveEdit(const QByteArray& next,QString& status);
    void rememberDraft(bool liveParameter=false);
    void refreshHistory();
    void stepHistory(bool redo);
    void insertNode();
    void autoLayout();
    void restoreDocument(const BuilderDocument&);
    bool saveRecovery();
    bool replaceDocument(const BuilderDocument&);
    QWidget* makePresetPanel();
    void refreshPresets();
    void recoverAtStartup();
    QJsonArray inventory_;
    QJsonArray inventory()const;
    int selected_=-1;
    std::map<int,QPointF> positions_;
    std::vector<RackGroup> groups_;
    QListWidget* rackGroups_=nullptr;
    QWidget* makeRackPanel();
    void refreshRackGroups();
    void toggleRackGroup(int index);
    bool topologyEditable();
    int visibleAnchor(int node)const;
    QComboBox *target_,*output_;
    QLineEdit* search_;
    QListWidget* library_;
    QGraphicsView* graph_;
    QGraphicsScene* scene_;
    QFormLayout* parameters_;
    QTableWidget* edges_;
    QComboBox *macros_=nullptr,*macroTarget_=nullptr;
    QLineEdit* macroName_=nullptr;
    QDoubleSpinBox* macroDefault_=nullptr;
    QTableWidget* macroBindings_=nullptr;
    QPushButton *addMacro_=nullptr,*removeMacro_=nullptr,*addBinding_=nullptr,*removeBinding_=nullptr;
    void refreshMacros();
    void inspectMacro();
    void changeMacro(const QString&,const QJsonValue&);
    void addMacro();
    void removeMacro();
    void addBinding();
    void removeBinding();
    QJsonObject bindingMetadata(int node,const QString& key)const;
    QComboBox *routeList_=nullptr,*routeSource_=nullptr,*routeTarget_=nullptr,*routeChannel_=nullptr,*routeShape_=nullptr;
    QLineEdit* routeCategory_=nullptr,*routeFormula_=nullptr;
    QWidget* routeWaveform_=nullptr;
    QDoubleSpinBox *routeAmount_=nullptr,*routeRate_=nullptr,*routeAttack_=nullptr,*routeRelease_=nullptr,*routeSensitivity_=nullptr,*routeDuckingDepth_=nullptr;
    QPushButton *addRoute_=nullptr,*removeRoute_=nullptr,*refreshChannels_=nullptr,*addSidechainRoute_=nullptr,*addDucking_=nullptr;
    QLabel *routeFlow_=nullptr,*routeDirection_=nullptr;
    QVBoxLayout* routeForm_=nullptr;
    std::map<QWidget*,QWidget*> routeRows_;
    QWidget* makeRoutePanel();
    void refreshRoutes();
    void inspectRoute();
    void updateRouteWaveform();
    void refreshRouteChannels();
    void changeRoute(const QString&,const QJsonValue&);
    QString routeLabel(const QJsonObject&)const;
    void updateRouteFlow();
    void addRoute(int source=1);
    bool canAddDucking()const;
    void addDucking();
    int duckingControl(const QJsonObject&)const;
    void changeDuckingDepth(double);
    void removeRoute();
    QLabel* appliedStatus_=nullptr;
    QByteArray rejectedDraft_;
    QStringList rejectedTarget_;
    void refreshAppliedStatus();
    QLabel* status_=nullptr;
    bool statusError_=false,themeRefreshPending_=false;
    void scheduleThemeRefresh();
    QTimer targetRefresh_;
    uint64_t catalogRevision_=0;
    void refreshTargets();
    void attachGraph(const QString& parentId);
    void refreshLibrary();
    void redraw();
    void redrawWires();
    QPainterPath wirePath(int from,int to)const;
    void updateWireGeometry();
    int cardHeight_=52,portSize_=10;
    QPushButton* fitButton_=nullptr;
    void fitCanvas();
    void connectPorts(int from,int to);
    void disconnectCable(int to,int row);
    bool acceptsEdge(int from,int to,int ignoreRow=-1)const;
    void updateNodePosition(int id,QPointF pos);
    void inspect();
    void addNode();
    void addEdge();
    void removeEdge();
    void removeNode();
    void apply(bool validateOnly);
    void loadTarget();
    void replaceNode(const QJsonObject&,bool liveParameter=false);
    QJsonObject metadata(const QString&)const;
    void message(const QString&,bool error=false);
};
bool show_effect_builder(obs_source* source);
void register_effect_builder();
void unregister_effect_builder();
}
