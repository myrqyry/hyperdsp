#pragma once
#include "clap-catalog.hpp"
#include "clap_preset_storage.hpp"
#include "clap_editor_job.hpp"
#include "ui_future.hpp"
#include <QComboBox>
#include <QTimer>
#include <future>
#include <chrono>
#include "framework/dsp/clap_instrument.hpp"
#include "../../third_party/clap/include/clap/ext/params.h"
#include <QDialog>
#include <QBoxLayout>
#include <QFormLayout>
#include <QLabel>
#include <QDoubleSpinBox>
#include <QPushButton>
#include <QScrollArea>
#include <QLineEdit>
#include <QSignalBlocker>
#include <functional>

namespace hyperdsp::ui {
class SongClapPatchDialog final:public QDialog{
    ClapPatch patch_;
    ClapState state_;
    std::shared_future<ClapState> capture_;
    QTimer captureTimer_;
    QPushButton* captureButton_;
    struct Row{
        ClapParameterHint hint;
        QWidget* widget;
        QLabel* label;
        QDoubleSpinBox* value;
        QPushButton* reset;
    };
    std::vector<Row> rows_;
    QLabel* status_;
    QPushButton* apply_;
    QPushButton *savePreset_,*loadPreset_;
    QComboBox* presets_;
    QLineEdit* presetName_;
    std::string identity_;
    ClapPresetStorage storage_{ClapPresetStorage::defaultRoot()};
    std::function<bool(const ClapPatch&,const ClapState&)> accepted_;
    bool validValue(const ClapParameterHint& p,double v)const{
        return std::isfinite(v)&&v>=p.min&&v<=p.max&&
            (!(p.flags&CLAP_PARAM_IS_STEPPED)||std::trunc(v)==v);
    }
    void refresh(){
        size_t stale=0;
        for(auto [id,value]:patch_){
            auto it=std::find_if(rows_.begin(),rows_.end(),[&](const auto& r){return r.hint.id==id;});
            if(it==rows_.end()||!validValue(it->hint,value))++stale;
        }
        for(auto& r:rows_){
            r.value->setEnabled(!state_);
            r.reset->setEnabled(!state_&&patch_.contains(r.hint.id));
        }
        status_->setText(state_?QString("Native snapshot · %1 bytes. Reset defaults or load a numeric preset to edit parameters.").arg(state_->size()):stale?QString("%1 unavailable or invalid overrides. Reset defaults to remove them.").arg(stale):
            QString("%1 parameter overrides · changes are saved with the song.").arg(patch_.size()));
        apply_->setEnabled(!stale);
#ifdef __linux__
        captureButton_->setEnabled(!state_&&!stale);
#else
        captureButton_->setEnabled(false);
#endif
        savePreset_->setEnabled(!stale&&!presetName_->text().trimmed().isEmpty());
        loadPreset_->setEnabled(presets_->currentIndex()>=0);
    }
    void refreshPresets(const QString& selected={}){
        QSignalBlocker block(presets_);presets_->clear();
        for(const auto& p:storage_.list(identity_))presets_->addItem(p.name+(p.state?" · native state":""),p.id);
        if(!selected.isEmpty())presets_->setCurrentIndex(presets_->findData(selected));
        refresh();
    }
    void showPatch(){
        for(auto& r:rows_){
            QSignalBlocker b(r.value);auto it=patch_.find(r.hint.id);
            r.value->setValue(it==patch_.end()?r.hint.initial:it->second);
        }
        refresh();
    }
public:
    SongClapPatchDialog(const ClapCatalogEntry& plugin,const ClapPatch& initial,const ClapState& state,QWidget* parent,
        std::function<bool(const ClapPatch&,const ClapState&)> accepted):QDialog(parent),patch_(initial),state_(state),identity_(plugin.effect_id()),accepted_(std::move(accepted)){
        setObjectName("songClapPatchEditor");
        setAttribute(Qt::WA_DeleteOnClose);
        setWindowTitle(QString::fromStdString(plugin.name)+" · Instrument patch");
        resize(480,540);
        auto* main=new QVBoxLayout(this);
        auto* help=new QLabel(QString::fromStdString(plugin.name)+"\nEdit plain parameter values. Apply changes the draft only; Save or Play commits it. A changed patch rebuilds the instrument.");
        help->setWordWrap(true);main->addWidget(help);
        auto* presetRow=new QHBoxLayout;
        presets_=new QComboBox;presets_->setObjectName("clapPresetList");
        loadPreset_=new QPushButton("Load preset");loadPreset_->setObjectName("clapPresetLoad");
        presetRow->addWidget(presets_,1);presetRow->addWidget(loadPreset_);main->addLayout(presetRow);
        auto* saveRow=new QHBoxLayout;
        presetName_=new QLineEdit;presetName_->setObjectName("clapPresetName");presetName_->setPlaceholderText("New preset name");
        savePreset_=new QPushButton("Save preset");savePreset_->setObjectName("clapPresetSave");
        saveRow->addWidget(presetName_,1);saveRow->addWidget(savePreset_);main->addLayout(saveRow);
        auto* search=new QLineEdit;search->setPlaceholderText("Filter parameters");main->addWidget(search);
        auto* scroll=new QScrollArea;scroll->setWidgetResizable(true);
        auto* body=new QWidget;auto* layout=new QVBoxLayout(body);
        for(const auto& p:plugin.parameters){
            if(p.flags&(CLAP_PARAM_IS_HIDDEN|CLAP_PARAM_IS_READONLY))continue;
            auto* widget=new QWidget;auto* line=new QHBoxLayout(widget);line->setContentsMargins(0,2,0,2);
            auto* name=new QLabel(QString::fromStdString(p.name));name->setWordWrap(true);line->addWidget(name,1);
            auto* value=new QDoubleSpinBox;value->setObjectName(QString("clapPatchParam%1").arg(p.id));
            value->setDecimals((p.flags&CLAP_PARAM_IS_STEPPED)?0:10);
            value->setRange(p.min,p.max);
            double step=(p.flags&CLAP_PARAM_IS_STEPPED)?1:std::max(1e-10,p.max/1000-p.min/1000);
            value->setSingleStep(step);
            value->setKeyboardTracking(false);
            auto it=patch_.find(p.id);value->setValue(it==patch_.end()?p.initial:it->second);
            value->setToolTip(QString("Parameter %1 · default %2").arg(p.id).arg(p.initial,0,'g',12));
            line->addWidget(value);
            auto* reset=new QPushButton("Reset");reset->setAutoDefault(false);line->addWidget(reset);
            layout->addWidget(widget);rows_.push_back({p,widget,name,value,reset});
            connect(value,&QDoubleSpinBox::valueChanged,this,[this,p](double v){
                if(v==p.initial)patch_.erase(p.id);else patch_[p.id]=v;
                refresh();
            });
            connect(reset,&QPushButton::clicked,this,[this,p,value]{
                patch_.erase(p.id);QSignalBlocker block(value);value->setValue(p.initial);refresh();
            });
        }
        if(rows_.empty())layout->addWidget(new QLabel("No editable parameters were found. Rescan if this catalog is older."));
        layout->addStretch();scroll->setWidget(body);main->addWidget(scroll,1);
        status_=new QLabel;status_->setObjectName("clapPatchStatus");status_->setWordWrap(true);main->addWidget(status_);
        captureButton_=new QPushButton("Capture native snapshot");captureButton_->setObjectName("clapStateCapture");
        captureButton_->setToolTip("Instantiate a separate draft synth, apply its numeric patch, and save plugin-defined state (64 KiB maximum). Does not capture the live source.");
        captureButton_->setAutoDefault(false);main->addWidget(captureButton_);
        auto* native=new QPushButton("Open native plugin editor");native->setObjectName("clapNativeInstrumentEditor");native->setAutoDefault(false);
        native->setToolTip("Edit an isolated draft instance in its own window; capture returns native state, not live audio.");
        main->addWidget(native);
#ifndef __linux__
        native->setEnabled(false);
#endif
        connect(native,&QPushButton::clicked,this,[this]{
            if(findChild<QObject*>("clapNativeEditorJob"))return;
            QJsonObject params;for(auto [id,value]:patch_)params["param_"+QString::number(id)]=value;
            auto beforePatch=patch_;auto beforeState=state_;
            auto* job=new ClapEditorJob(this,clap_state_limit,[this,beforePatch,beforeState](ClapState captured,QString error){
                setEnabled(true);
                if(!captured){status_->setText(error);return;}
                if(patch_!=beforePatch||state_!=beforeState){status_->setText("Draft changed; native edit discarded.");return;}
                state_=std::move(captured);patch_.clear();showPatch();
                status_->setText(status_->text()+" Captured from native editor; Apply to draft.");
            });
            QString error;
            if(!job->start(identity_,params,state_,true,error)){delete job;status_->setText(error);return;}
            setEnabled(false);status_->setText("Native editor open in a separate process.");
        });
        auto* buttons=new QHBoxLayout;auto* resetAll=new QPushButton("Reset defaults");resetAll->setObjectName("clapPatchReset");
        auto* cancel=new QPushButton("Cancel");apply_=new QPushButton("Apply to draft");apply_->setObjectName("clapPatchApply");
        for(auto* b:{resetAll,cancel,apply_}){b->setAutoDefault(false);buttons->addWidget(b);}
        main->addLayout(buttons);
        connect(search,&QLineEdit::textChanged,this,[this](const QString& term){for(auto& r:rows_)r.widget->setVisible(r.label->text().contains(term,Qt::CaseInsensitive));});
        connect(resetAll,&QPushButton::clicked,this,[this]{patch_.clear();state_.reset();for(auto& r:rows_){QSignalBlocker b(r.value);r.value->setValue(r.hint.initial);}refresh();});
        connect(cancel,&QPushButton::clicked,this,&QDialog::reject);
        connect(apply_,&QPushButton::clicked,this,[this]{if(accepted_(patch_,state_))accept();else status_->setText("Track changed elsewhere. Cancel and reopen the patch editor.");});
        connect(presetName_,&QLineEdit::textChanged,this,[this]{refresh();});
        connect(presets_,&QComboBox::currentIndexChanged,this,[this]{refresh();});
        connect(savePreset_,&QPushButton::clicked,this,[this]{
            QString error;auto id=storage_.save(presetName_->text(),identity_,patch_,error,state_);
            if(id.isEmpty()){status_->setText(error);return;}
            refreshPresets(id);status_->setText("Saved reusable preset; source draft unchanged.");
        });
        connect(loadPreset_,&QPushButton::clicked,this,[this]{
            ClapPreset p;QString error;
            if(!storage_.read(presets_->currentData().toString(),p,error)||p.identity!=identity_){
                status_->setText("Preset unavailable or belongs to another instrument.");return;
            }
            patch_=std::move(p.patch);state_=std::move(p.state);showPatch();
        });
        connect(captureButton_,&QPushButton::clicked,this,[this]{
#ifdef __linux__
            if(!ui::ui_futures_accepting()||capture_.valid()||state_)return;
            obs_audio_info info{};
            unsigned rate=obs_get_audio_info(&info)?info.samples_per_sec:48000;
            try{
                capture_=std::async(std::launch::async,[id=identity_,patch=patch_,rate]{
                    auto allowed=clap_instrument_allowlist();
                    if(std::find(allowed.begin(),allowed.end(),id)==allowed.end())throw std::runtime_error("Instrument is no longer in the scanned catalog");
                    ClapInstrument instrument(id,rate,1,patch);
                    return instrument.snapshot();
                });
                retain_ui_future(capture_);
            }catch(const std::exception& e){status_->setText(QString::fromUtf8(e.what()));return;}
            status_->setText("Capturing a separate instrument instance…");setEnabled(false);captureTimer_.start(40);
#endif
        });
        connect(&captureTimer_,&QTimer::timeout,this,[this]{
            if(!capture_.valid()||capture_.wait_for(std::chrono::seconds(0))!=std::future_status::ready)return;
            captureTimer_.stop();setEnabled(true);
            try{
                auto captured=capture_.get();
                if(captured){state_=std::move(captured);patch_.clear();showPatch();}
                else{refresh();status_->setText("Native snapshot unavailable, failed or exceeds 64 KiB; numeric patch retained.");}
            }catch(const std::exception& e){refresh();status_->setText(QString::fromUtf8(e.what()));}
            capture_ = {};
        });
        refreshPresets();
    }
    ~SongClapPatchDialog()override{captureTimer_.stop();capture_ = {};}
};
}
