#pragma once
// Generic normalized nodes and directed connections; no processing graph ownership.
#include <QWidget>
#include <QPainter>
#include <QVector>
#include <QLineF>
#include <QPolygonF>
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
protected:
    void paintEvent(QPaintEvent*)override{
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);auto pal=palette();
        p.setPen(Qt::NoPen);p.setBrush(pal.base());p.drawRoundedRect(rect().adjusted(1,1,-1,-1),5,5);
        auto r=QRectF(rect()).adjusted(30,18,-30,-18);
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
            p.setPen(pal.mid().color());p.setBrush(pal.button());p.drawRoundedRect(box,4,4);
            p.setPen(pal.buttonText().color());p.drawText(box,Qt::AlignCenter,nodes_[i].label);
        }
    }
private:
    QVector<Node> nodes_;QVector<Edge> edges_;
};
}
