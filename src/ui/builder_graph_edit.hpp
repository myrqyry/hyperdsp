#pragma once
#include "builder_storage.hpp"
#include <algorithm>
#include <functional>
#include <set>

namespace hyperdsp::builder_edit {
// These helpers operate only on a draft copy. They check topology and limits
// without instantiating third-party DSP. Apply remains the authoritative
// parameter/format/host validation boundary.
inline bool ranks(const QJsonObject& graph,std::vector<int>& depth,QString& error){
    const auto nodes=graph.value("nodes").toArray();
    const int count=int(nodes.size()),out=graph.value("output").toInt(-3);
    auto fail=[&](const char* why){error=QString::fromUtf8(why);return false;};
    if(graph.value("schema")!=1||!graph.value("nodes").isArray()||count>16||
       QJsonDocument(graph).toJson(QJsonDocument::Compact).size()>65536||
       (count?out<0||out>=count:out!=-1))return fail("Invalid graph or output.");
    depth.assign(count,0);
    int total=0;
    for(const auto& v:nodes){
        const auto n=v.toObject();const auto inputs=n.value("inputs").toArray();
        if(inputs.isEmpty()||inputs.size()>8||(total+=inputs.size())>32)return fail("Invalid input count or connection limit.");
        for(const auto& e:inputs){
            const auto edge=e.toObject();const auto source=edge.value("source"),weight=edge.value("weight");
            int from=source.toInt(-3);
            if(!source.isDouble()||from<-1||from>=count||!weight.isDouble()||
                !std::isfinite(weight.toDouble())||std::abs(weight.toDouble())>4)return fail("Invalid cable source or weight.");
        }
    }
    std::vector<int> visiting(count);
    std::function<bool(int)> visit=[&](int i){
        if(i<0)return true;
        if(visiting[i]==1)return false;
        if(visiting[i]==2)return true;
        visiting[i]=1;int level=0;
        for(auto e:nodes[i].toObject().value("inputs").toArray()){
            int source=e.toObject().value("source").toInt(-3);
            if(!visit(source))return false;
            if(source>=0)level=std::max(level,depth[source]);
        }
        depth[i]=level+1;visiting[i]=2;return true;
    };
    for(int i=0;i<count;++i)if(!visit(i))return fail("Graph contains a cycle.");
    error.clear();return true;
}
inline bool eraseNode(BuilderDocument& doc,int id,QString& error){
    auto graph=doc.graph;auto nodes=graph.value("nodes").toArray();
    std::vector<int> depth;
    if(id<0||id>=nodes.size()||!ranks(graph,depth,error))return false;
    // Refuse malformed imported references instead of silently turning them
    // into another draft. Incomplete but structurally editable controls (e.g.
    // an empty binding list) remain legal until Apply.
    if(graph.contains("controls")&&!graph.value("controls").isArray()){
        error="Malformed controls; correct the draft before removing a node.";return false;
    }
    for(auto v:graph.value("controls").toArray()){
        auto c=v.toObject();
        if(!v.isObject()||!c.value("bindings").isArray()||!c.value("id").isString()){
            error="Malformed control or bindings.";return false;
        }
        for(auto b:c.value("bindings").toArray()){
            const auto n=b.toObject().value("node");const int ref=n.toInt(-3);
            if(!n.isDouble()||ref<0||ref>=nodes.size()){error="Invalid control binding node.";return false;}
        }
    }
    if(graph.contains("routes")&&!graph.value("routes").isArray()){
        error="Malformed routes; correct the draft before removing a node.";return false;
    }
    for(auto v:graph.value("routes").toArray())if(!v.isObject()){
        error="Malformed modulation route.";return false;
    }
    const auto removed=nodes[id].toObject().value("inputs").toArray();
    const int out=graph.value("output").toInt(-3);
    const auto remap=[id](int i){return i>id?i-1:i;};
    if(out==id&&(removed.size()!=1||removed[0].toObject().value("weight").toDouble()!=1.)){
        error="Output has a weighted or mixed input. Insert Gain on the output cable, then remove this node.";return false;
    }
    int nextOut=out==id?removed[0].toObject().value("source").toInt(-3):out;
    if(nextOut<0&&nodes.size()>1){error="Choose another output before removing this node.";return false;}
    QJsonArray next;
    for(int i=0;i<nodes.size();++i)if(i!=id){
        auto node=nodes[i].toObject();const auto inputs=node.value("inputs").toArray();
        // Preserve encounter order, combine overlapping signed routes
        // algebraically, and refuse sums beyond the graph's weight bound.
        std::vector<std::pair<int,double>> merged;
        auto add=[&](int src,double w){
            for(auto& [existing,weight]:merged)if(existing==src){weight+=w;return;}
            merged.emplace_back(src,w);
        };
        bool affected=false;
        for(auto v:inputs){
            const auto e=v.toObject();const int from=e.value("source").toInt(-3);
            if(from==id){
                affected=true;
                for(auto r:removed){const auto upstream=r.toObject();add(upstream.value("source").toInt(-3),e.value("weight").toDouble()*upstream.value("weight").toDouble());}
            }else add(from,e.value("weight").toDouble());
        }
        QJsonArray updated;
        if(affected){
            for(auto [from,w]:merged){
                if(!std::isfinite(w)||std::abs(w)>4){error="Bypassing would exceed the cable weight range (±4). Adjust weights first.";return false;}
                updated.append(QJsonObject{{"source",remap(from)},{"weight",w}});
            }
        }else for(auto v:inputs){
            auto e=v.toObject();e["source"]=remap(e.value("source").toInt(-3));updated.append(e);
        }
        node["inputs"]=updated;next.append(node);
    }
    graph["nodes"]=next;graph["output"]=remap(nextOut);
    // Keep surviving bindings and stable control IDs. Only controls that
    // actually lose their last binding are removed, along with their routes.
    std::set<QString> dropped;
    if(graph.contains("controls")){
        QJsonArray controls;
        for(auto v:graph.value("controls").toArray()){
            auto c=v.toObject();const auto old=c.value("bindings").toArray();QJsonArray bindings;
            for(auto b:old){
                auto binding=b.toObject();int node=binding.value("node").toInt(-3);
                if(node==id)continue;
                binding["node"]=remap(node);bindings.append(binding);
            }
            if(!old.isEmpty()&&bindings.isEmpty()){dropped.insert(c.value("id").toString());continue;}
            c["bindings"]=bindings;controls.append(c);
        }
        graph["controls"]=controls;
    }
    if(graph.contains("routes")){
        QJsonArray routes;
        for(auto v:graph.value("routes").toArray())if(!dropped.contains(v.toObject().value("control").toString()))routes.append(v);
        graph["routes"]=routes;
    }
    if(!ranks(graph,depth,error))return false;
    std::map<int,QPointF> positions;
    for(auto [node,pos]:doc.positions)if(node!=id)positions.emplace(remap(node),pos);
    doc.graph=graph;doc.positions=std::move(positions);return true;
}
inline bool splice(BuilderDocument& doc,int to,int row,const QString& effect,QString& error){
    auto graph=doc.graph;auto nodes=graph.value("nodes").toArray();std::vector<int> depth;
    if(!ranks(graph,depth,error))return false;
    const int id=int(nodes.size());
    if(id>=16){error="16-node limit.";return false;}
    if(effect.isEmpty()){error="Select an effect first.";return false;}
    QJsonObject edge;
    if(to==-2&&row==-1){
        edge={{"source",graph.value("output")},{"weight",1}};
        graph["output"]=id;
    }else if(to>=0&&to<id){
        auto node=nodes[to].toObject();auto inputs=node.value("inputs").toArray();
        if(row<0||row>=inputs.size()){error="Select a cable first.";return false;}
        edge=inputs[row].toObject();inputs[row]=QJsonObject{{"source",id},{"weight",1}};
        node["inputs"]=inputs;nodes[to]=node;
    }else{error="Select a cable first.";return false;}
    nodes.append(QJsonObject{{"effect",effect},{"params",QJsonObject{}},{"inputs",QJsonArray{edge}}});
    graph["nodes"]=nodes;
    if(!ranks(graph,depth,error))return false;
    // Preserve manually placed nodes, and find a nearby free position.
    const auto from=doc.positions.find(edge.value("source").toInt(-3)),dest=doc.positions.find(to);
    QPointF pos(142+(id%3)*188,28+(id/3)*110);
    if(from!=doc.positions.end()&&dest!=doc.positions.end())
        pos=(from->second+dest->second)/2;
    auto overlaps=[&](QPointF point){
        for(const auto& [key,p]:doc.positions)
            if(std::abs(p.x()-point.x())<172&&std::abs(p.y()-point.y())<100)return true;
        return false;
    };
    if(overlaps(pos)){
        const auto base=pos;bool found=false;
        for(int i=1;i<=18&&!found;++i)for(int sign:{1,-1}){
            const auto candidate=base+QPointF(0,sign*i*110);
            if(std::abs(candidate.y())<=5000&&!overlaps(candidate)){pos=candidate;found=true;break;}
        }
        if(!found){error="No room near the selected cable. Arrange nodes first.";return false;}
    }
    doc.graph=graph;doc.positions[id]=pos;return true;
}
inline bool layout(BuilderDocument& doc,QString& error){
    std::vector<int> depth;if(!ranks(doc.graph,depth,error))return false;
    const int max=depth.empty()?0:*std::max_element(depth.begin(),depth.end());
    std::vector<int> count(max+1),row(max+1);
    for(int rank:depth)++count[rank];
    doc.positions.clear();doc.positions[-1]={10,28};
    for(int i=0;i<int(depth.size());++i){
        int rank=depth[i];doc.positions[i]={142.+(rank-1)*208,28.+(row[rank]++-(count[rank]-1)/2.)*110};
    }
    doc.positions[-2]={142.+max*208,28};return true;
}
}
