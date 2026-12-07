#pragma once
#include <QWidget>
#include <QGridLayout>
#include <QPushButton>
#include <QLabel>
#include <QSignalBlocker>
#include <functional>
#include <vector>
namespace hyperdsp::ui {
class StepGrid final:public QWidget{
    unsigned rows_,columns_;
    std::vector<QPushButton*> cells_;
    std::vector<QLabel*> headers_;
    std::function<void(unsigned,unsigned,bool)> action_;
public:
    StepGrid(unsigned rows,unsigned columns,QWidget* parent=nullptr):QWidget(parent),rows_(rows),columns_(columns){
        auto* layout=new QGridLayout(this);layout->setContentsMargins(0,0,0,0);layout->setSpacing(2);
        auto column=[](unsigned c){return int(c+1+c/4);};
        for(unsigned c=4;c<columns_;c+=4)layout->setColumnMinimumWidth(column(c)-1,8);
        for(unsigned c=0;c<columns_;++c){auto* label=new QLabel(QString::number(c+1));label->setAlignment(Qt::AlignCenter);layout->addWidget(label,0,column(c));headers_.push_back(label);}
        for(unsigned r=0;r<rows_;++r){
            layout->addWidget(new QLabel(QString::number(r+1)),r+1,0);
            for(unsigned c=0;c<columns_;++c){
                auto* b=new QPushButton("·");b->setCheckable(true);b->setAutoDefault(false);b->setMinimumWidth(28);
                b->setObjectName(QString("songStep%1_%2").arg(r).arg(c));b->setAccessibleName(QString("Track %1, step %2").arg(r+1).arg(c+1));
                layout->addWidget(b,r+1,column(c));cells_.push_back(b);
                connect(b,&QPushButton::clicked,this,[this,r,c](bool on){if(action_)action_(r,c,on);});
            }
        }
    }
    void setAction(std::function<void(unsigned,unsigned,bool)> action){action_=std::move(action);}
    void setCell(unsigned row,unsigned column,bool on,const QString& text){
        if(row>=rows_||column>=columns_)return;
        auto* b=cells_[row*columns_+column];QSignalBlocker block(b);b->setChecked(on);b->setText(text);
    }
    void setPlayhead(int column){
        for(unsigned i=0;i<columns_;++i){auto* l=headers_[i];auto f=l->font();f.setBold(int(i)==column);l->setFont(f);l->setText(int(i)==column?"▼":QString::number(i+1));}
    }
};
}
