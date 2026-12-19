#include "ui/builder_graph_edit.hpp"
#include <QCoreApplication>
#include <QTemporaryDir>
#include <QFile>
#include <cstdio>
using namespace hyperdsp;
int main(int argc,char** argv){
    QCoreApplication app(argc,argv);QTemporaryDir temp;
    BuilderStorage store(temp.path());QString error;
    BuilderDocument d;
    d.graph={{"schema",1},{"nodes",QJsonArray{QJsonObject{{"effect","gain"},{"inputs",QJsonArray{QJsonObject{{"source",-1},{"weight",1}}}}}}},{"output",0}};
    d.positions={{-1,{10,28}},{-2,{400,40}},{0,{183,112}}};
    bool ok=temp.isValid()&&store.saveRecovery(d,error);
    BuilderDocument restored;
    ok=ok&&store.readRecovery(restored,error)&&restored.graph==d.graph&&restored.positions==d.positions;
    d.graph["output"]=99; // invalid DSP draft must still be recoverable
    ok=ok&&store.saveRecovery(d,error)&&store.readRecovery(restored,error)&&restored.graph==d.graph;
    auto id=store.savePreset("Warm color",d,error);auto second=store.savePreset("Warm color",d,error);
    ok=ok&&!id.isEmpty()&&!second.isEmpty()&&id!=second&&store.presets().size()==2;
    ok=ok&&store.readPreset(id,restored,error)&&restored.name=="Warm color"&&restored.graph==d.graph&&restored.positions==d.positions;
    ok=ok&&!store.readPreset("../recovery",restored,error);
    auto bad=d;bad.positions[99]={0,0};ok=ok&&!store.saveRecovery(bad,error);
    ok=ok&&store.readRecovery(restored,error)&&restored.positions==d.positions;
    QFile corrupt(temp.filePath("recovery.json"));ok=ok&&corrupt.open(QIODevice::WriteOnly);corrupt.write("{\"version\":1,\"version\":1}");corrupt.close();
    ok=ok&&!store.readRecovery(restored,error);
    auto parse=[](const char* raw){return QJsonDocument::fromJson(raw).object();};
    BuilderDocument base{parse(R"({"schema":1,"nodes":[{"effect":"gain","inputs":[{"source":-1,"weight":1}]},{"effect":"gain","inputs":[{"source":0,"weight":-2}]}],"output":1,"controls":[{"id":"level","name":"Base","default":0.5,"bindings":[{"node":0,"parameter":"gain_db","low":-6,"high":6}]}]})"),{},{}};
    BuilderDocument rack{parse(R"({"schema":1,"nodes":[{"effect":"gain","inputs":[{"source":-1,"weight":1}]},{"effect":"gain","inputs":[{"source":-1,"weight":0.5},{"source":0,"weight":0.5}]}],"output":1,"controls":[{"id":"level","name":"Rack","default":0.5,"bindings":[{"node":0,"parameter":"gain_db","low":-6,"high":6}]}],"routes":[{"control":"level","source":1,"amount":0.2}]})"),{},{}};
    auto prior=base;
    bool inserted=builder_edit::insertRack(base,rack,1,0,error);
    auto nodes=base.graph.value("nodes").toArray(),controls=base.graph.value("controls").toArray(),routes=base.graph.value("routes").toArray();
    ok=ok&&inserted&&nodes.size()==5&&base.graph.value("output")==1&&controls.size()==2&&routes.size()==1;
    if(inserted&&nodes.size()==5&&controls.size()==2&&routes.size()==1){
        auto edge=[](QJsonValue n,int i){return n.toObject().value("inputs").toArray()[i].toObject();};
        ok=ok&&edge(nodes[1],0).value("source")==4&&edge(nodes[2],0).value("source")==0&&edge(nodes[2],0).value("weight")==-2;
        ok=ok&&edge(nodes[3],0).value("source")==2&&edge(nodes[4],0).value("source")==2&&edge(nodes[4],1).value("source")==3;
        auto id=controls[1].toObject().value("id");ok=ok&&id!="level"&&routes[0].toObject().value("control")==id;
        ok=ok&&controls[1].toObject().value("bindings").toArray()[0].toObject().value("node")==3;
    }
    auto after=base;
    auto badRack=rack;badRack.graph["output"]=0;
    ok=ok&&!builder_edit::insertRack(base,badRack,-2,-1,error)&&base.graph==after.graph&&base.positions==after.positions;
    badRack=rack;auto badControls=badRack.graph.value("controls").toArray();auto badControl=badControls[0].toObject();badControl["bindings"]=QJsonArray{QJsonObject{{"node",99}}};badControls[0]=badControl;badRack.graph["controls"]=badControls;
    ok=ok&&!builder_edit::insertRack(base,badRack,-2,-1,error)&&base.graph==after.graph;
    ok=ok&&builder_edit::insertRack(base,rack,-2,-1,error)&&base.graph.value("nodes").toArray().size()==7&&base.graph.value("output")==6;
    auto appended=base;ok=ok&&!builder_edit::insertRack(base,rack,99,0,error)&&base.graph==appended.graph;
    BuilderDocument stateRack{parse(R"({"schema":1,"nodes":[{"effect":"gain","params":{},"clap_state":"0012ff","inputs":[{"source":-1,"weight":1}]}],"output":0})"),{},{}};
    auto stateNodes=stateRack.graph.value("nodes").toArray();
    auto stateNode=stateNodes[0].toObject();
    // A Unix root literal is drive-relative on Windows. Use the real
    // fixture directory; this checks serialization, not plugin loading.
    stateNode["effect"]="clap:"+temp.filePath("fixture.clap")+"\tunittest";
    stateNodes[0]=stateNode;stateRack.graph["nodes"]=stateNodes;
    auto copy=appended;ok=ok&&builder_edit::insertRack(copy,stateRack,-2,-1,error);
    ok=ok&&copy.graph.value("nodes").toArray().last().toObject().value("clap_state")=="0012ff";
    BuilderDocument full{parse(R"({"schema":1,"nodes":[],"output":-1})"),{},{}};
    BuilderDocument single{parse(R"({"schema":1,"nodes":[{"effect":"gain","inputs":[{"source":-1,"weight":1}]}],"output":0})"),{},{}};
    for(int i=0;i<16;++i)ok=ok&&builder_edit::insertRack(full,single,-2,-1,error);
    auto fullBefore=full;
    ok=ok&&!builder_edit::insertRack(full,single,-2,-1,error)&&full.graph==fullBefore.graph&&full.positions==fullBefore.positions;
    BuilderDocument grouped=rack;grouped.name="Parallel rack";
    grouped.groups={{"Inner",{0},true}};
    BuilderDocument nested=prior;
    ok=ok&&builder_edit::insertRack(nested,grouped,-2,-1,error);
    ok=ok&&nested.groups.size()==2;
    if(nested.groups.size()==2){
        ok=ok&&nested.groups[0].members==std::vector<int>{2}&&nested.groups[0].collapsed;
        ok=ok&&nested.groups[1].members==std::vector<int>({2,3})&&nested.groups[1].name=="Parallel rack";
        nested.groups[1].collapsed=true;
        ok=ok&&builder_edit::collapsedGroup(nested.groups,2)==1&&builder_edit::collapsedGroup(nested.groups,3)==1;
    }
    auto groupId=store.savePreset("Nested",nested,error);
    ok=ok&&!groupId.isEmpty()&&store.readPreset(groupId,restored,error)&&restored.groups==nested.groups;
    auto malformed=nested;malformed.groups.push_back({"Overlap",{0,2},false});
    ok=ok&&!store.saveRecovery(malformed,error);
    malformed=nested;malformed.groups.push_back({"Invalid",{99},false});
    ok=ok&&!store.saveRecovery(malformed,error);
    ok=ok&&builder_edit::eraseNode(nested,2,error)&&nested.groups.size()==1&&nested.groups[0].members==std::vector<int>{2};
    auto bypassed=grouped;
    bypassed.graph["bypass_racks"]=QJsonArray{QJsonValue(QJsonArray{0})};
    auto imported=prior;
    ok=ok&&builder_edit::insertRack(imported,bypassed,-2,-1,error);
    ok=ok&&imported.graph.value("bypass_racks").toArray()==QJsonArray{QJsonValue(QJsonArray{2})};
    auto beforeLock=imported;
    ok=ok&&builder_edit::eraseNode(imported,0,error)&&imported.graph.value("bypass_racks").toArray()==QJsonArray{QJsonValue(QJsonArray{1})};
    ok=ok&&builder_edit::splice(imported,-2,-1,"gain",error)&&imported.graph.value("bypass_racks").toArray()==QJsonArray{QJsonValue(QJsonArray{1})};
    BuilderDocument eraseBypassed=beforeLock;
    ok=ok&&builder_edit::eraseNode(eraseBypassed,2,error)&&!has_rack_bypass(eraseBypassed.graph);
    BuilderDocument mergedBypass=beforeLock;
    ok=ok&&builder_edit::insertRack(mergedBypass,bypassed,-2,-1,error)&&
        mergedBypass.graph.value("bypass_racks").toArray()==QJsonArray{QJsonArray{2},QJsonArray{4}};
    imported=beforeLock;
    BuilderDocument plain{imported.graph,{},{}};
    ok=ok&&recover_bypass_groups(plain)&&plain.groups.size()==1&&plain.groups[0].members==std::vector<int>{2};
    auto savedBypass=store.savePreset("Bypassed",plain,error);
    ok=ok&&!savedBypass.isEmpty()&&store.readPreset(savedBypass,restored,error)&&restored.graph==plain.graph&&restored.groups==plain.groups;
    std::printf("BUILDER_GROUP_PASS=%d\n",ok);
    std::printf("BUILDER_RACK_PASS=%d\n",ok);
    std::printf("BUILDER_STORAGE_PASS=%d\n",ok);return ok?0:1;
}
