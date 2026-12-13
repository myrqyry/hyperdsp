#include "sound_pad_panel.hpp"
#include "../framework/dsp/pad_spectral.hpp"
#include "../framework/dsp/wav_audio.hpp"
#include "../platform/native_library.hpp"
#include "../interop/timeline_tempo.hpp"
#include <QEventLoop>
#include <QProgressDialog>
#include <QDateTime>
#include <memory>
#ifdef HYPERDSP_WITH_PAD_SVG
#include "pad_svg.hpp"
#endif
#include <QCheckBox>
#ifdef HYPERDSP_WITH_SOUNDCN
#include "soundcn_browser.hpp"
#endif
#include <QMenu>
#include <QImageReader>
#include <QBuffer>
#include <QFile>
#include <QMessageBox>
#include <QCryptographicHash>
#include <QColorDialog>
#include <QLineEdit>
#include <QRegularExpressionValidator>
#include <QPainter>
#include <QPainterPath>
#include <QHBoxLayout>
#include <QPalette>
#include <QStylePainter>
#include <QStyleOptionButton>
#include <cmath>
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
// Small local vector icons, independent of system icon availability.
struct PadIcon {const char* id;const char* label;};
constexpr PadIcon padIcons[]={{"","None"},{"drum","Drum"},{"wave","Waveform"},{"music","Music note"},{"mic","Microphone"},{"bell","Bell"},{"bolt","Lightning"},{"star","Star"},{"heart","Heart"},{"play","Play"},{"loop","Loop"},{"spark","Sparkle"}};
QColor padColor(const QString& value){
    static const QRegularExpression hex("^#[0-9a-fA-F]{6}$");
    return hex.match(value).hasMatch()?QColor(value):QColor();
}
QColor contrastText(const QColor& c){
    auto linear=[](double v){return v<=.04045?v/12.92:std::pow((v+.055)/1.055,2.4);};
    const double lum=.2126*linear(c.redF())+.7152*linear(c.greenF())+.0722*linear(c.blueF());
    return lum>.179?QColor(Qt::black):QColor(Qt::white);
}
QIcon padIcon(const QString& id,const QColor& color){
    if(id.isEmpty()||std::none_of(std::begin(padIcons),std::end(padIcons),[&](auto item){return id==item.id;}))return {};
    QPixmap px(48,48);px.fill(Qt::transparent);px.setDevicePixelRatio(2);
    QPainter p(&px);p.setRenderHint(QPainter::Antialiasing);
    QPen pen(color,1.65,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin);p.setPen(pen);p.setBrush(Qt::NoBrush);
    auto line=[&](qreal x,qreal y,qreal xx,qreal yy){p.drawLine(QPointF(x,y),QPointF(xx,yy));};
    auto poly=[&](std::initializer_list<QPointF> points){QPolygonF a;for(auto point:points)a<<point;p.drawPolyline(a);};
    if(id=="drum"){p.drawEllipse(QRectF(4,7,16,6));p.drawArc(QRectF(4,14,16,6),180*16,180*16);line(4,10,4,17);line(20,10,20,17);line(8,13,10,19);line(16,13,14,19);line(7,3,13,8);line(18,3,12,8);}
    else if(id=="wave"){poly({{2,12},{5,12},{7,6},{10,19},{13,3},{16,16},{18,9},{22,9}});}
    else if(id=="music"){line(10,5,10,17);line(19,3,19,15);line(10,5,19,3);p.setBrush(color);p.drawEllipse(QRectF(4,15,6,4));p.drawEllipse(QRectF(13,13,6,4));}
    else if(id=="mic"){p.drawRoundedRect(QRectF(9,3,6,12),3,3);p.drawArc(QRectF(5,6,14,13),180*16,180*16);line(12,19,12,22);line(8,22,16,22);}
    else if(id=="bell"){QPainterPath a;a.moveTo(5,17);a.lineTo(7,14);a.lineTo(7,9);a.cubicTo(7,2,17,2,17,9);a.lineTo(17,14);a.lineTo(19,17);a.closeSubpath();p.drawPath(a);p.drawArc(QRectF(10,17,4,5),180*16,180*16);}
    else if(id=="bolt"){poly({{14,2},{5,13},{11,13},{10,22},{20,10},{14,10},{14,2}});}
    else if(id=="star"){QPolygonF a;for(int j=0;j<10;++j){double angle=j*3.141592653589793/5-3.141592653589793/2,r=j%2?4.5:10.;a<<QPointF(12+r*std::cos(angle),12+r*std::sin(angle));}p.drawPolygon(a);}
    else if(id=="heart"){QPainterPath a;a.moveTo(12,21);a.cubicTo(0,13,1,4,7,4);a.cubicTo(10,4,12,7,12,7);a.cubicTo(17,0,26,8,19,15);a.closeSubpath();p.drawPath(a);}
    else if(id=="play"){p.drawPolygon(QPolygonF{QPointF(8,4),QPointF(20,12),QPointF(8,20)});}
    else if(id=="loop"){p.drawArc(QRectF(4,4,16,16),25*16,270*16);poly({{13,3},{20,4},{20,10}});}
    else if(id=="spark"){poly({{12,2},{14,10},{22,12},{14,14},{12,22},{10,14},{2,12},{10,10},{12,2}});}
    p.end();return QIcon(px);
}
constexpr int iconSide=64;
constexpr qsizetype iconBytes=64*1024;
QImage decodeStoredIcon(const QByteArray& encoded){
    if(encoded.isEmpty()||encoded.size()>iconBytes*2)return {};
    auto decoded=QByteArray::fromBase64Encoding(encoded,QByteArray::AbortOnBase64DecodingErrors);
    if(!decoded||decoded.decoded.size()>iconBytes)return {};
    QBuffer buffer(&decoded.decoded);buffer.open(QIODevice::ReadOnly);
    QImageReader reader(&buffer,"PNG");reader.setAutoDetectImageFormat(false);
    const auto size=reader.size();
    if(!size.isValid()||size.width()>iconSide||size.height()>iconSide)return {};
    return reader.read();
}
QByteArray importIcon(const QString& path){
    QFile file(path);
    if(!file.open(QIODevice::ReadOnly)||file.size()>8*1024*1024)return {};
    QImageReader reader(&file);reader.setDecideFormatFromContent(true);
    const auto format=reader.format().toLower();
    if(format!="png"&&format!="jpeg"&&format!="webp"&&format!="bmp"&&format!="gif")return {};
    const auto size=reader.size();
    if(!size.isValid()||size.width()>4096||size.height()>4096||qint64(size.width())*size.height()>8*1024*1024)return {};
    auto image=reader.read();
    if(image.isNull())return {};
    image=image.scaled(iconSide,iconSide,Qt::KeepAspectRatio,Qt::SmoothTransformation).convertToFormat(QImage::Format_ARGB32);
    QByteArray png;QBuffer buffer(&png);buffer.open(QIODevice::WriteOnly);
    if(!image.save(&buffer,"PNG")||png.size()>iconBytes)return {};
    return png.toBase64();
}
void applyPadAppearance(QPushButton* button,const QString& value,const QString& icon,const QByteArray& custom,const QByteArray& svg,bool tint){
    const auto c=padColor(value);
    const auto fg=c.isValid()?contrastText(c):button->parentWidget()->palette().color(QPalette::ButtonText);
    const auto normalized=c.isValid()?c.name():QString();
    const auto cache=normalized+"|"+icon+"|"+fg.name()+(icon=="custom"&&custom.size()<=iconBytes*2?QString::fromLatin1(QCryptographicHash::hash(custom,QCryptographicHash::Sha256).toHex()):QString());
    const auto svgCache=cache+"|"+QString::number(tint)+(svg.size()<=128*1024?QString::fromLatin1(QCryptographicHash::hash(svg,QCryptographicHash::Sha256).toHex()):QString());
    if(button->property("hyperdspAppearance").toString()==svgCache)return;
    button->setProperty("hyperdspAppearance",svgCache);
    // Restrict the override to a validated color on this one pad; the
    // default leaves OBS/Colorway styling intact.
    if(c.isValid()){
        auto hover=c.lighter(112),pressed=c.darker(116);
        button->setStyleSheet(QString("QPushButton {background-color:%1;color:%2;} QPushButton:hover {background-color:%3;color:%4;} QPushButton:pressed {background-color:%5;color:%6;}")
            .arg(normalized,fg.name(),hover.name(),contrastText(hover).name(),pressed.name(),contrastText(pressed).name()));
    }else button->setStyleSheet({});
    if(icon=="custom"){
#ifdef HYPERDSP_WITH_PAD_SVG
        if(!svg.isEmpty())button->setIcon(padsvg::icon(padsvg::decode(svg),tint,fg));
        else
#endif
        {
        const auto image=decodeStoredIcon(custom);
        button->setIcon(image.isNull()?QIcon():QIcon(QPixmap::fromImage(image)));
        }
    }else button->setIcon(padIcon(icon,fg));
    button->setIconSize(QSize(17,17));
}
class PadButton final:public QPushButton{
public:
    using QPushButton::QPushButton;
protected:
    void paintEvent(QPaintEvent*)override{
        QStylePainter painter(this);QStyleOptionButton option;initStyleOption(&option);
        auto symbol=option.icon;option.icon=QIcon();
        painter.drawControl(QStyle::CE_PushButton,option);
        // Keep all three text lines centered at full width. A native
        // corner icon occupies the first line only, not the text column.
        if(!symbol.isNull()&&width()>=68){
            const int size=14;
            symbol.paint(&painter,QRect(width()-size-5,5,size,size),Qt::AlignCenter,isEnabled()?QIcon::Normal:QIcon::Disabled);
        }
    }
};
class Panel final:public QWidget{
    obs_weak_source_t* weak_;
    std::array<QPushButton*,16> pads_{};
    std::array<int,16> held_{};
    QTimer timer_;
    QLabel* status_;
    QComboBox* banks_;
    QComboBox* quantize_;
    int bank_=0;
    obs_source_t* acquire(){auto* s=obs_weak_source_get_source(weak_);if(s&&obs_source_removed(s)){obs_source_release(s);return nullptr;}return s;}
    void padEvent(int slot,int velocity){
        auto* s=acquire();if(!s)return;
        calldata_t d;calldata_init(&d);calldata_set_int(&d,"slot",slot);calldata_set_int(&d,"velocity",velocity);
        proc_handler_call(obs_source_get_proc_handler(s),"hyperdsp_pad_event_v1",&d);calldata_free(&d);obs_source_release(s);
    }
    void press(int i){if(held_[i]>=0)padEvent(held_[i],0);held_[i]=bank_*16+i;padEvent(held_[i],127);}
    void release(int i){if(held_[i]>=0){padEvent(held_[i],0);held_[i]=-1;}}
    void releaseHeld(){for(int i=0;i<16;++i)release(i);}
    void assignPath(int i,const QString& path){
        auto* s=acquire();if(!s)return;
        auto* data=obs_data_create();obs_data_set_string(data,("pad_"+std::to_string(i)).c_str(),path.toUtf8().constData());
        obs_data_set_bool(data,("pad_loop_seam_"+std::to_string(i)).c_str(),false);
        obs_data_set_int(data,("pad_loop_beats_"+std::to_string(i)).c_str(),0);
        obs_source_update(s,data);obs_data_release(data);obs_source_release(s);refresh();
    }
    void learn(int i,bool repaint=true){
        auto* s=acquire();if(!s)return;
        calldata_t d;calldata_init(&d);calldata_set_int(&d,"pad",i);proc_handler_call(obs_source_get_proc_handler(s),"hyperdsp_pad_learn_v1",&d);calldata_free(&d);obs_source_release(s);if(repaint)refresh();
    }
    std::pair<QString,QString> slicePlan(int slot,int sensitivity=-1){
        auto* s=acquire();if(!s)return {};
        calldata_t d;calldata_init(&d);calldata_set_int(&d,"slot",slot);
        std::pair<QString,QString> result;
        if(sensitivity>=0)calldata_set_int(&d,"sensitivity",sensitivity);
        const char* proc=sensitivity<0?"hyperdsp_pad_slices_v1":"hyperdsp_pad_spectral_slices_v1";
        if(proc_handler_call(obs_source_get_proc_handler(s),proc,&d)){
            result={QString::fromUtf8(calldata_string(&d,"path")),QString::fromUtf8(calldata_string(&d,"cuts"))};
        }
        calldata_free(&d);obs_source_release(s);return result;
    }
    void slicePad(int slot,bool spectral=false){
        int sensitivity=-1;
        if(spectral){
            QDialog preview(this);preview.setWindowTitle("Spectral sample slicing");
            auto* layout=new QVBoxLayout(&preview);
            auto* description=new QLabel("Detect attacks even over sustained sounds. Preview source-relative cut positions before replacing pad assignments.");
            description->setWordWrap(true);layout->addWidget(description);
            auto* levels=new QComboBox;levels->setObjectName("padSliceSensitivity");
            levels->addItems({"High sensitivity","Balanced","Strong attacks only"});levels->setCurrentIndex(1);
            layout->addWidget(levels);
            auto* markers=new QLabel;markers->setObjectName("padSliceMarkers");markers->setWordWrap(true);layout->addWidget(markers);
            auto* buttons=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel);layout->addWidget(buttons);
            std::pair<QString,QString> shown;
            auto update=[&]{
                shown=slicePlan(slot,levels->currentIndex());
                const auto parts=shown.second.split(',',Qt::SkipEmptyParts);
                QStringList positions;
                for(int i=0;i+1<parts.size();++i)positions<<QString::number(parts[i].toInt()/10.,'f',1)+"%";
                const int n=positions.size();
                const bool valid=n>=2&&n<=16-slot%16&&!shown.first.isEmpty();
                markers->setText(n>=2?QString("Found %1 slices · Start markers: %2%3").arg(n).arg(positions.join(" · ")).arg(valid?"":" · Not enough pads remaining"):
                    QString("No multiple attacks available at this sensitivity."));
                buttons->button(QDialogButtonBox::Ok)->setEnabled(valid);
            };
            connect(levels,qOverload<int>(&QComboBox::currentIndexChanged),&preview,[&](int){update();});
            connect(buttons,&QDialogButtonBox::accepted,&preview,&QDialog::accept);
            connect(buttons,&QDialogButtonBox::rejected,&preview,&QDialog::reject);
            update();
            if(preview.exec()!=QDialog::Accepted)return;
            sensitivity=levels->currentIndex();
            if(slicePlan(slot,sensitivity)!=shown){QMessageBox::information(this,"Slice sample","Sample changed. Try again.");return;}
        }
        const auto plan=slicePlan(slot,sensitivity);
        const auto parts=plan.second.split(',',Qt::SkipEmptyParts);
        std::vector<int> cuts;
        for(const auto& part:parts){bool ok=false;int v=part.toInt(&ok);if(!ok||v<0||v>1000||(!cuts.empty()&&v<=cuts.back()))return;cuts.push_back(v);}
        if(plan.first.isEmpty()||cuts.size()<3||cuts.back()!=1000){QMessageBox::information(this,"Slice sample","No multiple transients found in the loaded WAV.");return;}
        const auto n=int(cuts.size())-1;
        if(n>16-slot%16){QMessageBox::information(this,"Slice sample","Not enough pads remaining in this bank. Assign the WAV to an earlier pad first.");return;}
        // Capture the destination fields before opening the confirmation.
        auto snapshot=[&]{
            QStringList fields;auto* s=acquire();if(!s)return fields;
            auto* data=obs_source_get_settings(s);obs_source_release(s);
            for(int i=0;i<n;++i){auto key=std::to_string(slot+i);
                fields<<QString::fromUtf8(obs_data_get_string(data,("pad_"+key).c_str()))
                      <<QString::number(obs_data_get_int(data,("pad_start_"+key).c_str()))
                      <<QString::number(obs_data_get_int(data,("pad_end_"+key).c_str()))
                      <<QString::number(obs_data_get_bool(data,("pad_loop_seam_"+key).c_str()));}
            obs_data_release(data);return fields;
        };
        const auto before=snapshot();if(before.size()!=4*n)return;
        if(QMessageBox::question(this,"Slice sample",
            QString("Found %1 slices. Replace the sample and trim range on pads %2–%3 of Bank %4? Prepared loop cycles on those pads are cleared. Other pad settings and the original WAV stay unchanged.")
                .arg(n).arg(slot%16+1).arg(slot%16+n).arg(QChar('A'+slot/16)),
            QMessageBox::Yes|QMessageBox::Cancel,QMessageBox::Cancel)!=QMessageBox::Yes)return;
        if(slicePlan(slot,sensitivity)!=plan||snapshot()!=before){QMessageBox::information(this,"Slice sample","Sample or destination settings changed. Try again.");return;}
        auto* s=acquire();if(!s)return;auto* data=obs_data_create();
        for(int i=0;i<n;++i){auto key=std::to_string(slot+i);
            obs_data_set_string(data,("pad_"+key).c_str(),plan.first.toUtf8().constData());
            obs_data_set_bool(data,("pad_loop_seam_"+key).c_str(),false);
            obs_data_set_int(data,("pad_loop_beats_"+key).c_str(),0);
            obs_data_set_int(data,("pad_start_"+key).c_str(),cuts[i]);obs_data_set_int(data,("pad_end_"+key).c_str(),cuts[i+1]);}
        obs_source_update(s,data);obs_data_release(data);obs_source_release(s);refresh();
    }
    void prepareLoop(int slot,bool restore){
        struct Snapshot {
            QString path;
            int64_t revision=0,frames=0,end=0,fade=0,rate=0,sourceFrames=0,start=0,trimEnd=0,stretch=0,mode=0,beats=0;
            double cost=1;
            bool available=false,enabled=false;
            bool operator==(const Snapshot&)const=default;
        };
        const auto key=std::to_string(slot);
        auto read=[&]{
            Snapshot result;auto* source=acquire();if(!source)return result;
            calldata_t d;calldata_init(&d);calldata_set_int(&d,"slot",slot);
            if(proc_handler_call(obs_source_get_proc_handler(source),"hyperdsp_pad_loop_preview_v1",&d)){
                result.available=calldata_bool(&d,"available");result.enabled=calldata_bool(&d,"enabled");
                result.revision=calldata_int(&d,"revision");result.frames=calldata_int(&d,"frames");
                result.end=calldata_int(&d,"end");result.fade=calldata_int(&d,"fade");
                result.rate=calldata_int(&d,"rate");result.sourceFrames=calldata_int(&d,"source_frames");
                result.cost=calldata_float(&d,"cost");
            }
            calldata_free(&d);auto* data=obs_source_get_settings(source);
            result.path=QString::fromUtf8(obs_data_get_string(data,("pad_"+key).c_str()));
            result.start=obs_data_get_int(data,("pad_start_"+key).c_str());
            result.trimEnd=obs_data_get_int(data,("pad_end_"+key).c_str());
            result.stretch=obs_data_get_int(data,("pad_stretch_"+key).c_str());
            result.mode=obs_data_get_int(data,("pad_mode_"+key).c_str());
            result.beats=obs_data_get_int(data,("pad_loop_beats_"+key).c_str());
            obs_data_release(data);obs_source_release(source);return result;
        };
        const auto initial=read();
        if(restore){
            if(!initial.enabled)return;
            if(QMessageBox::question(this,"Restore original loop","Use the original sample without the crossfade? Trim, duration and playback mode stay unchanged. Reloading stops active voices.",
                QMessageBox::Yes|QMessageBox::Cancel,QMessageBox::Cancel)!=QMessageBox::Yes)return;
        }else{
            if(initial.start!=0||initial.trimEnd!=1000||initial.stretch!=100||initial.beats){
                QMessageBox::information(this,"Prepare crossfade loop","Use Prepare loop region for a trimmed or stretched sample. Your trim and duration have not changed.");return;
            }
            if(!initial.available||initial.rate<=0){
                QMessageBox::information(this,"Prepare crossfade loop","No suitable loop candidate is available. Wait for sample preparation or try a different WAV.");return;
            }
            const auto message=QString("Original: %1 ms (%2 frames)\nSuggested end: %3 ms\nOverlap: %4 ms (%5 frames)\nRepeating duration: %6 ms (%7 frames)\nSeam cost: %8 (lower is better)\n\nPrepare this cycle and select Loop playback? The original WAV stays unchanged. The new duration is not beat-aligned. Reloading stops active voices.")
                .arg(1000.*initial.sourceFrames/initial.rate,0,'f',2).arg(initial.sourceFrames)
                .arg(1000.*initial.end/initial.rate,0,'f',2)
                .arg(1000.*initial.fade/initial.rate,0,'f',2).arg(initial.fade)
                .arg(1000.*initial.frames/initial.rate,0,'f',2).arg(initial.frames)
                .arg(initial.cost,0,'f',4);
            if(QMessageBox::question(this,"Prepare crossfade loop",message,QMessageBox::Yes|QMessageBox::Cancel,QMessageBox::Cancel)!=QMessageBox::Yes)return;
        }
        if(read()!=initial){QMessageBox::information(this,"Prepare crossfade loop","Sample or settings changed. Try again.");return;}
        auto* source=acquire();if(!source)return;
        auto* data=obs_data_create();obs_data_set_bool(data,("pad_loop_seam_"+key).c_str(),!restore);
        obs_data_set_int(data,("pad_loop_beats_"+key).c_str(),0);
        if(!restore)obs_data_set_int(data,("pad_mode_"+key).c_str(),3);
        obs_source_update(source,data);obs_data_release(data);obs_source_release(source);refresh();
    }
    void prepareRegionLoop(int slot){
        struct State {
            QString path;
            int64_t revision=0,start=0,end=1000,percent=100,mode=0,beats=0,bpm100=12000;
            unsigned rate=0;
            bool seam=false;
            bool operator==(const State&)const=default;
        };
        const auto key=std::to_string(slot);
        auto read=[&]{
            State state;
            auto* source=acquire();if(!source)return state;
            auto* settings=obs_source_get_settings(source);
            state.path=QString::fromUtf8(obs_data_get_string(settings,("pad_"+key).c_str()));
            state.start=obs_data_get_int(settings,("pad_start_"+key).c_str());
            state.end=obs_data_get_int(settings,("pad_end_"+key).c_str());
            state.percent=obs_data_get_int(settings,("pad_stretch_"+key).c_str());
            state.mode=obs_data_get_int(settings,("pad_mode_"+key).c_str());
            state.seam=obs_data_get_bool(settings,("pad_loop_seam_"+key).c_str());
            state.beats=obs_data_get_int(settings,("pad_loop_beats_"+key).c_str());
            state.bpm100=obs_data_get_int(settings,("pad_loop_bpm100_"+key).c_str());
            obs_data_release(settings);
            calldata_t d;calldata_init(&d);calldata_set_int(&d,"slot",slot);
            if(proc_handler_call(obs_source_get_proc_handler(source),"hyperdsp_pad_loop_preview_v1",&d))
                state.revision=calldata_int(&d,"revision");
            calldata_free(&d);obs_source_release(source);
            obs_audio_info ai{};if(obs_get_audio_info(&ai))state.rate=ai.samples_per_sec;
            return state;
        };
        const auto initial=read();
        if(initial.path.isEmpty()||!initial.rate){QMessageBox::information(this,"Prepare loop region","Assign a WAV first.");return;}
        QDialog editor(this);editor.setWindowTitle("Prepare loop region");
        auto* form=new QFormLayout(&editor);
        auto* description=new QLabel("Choose an original WAV region and its pitch-preserving duration. Preview the exact repeating period before applying.");
        description->setWordWrap(true);form->addRow(description);
        auto* start=new QDoubleSpinBox;start->setObjectName("padLoopRegionStart");
        auto* end=new QDoubleSpinBox;end->setObjectName("padLoopRegionEnd");
        for(auto* spin:{start,end}){spin->setDecimals(1);spin->setSingleStep(.1);spin->setSuffix("%");}
        start->setRange(0,99.9);start->setValue(std::clamp<int64_t>(initial.start,0,999)/10.);
        end->setRange(start->value()+.1,100);end->setValue(std::clamp<int64_t>(initial.end,1,1000)/10.);
        connect(start,qOverload<double>(&QDoubleSpinBox::valueChanged),end,[end](double v){end->setMinimum(v+.1);});
        auto* duration=new QSpinBox;duration->setObjectName("padLoopRegionDuration");duration->setRange(50,200);duration->setSuffix("%");
        duration->setValue(int(std::clamp<int64_t>(initial.percent,50,200)));
        form->addRow("Region start",start);form->addRow("Region end",end);form->addRow("Duration",duration);
        auto* beats=new QSpinBox;beats->setObjectName("padLoopRegionBeats");beats->setRange(0,32);beats->setSpecialValueText("Free length");
        beats->setValue(int(std::clamp<int64_t>(initial.beats,0,32)));
        auto* bpm=new QDoubleSpinBox;bpm->setObjectName("padLoopRegionBpm");bpm->setRange(20,480);bpm->setDecimals(2);
        bpm->setValue(std::clamp<int64_t>(initial.bpm100,2000,48000)/100.);
        form->addRow("Exact beats",beats);form->addRow("Target BPM",bpm);
        TimelineTempoInterest interest;interest.configure(true);
        auto* clock=new QPushButton("Use Timeline BPM");clock->setObjectName("padLoopRegionTimeline");form->addRow(clock);
        QTimer timer;auto sync=[&]{const double v=timeline_tempo_bpm();clock->setEnabled(beats->value()>0&&v>=20&&v<=480);};
        connect(&timer,&QTimer::timeout,&editor,sync);timer.start(100);
        connect(clock,&QPushButton::clicked,&editor,[&]{const double v=timeline_tempo_bpm();if(v>=20&&v<=480)bpm->setValue(v);});
        auto mode=[&]{duration->setEnabled(!beats->value());bpm->setEnabled(beats->value()>0);sync();};
        connect(beats,qOverload<int>(&QSpinBox::valueChanged),&editor,[&](int){mode();});mode();

        auto* buttons=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel);form->addRow(buttons);
        buttons->button(QDialogButtonBox::Ok)->setText("Preview");
        connect(buttons,&QDialogButtonBox::accepted,&editor,&QDialog::accept);
        connect(buttons,&QDialogButtonBox::rejected,&editor,&QDialog::reject);
        if(editor.exec()!=QDialog::Accepted)return;
        const unsigned begin=qRound(start->value()*10),finish=qRound(end->value()*10),percent=duration->value(),beatCount=beats->value(),bpm100=qRound(bpm->value()*100);
        timer.stop();
        const QFileInfo before(initial.path);
        const auto fileSize=before.size();const auto modified=before.lastModified();
        auto fileUnchanged=[&]{const QFileInfo now(initial.path);return now.isFile()&&now.size()==fileSize&&now.lastModified()==modified;};
        if(read()!=initial||!before.isFile()){QMessageBox::information(this,"Prepare loop region","Sample or settings changed. Try again.");return;}
        PadLoopPlan plan;QString error;
        // Decode and analyze only on this explicitly requested preview worker.
        // Existing playback continues; no source settings are written yet.
        QProgressDialog progress("Preparing loop preview…",QString(),0,0,this);
        progress.setWindowTitle("Prepare loop region");progress.setCancelButton(nullptr);
        progress.setWindowModality(Qt::ApplicationModal);progress.setMinimumDuration(0);
        progress.setAutoClose(false);progress.setAutoReset(false);
        QEventLoop loop;
        std::unique_ptr<QThread> worker(QThread::create([&]{
            try{
                auto pcm=load_bounded_wav(platform::native_path(initial.path.toUtf8().constData()),initial.rate,2,false,false,false);
                if(beatCount){
                    pcm=pad_beat_region_pcm(pcm,initial.rate,begin,finish,beatCount,bpm100,64u*1024u*1024u);
                    plan=pad_find_loop(pcm,initial.rate,pad_beat_period(initial.rate,beatCount,bpm100));
                }else{
                    pcm=pad_loop_region_pcm(std::move(pcm),initial.rate,begin,finish,percent,64u*1024u*1024u);
                    plan=pad_find_loop(pcm,initial.rate);
                }
            }catch(const std::exception& e){error=QString::fromUtf8(e.what());}
        }));
        connect(worker.get(),&QThread::finished,&loop,&QEventLoop::quit);
        progress.show();worker->start();loop.exec();worker->wait();
        const bool cancelled=progress.wasCanceled();progress.close();
        if(cancelled)return;
        if(read()!=initial||!fileUnchanged()){QMessageBox::information(this,"Prepare loop region","Sample or settings changed. Try again.");return;}
        if(!plan.valid()){QMessageBox::information(this,"Prepare loop region",error.isEmpty()?"No suitable seam in this region. Try a longer or different region.":error);return;}
        const auto timing=beatCount?QString("%1 beats at %2 BPM").arg(beatCount).arg(bpm100/100.,0,'f',2):QString("%1% duration").arg(percent);
        const auto message=QString("Region: %1% – %2% · %3\nPrepared region: %4 frames\nOverlap: %5 frames\nRepeating duration: %6 ms (%7 frames)\nSeam cost: %8 (lower is better)\n\nApply this region and select Loop playback? Tempo is fixed at preparation, not continuously synchronized. Reloading stops current voices; the WAV is untouched.")
            .arg(begin/10.,0,'f',1).arg(finish/10.,0,'f',1).arg(timing)
            .arg(plan.sourceFrames).arg(plan.fade).arg(1000.*plan.frames()/plan.rate,0,'f',2).arg(plan.frames()).arg(plan.cost,0,'f',4);
        if(QMessageBox::question(this,"Apply loop region",message,QMessageBox::Yes|QMessageBox::Cancel,QMessageBox::Cancel)!=QMessageBox::Yes)return;
        if(read()!=initial||!fileUnchanged()){QMessageBox::information(this,"Prepare loop region","Sample or settings changed. Try again.");return;}
        auto* source=acquire();if(!source)return;
        auto* settings=obs_data_create();
        obs_data_set_int(settings,("pad_start_"+key).c_str(),begin);
        obs_data_set_int(settings,("pad_end_"+key).c_str(),finish);
        obs_data_set_int(settings,("pad_stretch_"+key).c_str(),percent);
        obs_data_set_bool(settings,("pad_loop_seam_"+key).c_str(),true);
        obs_data_set_int(settings,("pad_loop_beats_"+key).c_str(),beatCount);
        obs_data_set_int(settings,("pad_loop_bpm100_"+key).c_str(),bpm100);
        obs_data_set_int(settings,("pad_mode_"+key).c_str(),3);
        obs_source_update(source,settings);obs_data_release(settings);obs_source_release(source);refresh();
    }
    void matchTempo(int slot){
        struct Snapshot {QString path;int64_t revision=0,stretch=100,start=0,end=1000;double bpm=0,confidence=0,secondary=0;int64_t intervals=0;bool seam=false;};
        auto read=[&]{
            Snapshot result;auto* source=acquire();if(!source)return result;
            calldata_t d;calldata_init(&d);calldata_set_int(&d,"slot",slot);
            if(proc_handler_call(obs_source_get_proc_handler(source),"hyperdsp_pad_tempo_v1",&d)){
                result.path=QString::fromUtf8(calldata_string(&d,"path"));
                result.revision=calldata_int(&d,"revision");result.bpm=calldata_float(&d,"bpm");
                result.confidence=calldata_float(&d,"confidence");result.secondary=calldata_float(&d,"secondary");
                result.intervals=calldata_int(&d,"intervals");
            }
            calldata_free(&d);auto* data=obs_source_get_settings(source);
            const auto key=std::to_string(slot);
            result.stretch=obs_data_get_int(data,("pad_stretch_"+key).c_str());
            result.seam=obs_data_get_bool(data,("pad_loop_seam_"+key).c_str());
            result.start=obs_data_get_int(data,("pad_start_"+key).c_str());
            result.end=obs_data_get_int(data,("pad_end_"+key).c_str());
            obs_data_release(data);obs_source_release(source);return result;
        };
        const auto initial=read();
        if(initial.seam){QMessageBox::information(this,"Match sample tempo","Restore the original loop before changing its tempo.");return;}
        if(initial.path.isEmpty()){QMessageBox::information(this,"Match sample tempo","Assign a WAV and wait for it to finish preparing first.");return;}
        TimelineTempoInterest interest;interest.configure(true);
        QDialog dialog(this);dialog.setWindowTitle("Match sample tempo");
        auto* form=new QFormLayout(&dialog);
        auto* info=new QLabel(initial.bpm>0?
            QString("Source estimate: %1 BPM · confidence score %2 · %3 reliable intervals.")
                .arg(initial.bpm,0,'f',2).arg(initial.confidence,0,'f',2).arg(initial.intervals):
            QString("No reliable tempo estimate. Enter the original sample BPM manually."));
        info->setWordWrap(true);form->addRow(info);
        if(initial.bpm>0&&std::isfinite(initial.secondary)&&initial.secondary>=40&&initial.secondary<=240){
            auto* alt=new QLabel(QString("Alternative metrical candidate: %1 BPM.").arg(initial.secondary,0,'f',2));
            alt->setWordWrap(true);form->addRow(alt);
        }
        auto* original=new QDoubleSpinBox;original->setObjectName("padOriginalBpm");
        auto* target=new QDoubleSpinBox;target->setObjectName("padTargetBpm");
        for(auto* spin:{original,target}){spin->setRange(0,480);spin->setDecimals(2);spin->setSuffix(" BPM");spin->setSpecialValueText("Enter BPM");}
        original->setValue(initial.bpm>0?initial.bpm:0);
        target->setValue(original->value());
        form->addRow("Original WAV tempo",original);form->addRow("Target tempo",target);
        auto* timeline=new QPushButton("Use current Timeline BPM");timeline->setObjectName("padUseTimelineBpm");form->addRow(timeline);
        auto* summary=new QLabel;summary->setObjectName("padTempoResult");summary->setWordWrap(true);form->addRow(summary);
        auto* buttons=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel);form->addRow(buttons);
        auto update=[&]{
            const auto ratio=pad_tempo_duration(original->value(),target->value());
            summary->setText(ratio?QString("Duration: %1% · approximate resulting tempo: %2 BPM. Applying reloads the sample set and stops active voices.")
                .arg(ratio).arg(original->value()*100/ratio,0,'f',2):
                QString("Enter both tempos (20–480 BPM); duration must be within 50–200%."));
            buttons->button(QDialogButtonBox::Ok)->setEnabled(ratio!=0);
        };
        auto refreshClock=[&]{
            const auto bpm=timeline_tempo_bpm();
            timeline->setEnabled(bpm>=20&&bpm<=480);
            timeline->setText(bpm>=20&&bpm<=480?QString("Use Timeline: %1 BPM").arg(bpm,0,'f',2):QString("Timeline BPM unavailable"));
        };
        QTimer timer;connect(&timer,&QTimer::timeout,&dialog,refreshClock);timer.start(100);
        connect(timeline,&QPushButton::clicked,&dialog,[&]{
            const auto bpm=timeline_tempo_bpm();if(bpm>=20&&bpm<=480)target->setValue(bpm);
        });
        connect(original,qOverload<double>(&QDoubleSpinBox::valueChanged),&dialog,[&](double){update();});
        connect(target,qOverload<double>(&QDoubleSpinBox::valueChanged),&dialog,[&](double){update();});
        connect(buttons,&QDialogButtonBox::accepted,&dialog,&QDialog::accept);
        connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
        update();refreshClock();
        if(dialog.exec()!=QDialog::Accepted)return;
        const auto ratio=pad_tempo_duration(original->value(),target->value());
        const auto current=read();
        if(!ratio||current.path!=initial.path||current.revision!=initial.revision||current.stretch!=initial.stretch||current.start!=initial.start||current.end!=initial.end||current.seam!=initial.seam){
            QMessageBox::information(this,"Match sample tempo","Sample, trim or duration changed. Try again.");return;
        }
        auto* source=acquire();if(!source)return;
        auto* data=obs_data_create();
        obs_data_set_int(data,("pad_stretch_"+std::to_string(slot)).c_str(),ratio);
        obs_source_update(source,data);obs_data_release(data);obs_source_release(source);refresh();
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
        auto* stretch=new QSpinBox;stretch->setObjectName("padStretch");stretch->setRange(50,200);stretch->setSuffix("%");
        stretch->setValue(int(std::clamp<int64_t>(obs_data_get_int(data,("pad_stretch_"+key).c_str()),50,200)));
        stretch->setToolTip("Duration of trimmed sample; pitch preserved. Changing duration prepares samples again and stops current voices.");
        auto* mode=new QComboBox;mode->setObjectName("padMode");
        mode->addItems({"One-shot","Gate (hold)","Toggle (start/stop)","Loop (start/stop)"});
        mode->setCurrentIndex(int(std::clamp<int64_t>(obs_data_get_int(data,("pad_mode_"+key).c_str()),0,3)));
        auto* color=new QLineEdit; color->setObjectName("padColor");color->setPlaceholderText("Theme default");color->setMaxLength(7);
        color->setValidator(new QRegularExpressionValidator(QRegularExpression("#[0-9a-fA-F]{6}"),color));
        const auto savedColor=padColor(QString::fromUtf8(obs_data_get_string(data,("pad_color_"+key).c_str())));
        if(savedColor.isValid())color->setText(savedColor.name());
        auto* colorRow=new QWidget;auto* colorLayout=new QHBoxLayout(colorRow);colorLayout->setContentsMargins(0,0,0,0);
        auto* picker=new QPushButton("Choose…");auto* reset=new QPushButton("Reset");
        colorLayout->addWidget(color,1);colorLayout->addWidget(picker);colorLayout->addWidget(reset);
        connect(picker,&QPushButton::clicked,&dialog,[&dialog,color]{auto current=padColor(color->text());auto chosen=QColorDialog::getColor(current.isValid()?current:dialog.palette().color(QPalette::Button),&dialog,"Pad color");if(chosen.isValid())color->setText(chosen.name());});
        connect(reset,&QPushButton::clicked,color,&QLineEdit::clear);
        auto* icon=new QComboBox;icon->setObjectName("padIcon");
        for(const auto& item:padIcons)icon->addItem(padIcon(item.id,dialog.palette().color(QPalette::Text)),item.label,item.id);
        QByteArray custom=obs_data_get_string(data,("pad_icon_png_"+key).c_str());
        QByteArray svg=obs_data_get_string(data,("pad_icon_svg_"+key).c_str());
        auto* tint=new QCheckBox("Use pad text color");tint->setObjectName("padIconTint");
        tint->setChecked(obs_data_get_bool(data,("pad_icon_tint_"+key).c_str()));
        auto addCustom=[&]{
            QIcon preview;
#ifdef HYPERDSP_WITH_PAD_SVG
            if(!svg.isEmpty())preview=padsvg::icon(padsvg::decode(svg),tint->isChecked(),dialog.palette().color(QPalette::Text));
#endif
            if(preview.isNull()&&svg.isEmpty()){const auto image=decodeStoredIcon(custom);if(!image.isNull())preview=QIcon(QPixmap::fromImage(image));}
            tint->setEnabled(!svg.isEmpty()&&!preview.isNull());
            if(preview.isNull())return;
            int idx=icon->findData("custom");auto label=svg.isEmpty()?"Custom image":"Custom SVG";
            if(idx<0){icon->addItem(preview,label,"custom");}
            else {icon->setItemIcon(idx,preview);icon->setItemText(idx,label);}
        };
        connect(tint,&QCheckBox::toggled,&dialog,[&]{addCustom();});
        addCustom();
        icon->setCurrentIndex(std::max(0,icon->findData(QString::fromUtf8(obs_data_get_string(data,("pad_icon_"+key).c_str())))));
        auto* iconRow=new QWidget;auto* iconLayout=new QHBoxLayout(iconRow);iconLayout->setContentsMargins(0,0,0,0);
        auto* import=new QPushButton("Import…");import->setObjectName("padImportIcon");
        auto* remove=new QPushButton("Remove image");remove->setObjectName("padRemoveIcon");
        remove->setEnabled(icon->findData("custom")>=0);
        iconLayout->addWidget(icon,1);iconLayout->addWidget(import);iconLayout->addWidget(remove);
        connect(import,&QPushButton::clicked,&dialog,[&]{
            QFileDialog files(&dialog,"Import pad icon");files.setOption(QFileDialog::DontUseNativeDialog);files.setFileMode(QFileDialog::ExistingFile);
            #ifdef HYPERDSP_WITH_PAD_SVG
            files.setNameFilter("Icons (*.svg *.png *.jpg *.jpeg *.webp *.bmp *.gif)");
#else
            files.setNameFilter("Images (*.png *.jpg *.jpeg *.webp *.bmp *.gif)");
#endif
            if(files.exec()!=QDialog::Accepted||files.selectedFiles().isEmpty())return;
            const auto path=files.selectedFiles().front();
#ifdef HYPERDSP_WITH_PAD_SVG
            if(QFileInfo(path).suffix().compare("svg",Qt::CaseInsensitive)==0){
                QFile file(path);QByteArray bytes;
                if(file.open(QIODevice::ReadOnly)&&file.size()<=padsvg::maxBytes)bytes=file.readAll();
                if(!padsvg::valid(bytes)){QMessageBox::warning(&dialog,"Pad icon","Use a self-contained static SVG icon under 64 KiB. External assets and advanced SVG features are not supported.");return;}
                svg=bytes.toBase64();custom.clear();tint->setChecked(false);addCustom();icon->setCurrentIndex(icon->findData("custom"));remove->setEnabled(true);return;
            }
#endif
            auto bytes=importIcon(path);
            if(bytes.isEmpty()){QMessageBox::warning(&dialog,"Pad icon","Could not import image. Use a supported image under 8 MiB and 4096 pixels per side.");return;}
            custom=std::move(bytes);svg.clear();tint->setChecked(false);addCustom();icon->setCurrentIndex(icon->findData("custom"));remove->setEnabled(true);
        });
        connect(remove,&QPushButton::clicked,&dialog,[&]{int idx=icon->findData("custom");if(idx>=0){const bool selected=icon->currentIndex()==idx;icon->removeItem(idx);if(selected)icon->setCurrentIndex(0);}custom.clear();svg.clear();tint->setChecked(false);tint->setEnabled(false);remove->setEnabled(false);});
        obs_data_release(data);
        end->setMinimum(start->value()+.1);
        connect(start,qOverload<double>(&QDoubleSpinBox::valueChanged),end,[end](double v){end->setMinimum(v+.1);});
        form->addRow("Playback",mode);form->addRow("Duration (pitch preserved)",stretch);form->addRow("Gain",gain);form->addRow("Trim start",start);form->addRow("Trim end",end);form->addRow("Choke group",choke);form->addRow("Color",colorRow);form->addRow("Icon",iconRow);form->addRow("",tint);
        auto* buttons=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel);
        connect(buttons,&QDialogButtonBox::accepted,&dialog,&QDialog::accept);connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);form->addRow(buttons);
        connect(color,&QLineEdit::textChanged,&dialog,[buttons,color]{buttons->button(QDialogButtonBox::Ok)->setEnabled(color->text().isEmpty()||color->hasAcceptableInput());});
        if(dialog.exec()!=QDialog::Accepted)return;
        s=acquire();if(!s)return;
        data=obs_source_get_settings(s);
        const bool seam=obs_data_get_bool(data,("pad_loop_seam_"+key).c_str());
        const bool changedRegion=qRound(start->value()*10)!=obs_data_get_int(data,("pad_start_"+key).c_str())||
            qRound(end->value()*10)!=obs_data_get_int(data,("pad_end_"+key).c_str())||
            stretch->value()!=obs_data_get_int(data,("pad_stretch_"+key).c_str());
        obs_data_release(data);
        if(seam&&changedRegion){
            obs_source_release(s);QMessageBox::information(this,"Pad settings","Use Prepare loop region to preview new loop bounds or restore the original loop first.");return;
        }
        data=obs_data_create();
        obs_data_set_double(data,("pad_gain_"+key).c_str(),gain->value()/100.);
        obs_data_set_int(data,("pad_start_"+key).c_str(),qRound(start->value()*10));
        obs_data_set_int(data,("pad_end_"+key).c_str(),qRound(end->value()*10));
        obs_data_set_int(data,("pad_choke_"+key).c_str(),choke->value());
        obs_data_set_int(data,("pad_mode_"+key).c_str(),mode->currentIndex());
        obs_data_set_int(data,("pad_stretch_"+key).c_str(),stretch->value());
        const auto selectedColor=padColor(color->text());
        obs_data_set_string(data,("pad_color_"+key).c_str(),selectedColor.isValid()?selectedColor.name().toUtf8().constData():"");
        obs_data_set_string(data,("pad_icon_"+key).c_str(),icon->currentData().toString().toUtf8().constData());
        obs_data_set_string(data,("pad_icon_png_"+key).c_str(),custom.constData());
        obs_data_set_string(data,("pad_icon_svg_"+key).c_str(),svg.constData());
        obs_data_set_bool(data,("pad_icon_tint_"+key).c_str(),tint->isChecked());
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
        auto* slice=menu.addAction("Slice assigned sample…");
        auto* spectral=menu.addAction("Spectral slice sample…");
        auto* tempo=menu.addAction("Match sample tempo…");
        auto* seam=menu.addAction("Prepare crossfade loop…");
        auto* region=menu.addAction("Prepare loop region…");
        auto* restore=menu.addAction("Restore original loop…");
        menu.addSeparator();auto* midi=menu.addAction("Learn MIDI note…");auto* cancel=menu.addAction("Cancel MIDI learn");
        auto* clear=menu.addAction("Clear pad");
        auto* chosen=menu.exec(QCursor::pos());
        if(chosen==local){auto path=QFileDialog::getOpenFileName(this,"Assign sample",QString(),"WAV audio (*.wav)");if(!path.isEmpty())assignPath(slot,path);}
#ifdef HYPERDSP_WITH_SOUNDCN
        else if(chosen==library){QPointer<Panel> safe(this);open_soundcn_browser(this,[safe,slot](const QString& path){if(safe)safe->assignPath(slot,path);});}
#endif
        else if(chosen==edit)editPad(slot);
        else if(chosen==slice)slicePad(slot);
        else if(chosen==spectral)slicePad(slot,true);
        else if(chosen==tempo)matchTempo(slot);
        else if(chosen==seam)prepareLoop(slot,false);
        else if(chosen==region)prepareRegionLoop(slot);
        else if(chosen==restore)prepareLoop(slot,true);
        else if(chosen==midi&&bank_==selectedBank)learn(i);else if(chosen==cancel)learn(-1);
        else if(chosen==clear)assignPath(slot,QString());
    }
    void refresh(){
        auto* s=acquire();
        if(!s){setEnabled(false);status_->setText("Source removed");return;}
        auto* data=obs_source_get_settings(s);
        bank_=int(std::clamp<int64_t>(obs_data_get_int(data,"pad_bank"),0,3));
        {QSignalBlocker block(banks_);banks_->setCurrentIndex(bank_);}
        const int timing=int(std::clamp<int64_t>(obs_data_get_int(data,"pad_quantize"),0,3));
        {QSignalBlocker block(quantize_);quantize_->setCurrentIndex(timing);}
        calldata_t q;calldata_init(&q);int queued=0;bool clockReady=false;
        if(proc_handler_call(obs_source_get_proc_handler(s),"hyperdsp_pad_quantize_status_v1",&q)){
            queued=int(calldata_int(&q,"queued"));clockReady=calldata_bool(&q,"clock_ready");
        }
        calldata_free(&q);
        bool active=obs_source_active(s)&&obs_source_enabled(s);
        status_->setText(active?"Click to play · Right-click to assign samples":"Source inactive · Right-click to assign samples");
        if(active&&timing)status_->setText(clockReady?"Timeline synchronized · Queued hits launch on grid":"Timeline clock stopped or unavailable · Hits not queued");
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
            applyPadAppearance(pads_[i],QString::fromUtf8(obs_data_get_string(data,("pad_color_"+suffix).c_str())),QString::fromUtf8(obs_data_get_string(data,("pad_icon_"+suffix).c_str())),QByteArray(obs_data_get_string(data,("pad_icon_png_"+suffix).c_str())),QByteArray(obs_data_get_string(data,("pad_icon_svg_"+suffix).c_str())),obs_data_get_bool(data,("pad_icon_tint_"+suffix).c_str()));
            pads_[i]->setMinimumHeight(std::max(64,3*pads_[i]->fontMetrics().lineSpacing()+16));
            pads_[i]->setText(QString("%1%2\n%3\n%4").arg(QChar('A'+bank_)).arg(i+1,2,10,QChar('0')).arg(label.left(24)).arg(armed==i?QString("Learning…"):(queued&(1<<i)?QString("Queued"):mapping)));
            pads_[i]->setToolTip((path.isEmpty()?QString("Assign a sample with right-click"):path+(ready?"":" · Loading or unavailable"))+"\n"+mapping+(obs_data_get_bool(data,("pad_loop_seam_"+suffix).c_str())?"\nPrepared crossfade cycle · right-click to restore original":""));
        }
        obs_data_release(data);obs_source_release(s);
    }
protected:
    void hideEvent(QHideEvent* event)override{releaseHeld();learn(-1,false);QWidget::hideEvent(event);}
public:
    explicit Panel(obs_source_t* s):weak_(obs_source_get_weak_source(s)){
        held_.fill(-1);
        auto* layout=new QVBoxLayout(this);status_=new QLabel;status_->setWordWrap(true);layout->addWidget(status_);
        banks_=new QComboBox; banks_->setObjectName("hyperdspPadBank");banks_->setAccessibleName("Sound Pad bank");
        banks_->addItems({"Bank A","Bank B","Bank C","Bank D"});layout->addWidget(banks_);
        connect(banks_,qOverload<int>(&QComboBox::currentIndexChanged),this,[this](int bank){selectBank(bank);});
        quantize_=new QComboBox;quantize_->setObjectName("hyperdspPadQuantize");quantize_->setAccessibleName("Pad launch timing");
        quantize_->addItems({"Immediate","Timeline · Next sixteenth","Timeline · Next beat","Timeline · Next bar"});
        layout->addWidget(quantize_);
        connect(quantize_,qOverload<int>(&QComboBox::currentIndexChanged),this,[this](int timing){
            auto* s=acquire();if(!s)return;auto* data=obs_data_create();
            obs_data_set_int(data,"pad_quantize",timing);obs_source_update(s,data);obs_data_release(data);obs_source_release(s);refresh();
        });
        auto* grid=new QGridLayout;layout->addLayout(grid);
        for(int i=0;i<16;++i){
            auto* b=new PadButton; pads_[i]=b;b->setObjectName(QString("hyperdspPad%1").arg(i));b->setMinimumHeight(std::max(64,3*b->fontMetrics().lineSpacing()+16));
            b->setContextMenuPolicy(Qt::CustomContextMenu);
            connect(b,&QPushButton::pressed,this,[this,i]{press(i);});
            connect(b,&QPushButton::released,this,[this,i]{release(i);});
            connect(b,&QPushButton::customContextMenuRequested,this,[this,i]{assign(i);});
            grid->addWidget(b,i/4,i%4);
        }
        auto* stop=new QPushButton("Stop all");layout->addWidget(stop);
        connect(stop,&QPushButton::clicked,this,[this]{auto* s=acquire();if(s){calldata_t d;calldata_init(&d);proc_handler_call(obs_source_get_proc_handler(s),"hyperdsp_pad_stop_v1",&d);calldata_free(&d);obs_source_release(s);}});
        connect(&timer_,&QTimer::timeout,this,[this]{if(isVisible())refresh();});timer_.start(250);refresh();
    }
    ~Panel()override{releaseHeld();learn(-1,false);obs_weak_source_release(weak_);}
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
