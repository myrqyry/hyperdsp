#pragma once
#include "controls/curve_canvas.hpp"
#include "controls/signal_diagram.hpp"
#include "framework/dsp/chip_instrument.hpp"
#include <obs-module.h>
#include <QGroupBox>
#include <QComboBox>
#include <QSpinBox>
#include <QLabel>
#include <QPushButton>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QSignalBlocker>
#include <array>
namespace hyperdsp {
class InstrumentVisuals final:public QGroupBox{
    struct Snapshot{
        int64_t engine=0,preset=0;
        std::array<int,7> raw{};
        bool operator==(const Snapshot&)const=default;
    };
    // Fixed model indices for the actual native settings.
    static constexpr ChipSetting fields[]={CS::FmAlgorithm,CS::SidAttack,CS::SidDecay,CS::SidSustain,CS::SidRelease,CS::SidWave,CS::SidPulse};
    static const char* key(unsigned i){return chip_setting_specs[unsigned(fields[i])].key;}
    Snapshot base_,draft_;
    bool loaded_=false,dirty_=false;
    obs_weak_source_t* weak_;
    QWidget *fm_,*sid_;
    QComboBox *algorithm_,*wave_;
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
    static Snapshot read(obs_source_t* source){
        auto* settings=obs_source_get_settings(source);
        Snapshot s;s.engine=obs_data_get_int(settings,"engine");s.preset=obs_data_get_int(settings,"chip_preset");
        for(unsigned i=0;i<s.raw.size();++i)s.raw[i]=int(std::clamp<int64_t>(obs_data_get_int(settings,key(i)),-1,chip_setting_specs[unsigned(fields[i])].max));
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
        ChipSettings overrides;overrides.set(fields[i],draft_.raw[i]);
        return int(overrides.get(k,fields[i],preset.registers.get(k,fields[i],fallback)));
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
        diagram_->setGraph(std::move(nodes),std::move(edges));
        diagram_->setAccessibleName(QString("FM algorithm %1 routing, logical operator order").arg(a));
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
    void changed(){
        dirty_=draft_!=base_;apply_->setEnabled(dirty_);
        state_->setText(dirty_?"Draft · Apply to change the instrument (releases held notes).":"Source settings synchronized");
        if(fm(draft_))renderDiagram();
        if(sid(draft_)){renderCurve();renderWave();}
    }
    void sync(){
        setVisible(fm(draft_)||sid(draft_));fm_->setVisible(fm(draft_));sid_->setVisible(sid(draft_));
        if(fm(draft_)){
            QSignalBlocker block(algorithm_);algorithm_->clear();algorithm_->addItem("Use preset",-1);
            for(int i=0;i<=chip_setting_max(kind(draft_),CS::FmAlgorithm);++i)algorithm_->addItem(QString("Algorithm %1").arg(i),i);
            algorithm_->setCurrentIndex(algorithm_->findData(draft_.raw[0]));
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
        obs_source_update(source,patch);obs_data_release(patch);obs_source_update_properties(source);obs_source_release(source);
        reload();
    }
public:
    explicit InstrumentVisuals(obs_source_t* source,QWidget* parent=nullptr):QGroupBox("Sound design",parent),weak_(obs_source_get_weak_source(source)){
        auto* layout=new QVBoxLayout(this);
        fm_=new QWidget(this);auto* f=new QVBoxLayout(fm_);f->setContentsMargins(0,0,0,0);
        algorithm_=new QComboBox;algorithm_->setObjectName("visualFmAlgorithm");f->addWidget(algorithm_);
        diagram_=new ui::SignalDiagram;diagram_->setObjectName("visualFmDiagram");f->addWidget(diagram_);
        f->addWidget(new QLabel("FM signal flow · logical operators, feedback not drawn"));layout->addWidget(fm_);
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
