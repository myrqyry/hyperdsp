#pragma once
// Generic normalized nodes and directed connections; no processing graph ownership.
#include <QWidget>
#include <QPainter>
#include <QVector>
#include <QLineF>
#include <QPolygonF>
#include <QMouseEvent>
#include <QKeyEvent>
#include <QFocusEvent>
#include <functional>
#include <algorithm>
#include <cmath>
namespace hyperdsp::ui {
class SignalDiagram final:public QWidget {
public:
    struct Node{QPointF position;QString label;};
    struct Edge{int from,to;};
    explicit SignalDiagram(QWidget* parent=nullptr):QWidget(parent){setMinimumSize(220,130);setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Preferred);}
    QSize sizeHint()const override{return {400,145};}
    void setGraph(QVector<Node> nodes,QVector<Edge> edges){nodes_=std::move(nodes);edges_=std::move(edges);update();}
    const QVector<Edge>& edges()const{return edges_;}
    QPointF nodeCenter(int i)const{
        if(i<0||i>=nodes_.size())return {};
        auto r=QRectF(rect()).adjusted(30,18,-30,-bottomInset_);
        return {r.left()+nodes_[i].position.x()*r.width(),r.top()+nodes_[i].position.y()*r.height()};
    }
    void setBottomInset(int pixels){bottomInset_=std::clamp(pixels,18,48);update();}
    void setSelection(int i){selected_=i;update();}
    void setSelectableCount(int count){selectable_=count;}
    void setNodeAction(std::function<void(int)> action,int selectable=-1){
        action_=std::move(action);selectable_=selectable;
        setFocusPolicy(action_?Qt::StrongFocus:Qt::NoFocus);
        if(action_)setAccessibleName("Signal diagram: arrow keys select operator");
    }

protected:
    void focusInEvent(QFocusEvent* e)override{QWidget::focusInEvent(e);update();}
    void focusOutEvent(QFocusEvent* e)override{QWidget::focusOutEvent(e);update();}
    void keyPressEvent(QKeyEvent* e)override{
        const int count=selectable_<0?int(nodes_.size()):std::min(selectable_,int(nodes_.size()));
        if(action_&&count>0){
            int step=0;
            if(e->key()==Qt::Key_Right||e->key()==Qt::Key_Down)step=1;
            else if(e->key()==Qt::Key_Left||e->key()==Qt::Key_Up)step=-1;
            if(step){const int index=selected_<0||selected_>=count?(step>0?0:count-1):(selected_+step+count)%count;action_(index);e->accept();return;}
        }
        QWidget::keyPressEvent(e);
    }
    void mousePressEvent(QMouseEvent* e)override{
        const int count=selectable_<0?int(nodes_.size()):std::min(selectable_,int(nodes_.size()));
        if(e->button()==Qt::LeftButton&&action_)for(int i=0;i<count;++i)
            if(QRectF(nodeCenter(i)-QPointF(19,11),QSizeF(38,22)).contains(e->position())){
                action_(i);e->accept();return;
            }
        QWidget::mousePressEvent(e);
    }
    void paintEvent(QPaintEvent*)override{
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);auto pal=palette();
        p.setPen(Qt::NoPen);p.setBrush(pal.base());p.drawRoundedRect(rect().adjusted(1,1,-1,-1),5,5);
        auto r=QRectF(rect()).adjusted(30,18,-30,-bottomInset_);
        auto center=[&](int i){return QPointF(r.left()+nodes_[i].position.x()*r.width(),r.top()+nodes_[i].position.y()*r.height());};
        p.setPen(QPen(pal.highlight().color(),1.6));
        for(auto e:edges_)if(e.from>=0&&e.to>=0&&e.from<nodes_.size()&&e.to<nodes_.size()){
            auto a=center(e.from),b=center(e.to);auto delta=b-a;double len=std::hypot(delta.x(),delta.y());
            if(len<1)continue;auto unit=delta/len;auto side=QPointF(-unit.y(),unit.x());
            a+=unit*17;b-=unit*18;p.drawLine(a,b);
            p.drawLine(b,b-unit*6+side*3);p.drawLine(b,b-unit*6-side*3);
        }
        for(int i=0;i<nodes_.size();++i){
            auto c=center(i);QRectF box(c-QPointF(19,11),QSizeF(38,22));
            p.setPen(i==selected_?pal.highlight().color():pal.mid().color());p.setBrush(i==selected_?pal.highlight():pal.button());p.drawRoundedRect(box,4,4);
            p.setPen(i==selected_?pal.highlightedText().color():pal.buttonText().color());p.drawText(box,Qt::AlignCenter,nodes_[i].label);
            if(hasFocus()&&i==selected_){p.setBrush(Qt::NoBrush);p.setPen(QPen(pal.highlight().color(),2));p.drawRoundedRect(box.adjusted(-3,-3,3,3),5,5);}
        }
    }
private:
    QVector<Node> nodes_;QVector<Edge> edges_;
    int selected_=-1,bottomInset_=18,selectable_=-1;std::function<void(int)> action_;
};
}
