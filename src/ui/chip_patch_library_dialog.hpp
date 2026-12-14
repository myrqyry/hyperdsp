#pragma once
#include "chip_patch_library.hpp"
#include <QCheckBox>
#include <QDialog>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QSignalBlocker>
#include <QVBoxLayout>
#include <QApplication>
namespace hyperdsp::ui {
class ChipPatchLibraryDialog final:public QDialog {
    ChipKind chip_;
    ChipPatchLibrary storage_;
    ChipPatchLibrary::Entries entries_;
    QLineEdit *path_,*search_,*game_,*category_;
    QCheckBox* favorites_;
    QListWidget* list_;
    QLabel *details_,*status_;
    QPushButton *favorite_,*stage_;
    std::function<bool(const ImportedChipPatch&,const QString&)> stageAction_;
    struct Choice {QString key;size_t alias;};
    std::vector<Choice> choices_;
    bool available_=false;
    static QString label(const ChipPatchAlias& a){
        return a.name+" · "+QFileInfo(a.bank).fileName()+
            (a.game.isEmpty()?"":" · "+a.game)+(a.category.isEmpty()?"":" · "+a.category);
    }
    static bool matches(const ChipPatchAlias& a,const QStringList& words){
        auto haystack=a.label()+" "+a.bank;
        for(auto& w:words)if(!haystack.contains(w,Qt::CaseInsensitive))return false;
        return true;
    }
    void refresh(const QString& keep={}){
        QSignalBlocker block(list_);list_->clear();choices_.clear();int selected=-1;
        const auto words=search_->text().simplified().split(' ',Qt::SkipEmptyParts);
        struct Match {Choice choice;QString label;bool favorite;};
        std::vector<Match> rows;
        for(auto it=entries_.cbegin();it!=entries_.cend();++it){
            const auto& e=it.value();
            if(e.chip!=chip_||(favorites_->isChecked()&&!e.favorite))continue;
            auto match=std::find_if(e.aliases.begin(),e.aliases.end(),[&](const auto& a){return matches(a,words);});
            if(match==e.aliases.end())continue;
            auto text=label(*match);
            if(match->partial)text+=" [partial]";
            if(e.aliases.size()>1)text+=QString("  (+%1 origins)").arg(e.aliases.size()-1);
            rows.push_back({{it.key(),size_t(match-e.aliases.begin())},std::move(text),e.favorite});
        }
        std::sort(rows.begin(),rows.end(),[](const Match& a,const Match& b){
            if(a.favorite!=b.favorite)return a.favorite>b.favorite;
            const int order=QString::compare(a.label,b.label,Qt::CaseInsensitive);
            return order==0?a.choice.key<b.choice.key:order<0;
        });
        for(const auto& row:rows){
            if(row.choice.key==keep)selected=int(choices_.size());
            choices_.push_back(row.choice);
            list_->addItem((row.favorite?QString::fromUtf8("★ "):QString())+row.label);
        }
        if(selected<0&&!choices_.empty())selected=0;
        list_->setCurrentRow(selected);
        selection();
    }
    const Choice* current()const{
        int row=list_->currentRow();return row>=0&&size_t(row)<choices_.size()?&choices_[size_t(row)]:nullptr;
    }
    void selection(){
        const auto* choice=current();favorite_->setEnabled(available_&&choice);stage_->setEnabled(available_&&choice);
        if(!choice){details_->setText(QString("%1 matching patches").arg(choices_.size()));return;}
        auto it=entries_.constFind(choice->key);
        if(it==entries_.cend())return;
        const auto& entry=it.value();const auto& a=entry.aliases[choice->alias];
        favorite_->setText(entry.favorite?"Remove favorite":"Add favorite");
        QString text=QString("%1 matching patches · %2 origin labels\n%3\n%4").arg(choices_.size()).arg(entry.aliases.size()).arg(label(a),a.bank);
        if(a.partial)text+="\nPartial import: unsupported original settings omitted.";
        for(size_t i=0,shown=0;i<entry.aliases.size()&&shown<4;++i){
            if(i==choice->alias)continue;
            text+="\nAlso: "+label(entry.aliases[i]);++shown;
        }
        if(entry.aliases.size()>5)text+="\nSearch by bank or game to select another origin.";
        details_->setText(text);
    }
    void load(){
        QString error;available_=storage_.load(entries_,error);
        status_->setText(available_?"Local library · only patches for the current chip are shown.":error);
        refresh();
    }
    void add(){
        QString error;ChipPatchLibrary::ImportResult report;
        QApplication::setOverrideCursor(Qt::WaitCursor);
        const bool ok=storage_.importPath(path_->text().trimmed(),chip_,game_->text().trimmed(),category_->text().trimmed(),entries_,report,error);
        QApplication::restoreOverrideCursor();
        if(!ok){status_->setText(error);return;}
        available_=true;refresh();
        QString text=QString("Read %1 banks · %2 patch entries · %3 new recipes · %4 new origin labels · %5 skipped")
            .arg(report.files).arg(report.patches).arg(report.added).arg(report.aliases).arg(report.skipped);
        if(report.capped)text+=" · import limit reached";
        if(!report.errors.isEmpty())text+="\n"+report.errors.join("\n");
        status_->setText(text);
    }
public:
    ChipPatchLibraryDialog(ChipKind chip,QString initialPath,std::function<bool(const ImportedChipPatch&,const QString&)> action,QWidget* parent=nullptr)
        :QDialog(parent),chip_(chip),storage_(ChipPatchLibrary::defaultRoot()),stageAction_(std::move(action)){
        setObjectName("chipPatchLibrary");setWindowTitle("Chip Lab · Patch library");
        setAttribute(Qt::WA_DeleteOnClose);resize(680,570);
        auto* layout=new QVBoxLayout(this);
        auto* target=new QLabel(QString("Target: %1").arg(QString::fromUtf8(chip_names[unsigned(chip_)])));layout->addWidget(target);
        auto* row=new QHBoxLayout;path_=new QLineEdit(initialPath);path_->setObjectName("chipLibraryPath");path_->setPlaceholderText("Local file or folder");
        auto* file=new QPushButton("File…"),*folder=new QPushButton("Folder…"),*import=new QPushButton("Import");
        import->setObjectName("chipLibraryImport");row->addWidget(path_,1);row->addWidget(file);row->addWidget(folder);row->addWidget(import);layout->addLayout(row);
        auto* tags=new QHBoxLayout;game_=new QLineEdit;game_->setObjectName("chipLibraryGame");game_->setPlaceholderText("Game tag (optional)");
        category_=new QLineEdit;category_->setObjectName("chipLibraryCategory");category_->setPlaceholderText("Instrument category (optional)");
        game_->setMaxLength(128);category_->setMaxLength(128);tags->addWidget(game_);tags->addWidget(category_);layout->addLayout(tags);
        auto* filter=new QHBoxLayout;search_=new QLineEdit;search_->setObjectName("chipLibrarySearch");search_->setPlaceholderText("Search instrument, game, bank, category");
        favorites_=new QCheckBox("Favorites only");favorites_->setObjectName("chipLibraryFavoritesOnly");
        filter->addWidget(search_,1);filter->addWidget(favorites_);layout->addLayout(filter);
        list_=new QListWidget;list_->setObjectName("chipLibraryList");list_->setUniformItemSizes(true);layout->addWidget(list_,1);
        details_=new QLabel;details_->setWordWrap(true);details_->setTextFormat(Qt::PlainText);layout->addWidget(details_);
        status_=new QLabel;status_->setWordWrap(true);status_->setTextFormat(Qt::PlainText);layout->addWidget(status_);
        auto* buttons=new QHBoxLayout;favorite_=new QPushButton("Add favorite");favorite_->setObjectName("chipLibraryFavorite");
        stage_=new QPushButton("Stage selected patch");stage_->setObjectName("chipLibraryStage");auto* reload=new QPushButton("Reload library");
        buttons->addWidget(reload);buttons->addStretch();buttons->addWidget(favorite_);buttons->addWidget(stage_);layout->addLayout(buttons);
        connect(file,&QPushButton::clicked,this,[this]{auto f=QFileDialog::getOpenFileName(this,"Choose a patch bank",path_->text(),"FM patches (*.opm *.tfi *.vgi *.vgm *.vgz)");if(!f.isEmpty())path_->setText(f);});
        connect(folder,&QPushButton::clicked,this,[this]{auto f=QFileDialog::getExistingDirectory(this,"Choose a patch folder",path_->text());if(!f.isEmpty())path_->setText(f);});
        connect(import,&QPushButton::clicked,this,[this]{add();});
        connect(reload,&QPushButton::clicked,this,[this]{load();});
        connect(search_,&QLineEdit::textChanged,this,[this]{refresh();});
        connect(favorites_,&QCheckBox::toggled,this,[this]{refresh();});
        connect(list_,&QListWidget::currentRowChanged,this,[this]{selection();});
        connect(favorite_,&QPushButton::clicked,this,[this]{
            auto* c=current();if(!c)return;auto key=c->key;QString error;
            const bool favorite=!entries_.value(key).favorite;
            if(!storage_.favorite(key,favorite,entries_,error)){status_->setText(error);return;}
            refresh(key);status_->setText(favorite?"Favorite saved.":"Favorite removed.");
        });
        connect(stage_,&QPushButton::clicked,this,[this]{
            auto* c=current();if(!c)return;auto it=entries_.constFind(c->key);if(it==entries_.cend())return;
            const auto& a=it->aliases[c->alias];
            ImportedChipPatch p{a.name.toStdString(),it->settings,a.partial};
            if(stageAction_(p,label(a)+(a.partial?" [partial]":"")))close();
            else status_->setText("Target chip changed. Reopen the library for the current chip.");
        });
        connect(list_,&QListWidget::itemDoubleClicked,this,[this]{stage_->click();});
        load();
    }
};
}
