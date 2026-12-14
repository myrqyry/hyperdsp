#pragma once
#include "controls/curve_canvas.hpp"
#include "controls/signal_diagram.hpp"
#include "controls/sample_canvas.hpp"
#include "framework/dsp/chip_patch_import.hpp"
#include "chip_patch_library_dialog.hpp"
#include <QPointer>
#include <obs-module.h>
#include <QGroupBox>
#include <QComboBox>
#include <QSpinBox>
#include <QLabel>
#include <QPushButton>
#include <QFormLayout>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QSignalBlocker>
#include <QFileDialog>
#include <QFile>
#include <QFileInfo>
#include <QLineEdit>
#include <array>
namespace hyperdsp {
class InstrumentVisuals final:public QGroupBox{
    struct Snapshot{
        int64_t engine=0,preset=0;
        std::array<int,53> raw{};
        std::string importedFrom;
        std::string customWave;
        bool operator==(const Snapshot&)const=default;
    };
    // Fixed model indices for the actual native settings.
    static constexpr ChipSetting field(unsigned i){
        constexpr ChipSetting first[]={CS::FmAlgorithm,CS::SidAttack,CS::SidDecay,CS::SidSustain,CS::SidRelease,CS::SidWave,CS::SidPulse,CS::FmFeedback};
        return i<8?first[i]:i==32?CS::Wave:i>=33?ChipSetting(unsigned(CS::Op1Detune)+i-33):ChipSetting(unsigned(CS::Op1Multiple)+i-8);
    }
    static const char* key(unsigned i){return chip_setting_specs[unsigned(field(i))].key;}

    Snapshot base_,draft_;
    bool loaded_=false,dirty_=false;
    obs_weak_source_t* weak_;
    QWidget *fm_,*sid_,*memory_;
    ui::SampleCanvas* samples_;
    QSpinBox *sampleIndex_,*sampleValue_;
    QLabel* memoryInfo_;
    QComboBox *algorithm_,*wave_,*operator_;
    QSpinBox* feedback_;
    std::array<QSpinBox*,6> operatorFields_{};
    ui::CurveCanvas* operatorCurve_;
    QLabel* operatorInfo_;
    QWidget* importPanel_;
    QLineEdit *importPath_,*importFilter_;
    QComboBox* importChoices_;
    QPushButton* importStage_;
    QLabel *importStatus_,*importOrigin_;
    std::vector<ImportedChipPatch> imported_;
    QString importFile_;
    int64_t importEngine_=0;
    void filterImports(){
        QSignalBlocker block(importChoices_);importChoices_->clear();
        for(unsigned i=0;i<imported_.size();++i){
            auto label=QString::fromStdString(imported_[i].name);
            if(!label.contains(importFilter_->text(),Qt::CaseInsensitive))continue;
            if(imported_[i].approximate)label+=" [partial]";
            importChoices_->addItem(label,int(i));
        }
        importStage_->setEnabled(importChoices_->count()>0&&importEngine_==draft_.engine);
    }
    void loadImports(){
        imported_.clear();importEngine_=0;importFile_.clear();filterImports();
        if(!valid(draft_)||!chip_import_supported(kind(draft_)))return;
        QFile file(importPath_->text());QFileInfo info(file);
        const auto format=info.suffix().toLower().toStdString();
        const auto limit=chip_vgm_format(format)?qint64(chip_vgm_limit):qint64(2*1024*1024);
        if(!file.open(QIODevice::ReadOnly)||file.size()>limit){importStatus_->setText("Cannot read patch file or file exceeds format limit.");return;}
        const auto bytes=file.read(limit+1);
        std::string error;
        imported_=import_chip_patches(kind(draft_),format,info.completeBaseName().toStdString(),
            std::string_view(bytes.constData(),size_t(bytes.size())),error);
        if(imported_.empty()){importStatus_->setText(QString::fromStdString(error));return;}
        importEngine_=draft_.engine;importFile_=info.fileName();filterImports();
        importStatus_->setText(QString("%1 patches · choose one and stage it. No live changes yet.").arg(imported_.size()));
    }
    QPointer<ui::ChipPatchLibraryDialog> libraryDialog_;
    void stagePatch(const ImportedChipPatch& patch,const QString& origin){
        for(unsigned j=0;j<draft_.raw.size();++j){
            auto f=field(j);
            if(f==CS::FmAlgorithm||f==CS::FmFeedback||unsigned(f)>=unsigned(CS::Op1Multiple))
                if(chip_setting_max(kind(draft_),f)>=0)draft_.raw[j]=patch.settings.values[unsigned(f)];
        }
        draft_.importedFrom=origin.toStdString();
        sync();
        importStatus_->setText(patch.approximate?
            "Staged with omissions: LFO/AM, noise, slot mask or chip-specific fields. Apply to audition; edits remain available.":
            "Staged native register values. Apply to audition; edits remain available.");
    }
    void stageImport(){
        if(importEngine_!=draft_.engine||importChoices_->currentIndex()<0)return;
        const auto i=importChoices_->currentData().toInt();
        if(i<0||size_t(i)>=imported_.size())return;
        const auto& patch=imported_[size_t(i)];
        stagePatch(patch,importFile_+" · "+QString::fromStdString(patch.name)+(patch.approximate?" [partial]":""));
    }
    void openLibrary(){
        if(!valid(draft_)||!chip_import_supported(kind(draft_)))return;
        if(libraryDialog_){libraryDialog_->show();libraryDialog_->raise();return;}
        const auto target=draft_.engine;
        libraryDialog_=new ui::ChipPatchLibraryDialog(kind(draft_),importPath_->text(),[this,target](const ImportedChipPatch& p,const QString& origin){
            if(draft_.engine!=target)return false;
            stagePatch(p,origin);return true;
        },this);
        libraryDialog_->show();
    }
    int logicalOperator_=0;
    unsigned slot()const{return unsigned(operator_->currentData().toInt());}
    unsigned opIndex(unsigned param)const{return 8+slot()*6+param;}
    unsigned logicalSlot(unsigned op)const{return chip_opl(kind(draft_))?op:std::array<unsigned,4>{0,2,1,3}[op];}

    QSpinBox* pulse_;
    ui::CurveCanvas* waveform_;
    QLabel* waveInfo_;
    ui::SignalDiagram* diagram_;
    ui::CurveCanvas* curve_;
    std::array<QSpinBox*,4> adsr_{};
    QLabel *info_,*state_;
    QPushButton *apply_,*reload_;
    static bool valid(const Snapshot& s){return s.engine>0&&s.engine<=chip_count;}
    static ChipKind kind(const Snapshot& s){return ChipKind(s.engine-1);}
    static bool fm(const Snapshot& s){return valid(s)&&chip_fm(kind(s));}
    static bool sid(const Snapshot& s){return valid(s)&&chip_sid(kind(s));}
    static bool memory(const Snapshot& s){return valid(s)&&chip_wave_max(kind(s))>=0;}
    static Snapshot read(obs_source_t* source){
        auto* settings=obs_source_get_settings(source);
        Snapshot s;s.engine=obs_data_get_int(settings,"engine");s.preset=obs_data_get_int(settings,"chip_preset");
        s.importedFrom=obs_data_get_string(settings,"chip_import_origin");
        for(unsigned i=0;i<s.raw.size();++i)s.raw[i]=int(std::clamp<int64_t>(obs_data_get_int(settings,key(i)),-1,chip_setting_specs[unsigned(field(i))].max));
        if(memory(s)){
            std::array<unsigned,32> data{};
            if(decode_chip_wave(kind(s),obs_data_get_string(settings,chip_wave_key(kind(s))),data))s.customWave=encode_chip_wave(data);
        }
        obs_data_release(settings);return s;
    }
    int effective(unsigned i)const{
        if(!valid(draft_))return 0;
        auto k=kind(draft_);auto bank=chip_presets(k);
        auto& preset=bank[std::clamp<int64_t>(draft_.preset,0,bank.size()-1)];
        unsigned fallback=0;
        if(i==0)fallback=chip_opl(k)?(preset.base==0?1:0):(preset.base==0?7:preset.base==3?4:0);
        if(i==3)fallback=15;
        if(i==4)fallback=2;
        if(i==5)fallback=std::array<unsigned,4>{2,4,1,8}[preset.base];
        if(i==6)fallback=2048;
        if(i==7)fallback=chip_opl(k)?(preset.base==3?6:2):(preset.base==3?5:0);
        if(i==32)fallback=preset.base;
        if(i>=8&&i<32){
            unsigned op=(i-8)/6,param=(i-8)%6,p=preset.base;
            if(chip_opl(k)){
                const unsigned defaults[]={op==0&&p==2?3u:1u,op==0?(p==0?63u:p==1?12u:p==2?18u:4u):6u,15u,p==2?5u:0u,p==2?8u:0u,8u};
                fallback=defaults[param];
            }else{
                unsigned tl=p==0?(op==3?8u:127u):op==3?8u:p==1?28+op*8:p==2?24+op*6:20+op*8;
                if(p==3&&op==1)tl=12;
                const unsigned defaults[]={p==2?(op==0?3u:op==1?2u:1u):p==3&&op==0?2u:1u,tl,31u,p==2?10u:0u,p==2?8u:0u,10u};
                fallback=defaults[param];
            }
        }

        ChipSettings overrides;overrides.set(field(i),draft_.raw[i]);
        return int(overrides.get(k,field(i),preset.registers.get(k,field(i),fallback)));
    }
    void renderDiagram(){
        const int a=effective(0);
        const bool two=chip_opl(kind(draft_));
        using N=ui::SignalDiagram::Node;using E=ui::SignalDiagram::Edge;
        QVector<N> nodes;QVector<E> edges;
        if(two){
            nodes={{{0,.5},"1"},{{.5,.5},"2"},{{1,.5},"Out"}};
            if(a==0)edges={{0,1},{1,2}};
            else{nodes[0].position={0,.2};nodes[1].position={0,.8};edges={{0,2},{1,2}};}
        }else{
            // Actual ymfm 4-op algorithms, logical signal order (not register slot order).
            static const QVector<E> routes[]={
                {{0,1},{1,2},{2,3},{3,4}},
                {{0,2},{1,2},{2,3},{3,4}},
                {{1,2},{0,3},{2,3},{3,4}},
                {{0,1},{1,3},{2,3},{3,4}},
                {{0,1},{2,3},{1,4},{3,4}},
                {{0,1},{0,2},{0,3},{1,4},{2,4},{3,4}},
                {{0,1},{1,4},{2,4},{3,4}},
                {{0,4},{1,4},{2,4},{3,4}}
            };
            static const std::array<QPointF,4> positions[]={
                {{{0,.5},{.25,.5},{.5,.5},{.75,.5}}},
                {{{0,.15},{0,.85},{.38,.5},{.75,.5}}},
                {{{0,.15},{0,.85},{.35,.85},{.73,.5}}},
                {{{0,.15},{.35,.15},{.35,.85},{.73,.5}}},
                {{{0,.15},{.55,.15},{0,.85},{.55,.85}}},
                {{{0,.5},{.55,0},{.55,.5},{.55,1}}},
                {{{0,0},{.55,0},{.55,.5},{.55,1}}},
                {{{.15,0},{.15,.33},{.15,.67},{.15,1}}}
            };
            for(int i=0;i<4;++i)nodes.push_back({positions[std::clamp(a,0,7)][i],QString::number(i+1)});
            nodes.push_back({{1,.5},"Out"});edges=routes[std::clamp(a,0,7)];
        }
        diagram_->setSelectableCount(two?2:4);
        diagram_->setGraph(std::move(nodes),std::move(edges));
        diagram_->setSelection(logicalOperator_);
        diagram_->setAccessibleName(QString("FM algorithm %1 routing, logical operator order").arg(a));
    }
    void renderOperator(){
        const int max=chip_setting_max(kind(draft_),field(opIndex(2)));
        auto duration=[](int rate,int limit){return .05+.20*(1.-double(rate)/limit);};
        double a=duration(effective(opIndex(2)),max),d=duration(effective(opIndex(3)),max),r=duration(effective(opIndex(5)),15);
        double sustain=1.-effective(opIndex(4))/15.;
        operatorCurve_->setPoints({{0,0},{a,1},{a+d,sustain},{a+d+.16,sustain},{a+d+.16+r,0}},{1,2,4});
        operatorInfo_->setText(QString("Slot %1 · Mult %2 · TL %3 · AR %4 · DR %5 · SL %6 · RR %7. Higher rate = faster; higher level = more attenuation. Shape is schematic, before velocity/volume.")
            .arg(slot()+1).arg(effective(opIndex(0))).arg(effective(opIndex(1))).arg(effective(opIndex(2))).arg(effective(opIndex(3))).arg(effective(opIndex(4))).arg(effective(opIndex(5))));
    }
    void syncOperator(){
        logicalOperator_=std::max(0,operator_->currentIndex());
        for(unsigned i=0;i<6;++i){
            QSignalBlocker b(operatorFields_[i]);unsigned idx=opIndex(i);
            operatorFields_[i]->setRange(-1,chip_setting_max(kind(draft_),field(idx)));
            operatorFields_[i]->setValue(draft_.raw[idx]);
        }
        renderDiagram();renderOperator();
    }
    void renderCurve(){
        const double a=.05+.20*effective(1)/15.,d=.05+.20*effective(2)/15.,s=effective(3)/15.,r=.05+.20*effective(4)/15.;
        curve_->setPoints({{0,0},{a,1},{a+d,s},{a+d+.16,s},{a+d+.16+r,0}},{1,2,4});
        info_->setText(QString("Effective registers: A %1 · D %2 · S %3 · R %4. Schematic shape, not a measured time axis.").arg(effective(1)).arg(effective(2)).arg(effective(3)).arg(effective(4)));
    }
    void renderWave(){
        const int wave=effective(5);const double duty=effective(6)/4096.;
        QVector<QPointF> points;
        QString hint="Idealized single cycle (not captured chip output).";
        switch(wave){
        case 0:points={{0,.5},{1,.5}};break;
        case 1:points={{0,0},{.5,1},{1,0}};break;
        case 2:points={{0,0},{1,1}};break;
        case 4:points={{0,0},{duty,0},{duty,1},{1,1}};break;
        default:hint="Noise / combined SID waveforms are hardware-dependent; no idealized trace.";break;
        }
        waveform_->setPoints(points);
        pulse_->setEnabled(bool(wave&4));
        waveInfo_->setText(hint);
    }
    std::array<unsigned,32> waveData()const{
        std::array<unsigned,32> data{};
        if(decode_chip_wave(kind(draft_),draft_.customWave,data))return data;
        auto k=kind(draft_);auto bank=chip_presets(k);
        const auto& preset=bank[std::clamp<int64_t>(draft_.preset,0,bank.size()-1)];
        for(unsigned i=0;i<data.size();++i)data[i]=chip_preset_wave(k,preset,effective(32),draft_.raw[32]>=0,i);
        return data;
    }
    void renderMemory(){
        auto data=waveData();unsigned max=unsigned(chip_wave_max(kind(draft_)));
        QVector<unsigned> values;for(auto v:data)values.push_back(v);
        samples_->setSamples(values,max);
        QSignalBlocker b(sampleValue_);sampleValue_->setRange(0,int(max));sampleValue_->setValue(int(data[unsigned(sampleIndex_->value())]));
        QString detail;
        if(kind(draft_)==ChipKind::GameBoy)detail=" Wave channel only; named wavetable patches use that channel even in poly mode.";
        else if(kind(draft_)==ChipKind::SCC)detail=" Voices A–C use custom wave; shared D/E retain their fixed wave.";
        else if(kind(draft_)==ChipKind::Namco163)detail=" All notes use the custom shared wave in RAM bank 0.";
        memoryInfo_->setText(QString("%1 · 32 samples · %2-bit%3").arg(draft_.customWave.empty()?"Preset":"Custom waveform").arg(max==255?8:max==31?5:4).arg(detail));
    }
    void editSample(int i,unsigned v){
        if(!memory(draft_)||i<0||i>=32)return;
        auto data=waveData();data[unsigned(i)]=std::min(v,unsigned(chip_wave_max(kind(draft_))));
        draft_.customWave=encode_chip_wave(data);
        {QSignalBlocker b(sampleIndex_);sampleIndex_->setValue(i);}
        changed();
    }
    void changed(){
        dirty_=draft_!=base_;apply_->setEnabled(dirty_);
        importOrigin_->setText(draft_.importedFrom.empty()?"":QString("Last imported: %1").arg(QString::fromStdString(draft_.importedFrom)));
        state_->setText(dirty_?"Draft · Apply to change the instrument (releases held notes).":"Source settings synchronized");
        if(fm(draft_)){renderDiagram();renderOperator();}
        if(sid(draft_)){renderCurve();renderWave();}
        if(memory(draft_))renderMemory();
    }
    void sync(){
        setVisible(fm(draft_)||sid(draft_)||memory(draft_));fm_->setVisible(fm(draft_));sid_->setVisible(sid(draft_));memory_->setVisible(memory(draft_));
        importPanel_->setVisible(valid(draft_)&&chip_import_supported(kind(draft_)));
        if(importEngine_!=draft_.engine&&importEngine_!=0){imported_.clear();importEngine_=0;importFile_.clear();filterImports();importStatus_->setText("Chip changed. Load a compatible local bank.");}
        if(fm(draft_)){
            QSignalBlocker block(algorithm_);algorithm_->clear();algorithm_->addItem("Use preset",-1);
            for(int i=0;i<=chip_setting_max(kind(draft_),CS::FmAlgorithm);++i)algorithm_->addItem(QString("Algorithm %1").arg(i),i);
            algorithm_->setCurrentIndex(algorithm_->findData(draft_.raw[0]));
            QSignalBlocker ob(operator_),fb(feedback_);
            int previous=std::max(0,operator_->currentIndex());operator_->clear();
            int count=chip_opl(kind(draft_))?2:4;
            for(int op=0;op<count;++op)operator_->addItem(QString("Operator %1 · slot %2").arg(op+1).arg(logicalSlot(op)+1),logicalSlot(op));
            operator_->setCurrentIndex(std::min(previous,count-1));
            feedback_->setValue(draft_.raw[7]);syncOperator();

        }
        if(sid(draft_)){
            for(unsigned i=0;i<4;++i){QSignalBlocker block(adsr_[i]);adsr_[i]->setValue(draft_.raw[i+1]);}
            QSignalBlocker w(wave_),p(pulse_);
            wave_->setCurrentIndex(wave_->findData(draft_.raw[5]));pulse_->setValue(draft_.raw[6]);
        }
        changed();
    }
    void reload(){
        auto* source=obs_weak_source_get_source(weak_);if(!source)return;
        base_=draft_=read(source);obs_source_release(source);loaded_=true;sync();
    }
    void apply(){
        auto* source=obs_weak_source_get_source(weak_);if(!source)return;
        if(obs_source_removed(source)||read(source)!=base_){obs_source_release(source);state_->setText("Source changed elsewhere. Reload before applying.");return;}
        auto* patch=obs_data_create();
        for(unsigned i=0;i<draft_.raw.size();++i)if(draft_.raw[i]!=base_.raw[i])obs_data_set_int(patch,key(i),draft_.raw[i]);
        if(draft_.importedFrom!=base_.importedFrom)obs_data_set_string(patch,"chip_import_origin",draft_.importedFrom.c_str());
        if(memory(draft_)&&draft_.customWave!=base_.customWave)obs_data_set_string(patch,chip_wave_key(kind(draft_)),draft_.customWave.c_str());
        obs_source_update(source,patch);obs_data_release(patch);obs_source_update_properties(source);obs_source_release(source);
        reload();
    }
public:
    explicit InstrumentVisuals(obs_source_t* source,QWidget* parent=nullptr):QGroupBox("Sound design",parent),weak_(obs_source_get_weak_source(source)){
        auto* layout=new QVBoxLayout(this);
        fm_=new QWidget(this);auto* f=new QVBoxLayout(fm_);f->setContentsMargins(0,0,0,0);f->setSpacing(8);
        importPanel_=new QWidget(fm_);auto* imports=new QVBoxLayout(importPanel_);imports->setContentsMargins(0,0,0,0);
        auto* titleRow=new QHBoxLayout;auto* importTitle=new QLabel("Local FM patch bank");titleRow->addWidget(importTitle);
        titleRow->addStretch();auto* library=new QPushButton("Patch library…");library->setObjectName("visualChipLibrary");titleRow->addWidget(library);
        imports->addLayout(titleRow);connect(library,&QPushButton::clicked,this,[this]{openLibrary();});
        auto* pathRow=new QHBoxLayout;importPath_=new QLineEdit;importPath_->setObjectName("visualImportPath");importPath_->setPlaceholderText("OPM, TFI, VGI, VGM or VGZ file");
        auto* browse=new QPushButton("Browse…");auto* load=new QPushButton("Load");load->setObjectName("visualImportLoad");
        pathRow->addWidget(importPath_,1);pathRow->addWidget(browse);pathRow->addWidget(load);imports->addLayout(pathRow);
        importFilter_=new QLineEdit;importFilter_->setObjectName("visualImportFilter");importFilter_->setPlaceholderText("Filter instruments by name");imports->addWidget(importFilter_);
        auto* choicesRow=new QHBoxLayout;importChoices_=new QComboBox;importChoices_->setObjectName("visualImportChoices");
        importStage_=new QPushButton("Stage patch");importStage_->setObjectName("visualImportStage");importStage_->setEnabled(false);
        choicesRow->addWidget(importChoices_,1);choicesRow->addWidget(importStage_);imports->addLayout(choicesRow);
        auto* reset=new QPushButton("Use factory FM settings");reset->setObjectName("visualImportReset");
        reset->setToolTip("Stage removal of all FM register overrides. Apply to restore the selected factory program.");
        imports->addWidget(reset);
        connect(reset,&QPushButton::clicked,this,[this]{
            if(!valid(draft_)||!chip_import_supported(kind(draft_)))return;
            for(unsigned j=0;j<draft_.raw.size();++j){
                const auto fieldId=field(j);
                if((fieldId==CS::FmAlgorithm||fieldId==CS::FmFeedback||unsigned(fieldId)>=unsigned(CS::Op1Multiple))&&
                    chip_setting_max(kind(draft_),fieldId)>=0)draft_.raw[j]=-1;
            }
            draft_.importedFrom.clear();sync();
            importStatus_->setText("Factory FM settings staged. Apply to remove the overrides.");
        });
        importStatus_=new QLabel("Local files only · import does not replace the factory bank.");importStatus_->setWordWrap(true);importStatus_->setTextFormat(Qt::PlainText);imports->addWidget(importStatus_);
        importOrigin_=new QLabel;importOrigin_->setWordWrap(true);importOrigin_->setTextFormat(Qt::PlainText);imports->addWidget(importOrigin_);
        connect(browse,&QPushButton::clicked,this,[this]{auto path=QFileDialog::getOpenFileName(this,"Open local FM patches",importPath_->text(),"FM patches (*.opm *.tfi *.vgi *.vgm *.vgz)");if(!path.isEmpty()){importPath_->setText(path);loadImports();}});
        connect(load,&QPushButton::clicked,this,[this]{loadImports();});
        connect(importFilter_,&QLineEdit::textChanged,this,[this]{filterImports();});
        connect(importStage_,&QPushButton::clicked,this,[this]{stageImport();});
        f->addWidget(importPanel_);
        algorithm_=new QComboBox;algorithm_->setObjectName("visualFmAlgorithm");f->addWidget(algorithm_);
        diagram_=new ui::SignalDiagram;diagram_->setObjectName("visualFmDiagram");diagram_->setFixedHeight(150);diagram_->setBottomInset(44);f->addWidget(diagram_);
        diagram_->setToolTip("Select an operator in the diagram or dropdown. Feedback is not drawn.");f->addSpacing(18);
        auto* fmForm=new QFormLayout;
        feedback_=new QSpinBox;feedback_->setObjectName("visualFmFeedback");feedback_->setRange(-1,7);feedback_->setSpecialValueText("Preset");
        operator_=new QComboBox;operator_->setObjectName("visualFmOperator");
        fmForm->addRow("Feedback",feedback_);fmForm->addRow("Edit operator",operator_);f->addLayout(fmForm);
        operatorCurve_=new ui::CurveCanvas;operatorCurve_->setObjectName("visualFmEnvelope");f->addWidget(operatorCurve_);
        auto* opForm=new QGridLayout;
        constexpr const char* opLabels[]={"Multiplier","Level","Attack","Decay","Sustain","Release"};
        for(unsigned i=0;i<6;++i){
            auto* spin=new QSpinBox;spin->setObjectName(QString("visualFm%1").arg(opLabels[i]));spin->setRange(-1,127);spin->setSpecialValueText("Preset");
            spin->setToolTip(i==1||i==4?"Native attenuation; larger is quieter.":"Native chip register; Preset inherits the selected patch.");
            auto* label=new QLabel(opLabels[i]);label->setBuddy(spin);opForm->addWidget(label,i/3*2,i%3);opForm->addWidget(spin,i/3*2+1,i%3);
            operatorFields_[i]=spin;
            connect(spin,qOverload<int>(&QSpinBox::valueChanged),this,[this,i](int v){draft_.raw[opIndex(i)]=v;changed();});
        }
        f->addLayout(opForm);operatorInfo_=new QLabel;operatorInfo_->setWordWrap(true);f->addWidget(operatorInfo_);
        connect(feedback_,qOverload<int>(&QSpinBox::valueChanged),this,[this](int v){draft_.raw[7]=v;changed();});
        connect(operator_,qOverload<int>(&QComboBox::currentIndexChanged),this,[this](int i){if(i>=0)syncOperator();});
        diagram_->setNodeAction([this](int i){if(i>=0&&i<operator_->count())operator_->setCurrentIndex(i);});
        operatorCurve_->setEdit([this](int index,QPointF point){
            int max=chip_setting_max(kind(draft_),field(opIndex(2)));
            auto duration=[](int rate,int limit){return .05+.20*(1.-double(rate)/limit);};
            auto rate=[](double x,int limit){return std::clamp(int(std::lround((1.-(x-.05)/.20)*limit)),0,limit);};
            double a=duration(effective(opIndex(2)),max),d=duration(effective(opIndex(3)),max);
            if(index==1)operatorFields_[2]->setValue(rate(point.x(),max));
            if(index==2){operatorFields_[3]->setValue(rate(point.x()-a,max));operatorFields_[4]->setValue(std::clamp(int(std::lround((1.-point.y())*15)),0,15));}
            if(index==4)operatorFields_[5]->setValue(rate(point.x()-a-d-.16,15));
        });
        layout->addWidget(fm_);
        sid_=new QWidget(this);auto* s=new QVBoxLayout(sid_);s->setContentsMargins(0,0,0,0);
        auto* waveForm=new QFormLayout;
        wave_=new QComboBox;wave_->setObjectName("visualSidWave");wave_->addItem("Use preset",-1);
        for(int i=0;i<16;++i){
            QString text;const char* names[]={"Triangle","Saw","Pulse","Noise"};
            for(int bit=0;bit<4;++bit)if(i&(1<<bit)){if(!text.isEmpty())text+=" + ";text+=names[bit];}
            wave_->addItem(i?text:"Off",i);
        }
        pulse_=new QSpinBox;pulse_->setObjectName("visualSidPulse");pulse_->setRange(-1,4095);pulse_->setSpecialValueText("Preset");
        waveForm->addRow("Waveform",wave_);waveForm->addRow("Pulse width",pulse_);s->addLayout(waveForm);
        waveform_=new ui::CurveCanvas;waveform_->setObjectName("visualWaveform");waveform_->setAccessibleName("Idealized oscillator waveform");
        waveform_->setToolTip("Schematic single cycle, not captured audio.");waveform_->setFixedHeight(110);s->addWidget(waveform_);
        waveInfo_=new QLabel;waveInfo_->setWordWrap(true);s->addWidget(waveInfo_);
        connect(wave_,qOverload<int>(&QComboBox::currentIndexChanged),this,[this](int i){if(i>=0){draft_.raw[5]=wave_->itemData(i).toInt();changed();}});
        connect(pulse_,qOverload<int>(&QSpinBox::valueChanged),this,[this](int v){draft_.raw[6]=v;changed();});
        curve_=new ui::CurveCanvas;curve_->setObjectName("visualEnvelope");s->addWidget(curve_);
        auto* row=new QHBoxLayout;constexpr const char* labels[]={"Attack","Decay","Sustain","Release"};
        for(unsigned i=0;i<4;++i){
            auto* form=new QVBoxLayout;form->addWidget(new QLabel(labels[i]));
            auto* spin=new QSpinBox;spin->setRange(-1,15);spin->setSpecialValueText("Preset");
            spin->setObjectName(QString("visualSid%1").arg(labels[i]));form->addWidget(spin);row->addLayout(form);adsr_[i]=spin;
            connect(spin,qOverload<int>(&QSpinBox::valueChanged),this,[this,i](int v){draft_.raw[i+1]=v;changed();});
        }
        s->addLayout(row);info_=new QLabel;info_->setWordWrap(true);s->addWidget(info_);layout->addWidget(sid_);
        curve_->setEdit([this](int index,QPointF point){
            auto quant=[](double x){return std::clamp(int(std::lround((x-.05)/.20*15)),0,15);};
            double a=.05+.20*effective(1)/15.,d=.05+.20*effective(2)/15.;
            if(index==1)adsr_[0]->setValue(quant(point.x()));
            if(index==2){adsr_[1]->setValue(quant(point.x()-a));adsr_[2]->setValue(std::clamp(int(std::lround(point.y()*15)),0,15));}
            if(index==4)adsr_[3]->setValue(quant(point.x()-a-d-.16));
        });
        memory_=new QWidget(this);auto* m=new QVBoxLayout(memory_);m->setContentsMargins(0,0,0,0);m->setSpacing(8);
        samples_=new ui::SampleCanvas(memory_);samples_->setObjectName("visualWaveMemory");samples_->setFixedHeight(150);m->addWidget(samples_);
        samples_->setEdit([this](int i,unsigned v){editSample(i,v);});
        auto* sampleForm=new QFormLayout;
        sampleIndex_=new QSpinBox;sampleIndex_->setRange(0,31);sampleIndex_->setObjectName("visualWaveIndex");
        sampleValue_=new QSpinBox;sampleValue_->setObjectName("visualWaveSample");
        sampleForm->addRow("Sample index",sampleIndex_);sampleForm->addRow("Sample value",sampleValue_);m->addLayout(sampleForm);
        connect(sampleIndex_,qOverload<int>(&QSpinBox::valueChanged),this,[this](int){if(memory(draft_))renderMemory();});
        connect(sampleValue_,qOverload<int>(&QSpinBox::valueChanged),this,[this](int v){editSample(sampleIndex_->value(),unsigned(v));});
        auto* shapes=new QHBoxLayout;auto* factory=new QPushButton("Use preset");factory->setObjectName("visualWaveFactory");
        auto* flat=new QPushButton("Flat");flat->setObjectName("visualWaveFlat");auto* sine=new QPushButton("Sine");sine->setObjectName("visualWaveSine");
        shapes->addWidget(factory);shapes->addWidget(flat);shapes->addWidget(sine);m->addLayout(shapes);
        connect(factory,&QPushButton::clicked,this,[this]{draft_.customWave.clear();changed();});
        connect(flat,&QPushButton::clicked,this,[this]{if(memory(draft_)){std::array<unsigned,32> data{};data.fill(unsigned(chip_wave_max(kind(draft_))/2));draft_.customWave=encode_chip_wave(data);changed();}});
        connect(sine,&QPushButton::clicked,this,[this]{if(memory(draft_)){std::array<unsigned,32> data{};for(unsigned i=0;i<32;++i)data[i]=unsigned(std::lround((.5+.5*std::sin(6.283185307179586*i/32))*chip_wave_max(kind(draft_))));draft_.customWave=encode_chip_wave(data);changed();}});
        memoryInfo_=new QLabel;memoryInfo_->setWordWrap(true);m->addWidget(memoryInfo_);layout->addWidget(memory_);
        connect(algorithm_,qOverload<int>(&QComboBox::currentIndexChanged),this,[this](int i){if(i>=0){draft_.raw[0]=algorithm_->itemData(i).toInt();changed();}});
        state_=new QLabel;state_->setWordWrap(true);layout->addWidget(state_);
        auto* buttons=new QHBoxLayout;reload_=new QPushButton("Reload");reload_->setObjectName("visualReload");
        apply_=new QPushButton("Apply sound");apply_->setObjectName("visualApply");buttons->addStretch();buttons->addWidget(reload_);buttons->addWidget(apply_);layout->addLayout(buttons);
        connect(reload_,&QPushButton::clicked,this,[this]{reload();});connect(apply_,&QPushButton::clicked,this,[this]{apply();});
        reload();
    }
    ~InstrumentVisuals()override{obs_weak_source_release(weak_);}
    void poll(obs_source_t* source){
        auto current=read(source);
        if(!loaded_||(!dirty_&&current!=base_)){base_=draft_=current;loaded_=true;sync();}
        else if(dirty_&&current!=base_)state_->setText("Source changed elsewhere. Reload before applying.");
    }
};
}
