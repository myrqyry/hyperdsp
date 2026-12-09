#pragma once
#include "clap-catalog.hpp"
#include "clap_preset_storage.hpp"
#include <QComboBox>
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
    std::function<bool(const ClapPatch&)> accepted_;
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
        for(auto& r:rows_)r.reset->setEnabled(patch_.contains(r.hint.id));
        status_->setText(stale?QString("%1 unavailable or invalid overrides. Reset defaults to remove them.").arg(stale):
            QString("%1 parameter overrides · changes are saved with the song.").arg(patch_.size()));
        apply_->setEnabled(!stale);
        savePreset_->setEnabled(!stale&&!presetName_->text().trimmed().isEmpty());
        loadPreset_->setEnabled(presets_->currentIndex()>=0);
    }
    void refreshPresets(const QString& selected={}){
        QSignalBlocker block(presets_);presets_->clear();
        for(const auto& p:storage_.list(identity_))presets_->addItem(p.name,p.id);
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
    SongClapPatchDialog(const ClapCatalogEntry& plugin,const ClapPatch& initial,QWidget* parent,
        std::function<bool(const ClapPatch&)> accepted):QDialog(parent),patch_(initial),identity_(plugin.effect_id()),accepted_(std::move(accepted)){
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
        status_=new QLabel;status_->setWordWrap(true);main->addWidget(status_);
        auto* buttons=new QHBoxLayout;auto* resetAll=new QPushButton("Reset defaults");resetAll->setObjectName("clapPatchReset");
        auto* cancel=new QPushButton("Cancel");apply_=new QPushButton("Apply to draft");apply_->setObjectName("clapPatchApply");
        for(auto* b:{resetAll,cancel,apply_}){b->setAutoDefault(false);buttons->addWidget(b);}
        main->addLayout(buttons);
        connect(search,&QLineEdit::textChanged,this,[this](const QString& term){for(auto& r:rows_)r.widget->setVisible(r.label->text().contains(term,Qt::CaseInsensitive));});
        connect(resetAll,&QPushButton::clicked,this,[this]{patch_.clear();for(auto& r:rows_){QSignalBlocker b(r.value);r.value->setValue(r.hint.initial);}refresh();});
        connect(cancel,&QPushButton::clicked,this,&QDialog::reject);
        connect(apply_,&QPushButton::clicked,this,[this]{if(accepted_(patch_))accept();else status_->setText("Track changed elsewhere. Cancel and reopen the patch editor.");});
        connect(presetName_,&QLineEdit::textChanged,this,[this]{refresh();});
        connect(presets_,&QComboBox::currentIndexChanged,this,[this]{refresh();});
        connect(savePreset_,&QPushButton::clicked,this,[this]{
            QString error;auto id=storage_.save(presetName_->text(),identity_,patch_,error);
            if(id.isEmpty()){status_->setText(error);return;}
            refreshPresets(id);status_->setText("Saved reusable preset; source draft unchanged.");
        });
        connect(loadPreset_,&QPushButton::clicked,this,[this]{
            ClapPreset p;QString error;
            if(!storage_.read(presets_->currentData().toString(),p,error)||p.identity!=identity_){
                status_->setText("Preset unavailable or belongs to another instrument.");return;
            }
            patch_=std::move(p.patch);showPatch();
        });
        refreshPresets();
    }
};
}
