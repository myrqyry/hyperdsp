#pragma once
#include "builder_storage.hpp"
#include <algorithm>
#include <functional>
#include <set>

namespace hyperdsp::builder_edit {
// Trust applies to a particular script identity, never to a replacement path.
inline void replaceScriptIdentity(QJsonObject& node,const QString& effect){
    if(node.value("effect").toString()==effect)return;
    node["effect"]=effect;
    node.remove("trusted");
}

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
inline bool member(const RackGroup& g,int node){return std::binary_search(g.members.begin(),g.members.end(),node);}
inline int collapsedGroup(const std::vector<RackGroup>& groups,int node){
    int result=-1;
    for(int i=0;i<int(groups.size());++i)if(groups[i].collapsed&&member(groups[i],node)&&
        (result<0||groups[i].members.size()>groups[result].members.size()))result=i;
    return result;
}
inline void includeInternalInsertion(std::vector<RackGroup>& groups,int from,int to,int first,int end){
    if(from<0||to<0)return;
    for(auto& g:groups)if(member(g,from)&&member(g,to))
        for(int n=first;n<end;++n)g.members.push_back(n);
}
inline void syncBypassExpansion(QJsonObject& graph,const std::vector<RackGroup>& before,const std::vector<RackGroup>& after){
    if(!has_rack_bypass(graph)||!graph.value("bypass_racks").isArray())return;
    const auto oldBypass=graph.value("bypass_racks").toArray();
    QJsonArray nextBypass;
    for(const auto& v:oldBypass){
        if(!v.isArray())continue;
        auto entry=v.toArray();
        for(size_t i=0;i<before.size()&&i<after.size();++i){
            if(before[i].members!=after[i].members&&entry==rack_members_json(before[i].members)){
                entry=rack_members_json(after[i].members);
                break;
            }
        }
        nextBypass.append(entry);
    }
    if(nextBypass.isEmpty())graph.remove("bypass_racks");
    else graph["bypass_racks"]=nextBypass;
}
inline bool remapBypassErase(QJsonObject& graph,int id,int nodeCount,QString& error){
    if(!graph.contains("bypass_racks"))return true;
    if(!graph.value("bypass_racks").isArray()){error="Malformed bypass_racks.";return false;}
    const auto remap=[id](int i){return i>id?i-1:i;};
    QJsonArray nextBypass;
    std::vector<std::vector<int>> seen;
    for(const auto& v:graph.value("bypass_racks").toArray()){
        if(!v.isArray())continue;
        std::vector<int> members;
        for(const auto& item:v.toArray()){
            const int n=item.toInt(-1);
            if(!item.isDouble()||n<0||n>=nodeCount||n==id)continue;
            members.push_back(remap(n));
        }
        std::sort(members.begin(),members.end());
        members.erase(std::unique(members.begin(),members.end()),members.end());
        if(members.empty()||std::find(seen.begin(),seen.end(),members)!=seen.end())continue;
        seen.push_back(members);
        nextBypass.append(rack_members_json(members));
    }
    if(nextBypass.isEmpty())graph.remove("bypass_racks");
    else graph["bypass_racks"]=nextBypass;
    return true;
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
    if(!remapBypassErase(graph,id,int(nodes.size()),error))return false;
    if(!ranks(graph,depth,error))return false;
    std::map<int,QPointF> positions;
    for(auto [node,pos]:doc.positions)if(node!=id)positions.emplace(remap(node),pos);
    std::vector<RackGroup> groups;
    for(auto g:doc.groups){
        std::erase(g.members,id);for(auto& n:g.members)n=remap(n);
        if(!g.members.empty()&&std::none_of(groups.begin(),groups.end(),[&](const auto& other){return other.members==g.members;}))
            groups.push_back(std::move(g));
    }
    doc.graph=graph;doc.positions=std::move(positions);doc.groups=std::move(groups);return true;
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
    const auto beforeGroups=doc.groups;
    includeInternalInsertion(doc.groups,edge.value("source").toInt(),to,id,id+1);
    syncBypassExpansion(graph,beforeGroups,doc.groups);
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

// Insert a self-contained preset as independent nodes. No external preset
// reference survives the edit; the normal DSP compiler remains unchanged.
inline bool insertRack(BuilderDocument& doc,const BuilderDocument& rack,int to,int row,QString& error){
    auto fail=[&](const char* why){error=QString::fromUtf8(why);return false;};
    auto graph=doc.graph;auto nodes=graph.value("nodes").toArray();
    const auto fragment=rack.graph.value("nodes").toArray();
    std::vector<int> depth;
    if(!ranks(graph,depth,error)||!ranks(rack.graph,depth,error))return false;
    if(fragment.isEmpty())return fail("Rack contains no effects.");
    if(!valid_rack_groups(doc.groups,int(nodes.size()))||!valid_rack_groups(rack.groups,int(fragment.size())))return fail("Invalid rack groups.");
    // Only import complete, reachable racks; do not silently drop content.
    for(auto it=rack.graph.begin();it!=rack.graph.end();++it)
        if(it.key()!="schema"&&it.key()!="nodes"&&it.key()!="output"&&it.key()!="controls"&&it.key()!="routes"&&it.key()!="bypass_racks")
            return fail("Unsupported rack field.");
    std::set<int> visited;
    std::function<void(int)> visit=[&](int i){
        if(i<0||!visited.insert(i).second)return;
        for(auto e:fragment[i].toObject().value("inputs").toArray())visit(e.toObject().value("source").toInt());
    };
    visit(rack.graph.value("output").toInt());
    if(visited.size()!=size_t(fragment.size()))return fail("Every rack effect must contribute to its output.");
    const int count=int(nodes.size());
    QJsonObject edge;
    if(to==-2&&row==-1)edge={{"source",graph.value("output")},{"weight",1}};
    else if(to>=0&&to<count){
        auto inputs=nodes[to].toObject().value("inputs").toArray();
        if(row<0||row>=inputs.size())return fail("Select a cable first.");
        edge=inputs[row].toObject();
    }else return fail("Select a cable first.");
    int input=edge.value("source").toInt();
    // Keep the original signed gain BEFORE the rack's processing, including
    // when its input fans out or a nonlinear effect is first in the chain.
    if(edge.value("weight").toDouble()!=1){
        input=int(nodes.size());
        nodes.append(QJsonObject{{"effect","gain"},{"params",QJsonObject{}},{"inputs",QJsonArray{edge}}});
    }
    const int offset=int(nodes.size());
    if(offset+fragment.size()>16)return fail("Rack would exceed the 16-node limit.");
    for(auto v:fragment){
        auto n=v.toObject();QJsonArray inputs;
        for(auto value:n.value("inputs").toArray()){
            auto e=value.toObject();int from=e.value("source").toInt();
            e["source"]=from<0?input:offset+from;inputs.append(e);
        }
        n["inputs"]=inputs;nodes.append(n);
    }
    const int output=offset+rack.graph.value("output").toInt();
    if(to==-2)graph["output"]=output;
    else{
        auto n=nodes[to].toObject();auto inputs=n.value("inputs").toArray();
        inputs[row]=QJsonObject{{"source",output},{"weight",1}};n["inputs"]=inputs;nodes[to]=n;
    }
    graph["nodes"]=nodes;
    auto controls=graph.value("controls").toArray(),routes=graph.value("routes").toArray();
    const auto imported=rack.graph.value("controls").toArray(),importedRoutes=rack.graph.value("routes").toArray();
    for(auto key:{"controls","routes"})if((graph.contains(key)&&!graph.value(key).isArray())||
        (rack.graph.contains(key)&&!rack.graph.value(key).isArray()))return fail("Malformed rack controls or routes.");
    if(controls.size()+imported.size()>8||routes.size()+importedRoutes.size()>4)return fail("Rack exceeds macro or modulation route limits.");
    const QRegularExpression validId("^[A-Za-z0-9_]{1,32}$");
    std::set<QString> used;
    unsigned bindingCount=0;
    auto checkControl=[&](const QJsonObject& c,int size){
        if(!validId.match(c.value("id").toString()).hasMatch()||!c.value("bindings").isArray())return false;
        auto bindings=c.value("bindings").toArray();
        if(bindings.size()>16||(bindingCount+=bindings.size())>32)return false;
        for(auto v:bindings){
            auto b=v.toObject();int n=b.value("node").toInt(-1);
            if(n<0||n>=size)return false;
        }
        return true;
    };
    for(auto v:controls){
        auto c=v.toObject();if(!checkControl(c,count)||!used.insert(c.value("id").toString()).second)
            return fail("Malformed existing controls.");
    }
    for(auto v:routes)if(!used.contains(v.toObject().value("control").toString()))return fail("Malformed existing route.");
    std::map<QString,QString> remap;
    for(auto v:imported){
        auto c=v.toObject();auto old=c.value("id").toString();
        if(!checkControl(c,int(fragment.size()))||remap.contains(old))return fail("Malformed rack control.");
        auto id=old;
        for(int suffix=2;used.contains(id);++suffix)id=old.left(26)+"_"+QString::number(suffix);
        used.insert(id);remap.emplace(old,id);c["id"]=id;
        if(id!=old){
            auto name=c.value("name").toString()+" ("+id.right(8)+")";
            if(name.toUtf8().size()<=80)c["name"]=name;
        }
        QJsonArray bindings;
        for(auto v:c.value("bindings").toArray()){
            auto b=v.toObject();b["node"]=offset+b.value("node").toInt();bindings.append(b);
        }
        c["bindings"]=bindings;controls.append(c);
    }
    for(auto v:importedRoutes){
        auto r=v.toObject();auto it=remap.find(r.value("control").toString());
        if(it==remap.end())return fail("Rack route references an unknown control.");
        r["control"]=it->second;routes.append(r);
    }
    if(!controls.isEmpty()||graph.contains("controls"))graph["controls"]=controls;
    if(!routes.isEmpty()||graph.contains("routes"))graph["routes"]=routes;
    auto sourceRack=rack;
    if(!recover_bypass_groups(sourceRack))return fail("Invalid imported bypass membership.");
    BuilderDocument candidate=doc;candidate.graph=graph;
    const auto beforeGroups=candidate.groups;
    includeInternalInsertion(candidate.groups,edge.value("source").toInt(),to,count,int(nodes.size()));
    syncBypassExpansion(candidate.graph,beforeGroups,candidate.groups);
    if(has_rack_bypass(sourceRack.graph)){
        QJsonArray merged=candidate.graph.value("bypass_racks").toArray();
        for(auto v:sourceRack.graph.value("bypass_racks").toArray()){
            QJsonArray mapped;
            for(auto id:v.toArray())mapped.append(offset+id.toInt());
            if(!merged.contains(mapped))merged.append(mapped);
        }
        if(merged.isEmpty())candidate.graph.remove("bypass_racks");
        else candidate.graph["bypass_racks"]=merged;
    }
    for(auto g:sourceRack.groups){
        for(auto& n:g.members)n+=offset;
        candidate.groups.push_back(std::move(g));
    }
    RackGroup outer{rack.name.trimmed().isEmpty()?QString("Rack"):rack.name.trimmed(),{},false};
    for(int n=offset;n<nodes.size();++n)outer.members.push_back(n);
    // A previously saved rack may already have an equal outer group.
    if(std::none_of(candidate.groups.begin(),candidate.groups.end(),[&](const auto& g){return g.members==outer.members;}))
        candidate.groups.push_back(std::move(outer));
    if(!valid_rack_groups(candidate.groups,int(nodes.size())))return fail("Rack group limit or overlap.");

    // Re-layout the expanded graph once; Undo restores all manual positions.
    if(!layout(candidate,error))return false;
    doc=std::move(candidate);return true;
}
}
