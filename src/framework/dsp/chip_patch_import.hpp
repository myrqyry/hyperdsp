#pragma once
#include "chip_instrument.hpp"
#include <vector>
#include <sstream>
#include <set>
#include <cctype>
namespace hyperdsp {
struct ImportedChipPatch {
    std::string name;
    ChipSettings settings;
    bool approximate=false;
};
inline bool chip_import_supported(ChipKind k){
    return chip_fm(k)&&!chip_opl(k)&&k!=ChipKind::YM2414;
}
inline bool chip_import_opm(ChipKind k){return k==ChipKind::YM2151||k==ChipKind::YM2164;}
// Native register order, not the logical order of an FM algorithm diagram.
inline void import_operator(ChipKind k,ImportedChipPatch& p,unsigned slot,
    unsigned mul,unsigned tl,unsigned ar,unsigned dr,unsigned sl,unsigned rr,
    unsigned dt,unsigned rs,unsigned d2,unsigned dt2,unsigned ssg){
    const unsigned base=unsigned(CS::Op1Multiple)+6*slot,extra=unsigned(CS::Op1Detune)+5*slot;
    const unsigned basic[]={mul,tl,ar,dr,sl,rr},extended[]={dt,rs,d2,dt2,ssg};
    for(unsigned i=0;i<6;++i)p.settings.set(CS(base+i),int(basic[i]));
    for(unsigned i=0;i<5;++i){
        if(chip_setting_max(k,CS(extra+i))>=0)p.settings.set(CS(extra+i),int(extended[i]));
        else if(extended[i])p.approximate=true;
    }
}
inline std::vector<ImportedChipPatch> import_chip_patches(ChipKind k,std::string_view format,
    std::string_view name,std::string_view data,std::string& error){
    error.clear();
    auto fail=[&](std::string why){error=std::move(why);return std::vector<ImportedChipPatch>{};};
    if(!chip_import_supported(k))return fail("Select a four-operator OPN or OPM chip.");
    if(data.empty()||data.size()>2*1024*1024)return fail("Empty or oversized patch file.");
    if(format=="tfi"||format=="vgi"){
        if(chip_import_opm(k))return fail("TFI/VGI requires an OPN chip.");
        const bool vgi=format=="vgi";const unsigned start=vgi?3:2;
        if(data.size()!=start+40)return fail("Incorrect instrument file length.");
        auto byte=[&](unsigned i){return unsigned(static_cast<unsigned char>(data[i]));};
        if(byte(0)>7||byte(1)>7||(vgi&&(byte(2)&~0x37u)))return fail("Invalid FM channel registers.");
        ImportedChipPatch p;p.name=std::string(name);p.settings.set(CS::FmAlgorithm,byte(0));p.settings.set(CS::FmFeedback,byte(1));
        p.approximate=vgi&&byte(2)!=0;
        for(unsigned slot=0;slot<4;++slot){
            const unsigned i=start+slot*10;
            const unsigned limits[]={15,vgi?7u:6u,127,3,31,vgi?159u:31u,31,15,15,15};
            for(unsigned j=0;j<10;++j)if(byte(i+j)>limits[j])return fail("Invalid FM operator register.");
            if(vgi&&(byte(i+5)&0x60))return fail("Invalid decay register bits.");
            const unsigned d=byte(i+1),dt=vgi?d:d<3?7-d:d-3;
            p.approximate|=vgi&&(byte(i+5)&128);
            import_operator(k,p,slot,byte(i),byte(i+2),byte(i+4),byte(i+5)&31,byte(i+8),byte(i+7),
                dt,byte(i+3),byte(i+6),0,byte(i+9));
        }
        return {std::move(p)};
    }
    if(format!="opm")return fail("Unsupported patch format.");
    std::vector<ImportedChipPatch> result;std::set<unsigned> ids;
    ImportedChipPatch patch;unsigned seen=0,lineNo=0;bool active=false;
    auto finish=[&](){
        if(!active)return true;
        if(seen!=63||result.size()>=4096)return false;
        result.push_back(std::move(patch));return true;
    };
    if(data.starts_with("\xef\xbb\xbf"))data.remove_prefix(3);
    std::istringstream input{std::string(data)};std::string line;
    auto bad=[&](){return fail("Malformed or incomplete OPM bank near line "+std::to_string(lineNo));};
    while(std::getline(input,line)){
        ++lineNo;
        if(auto pos=line.find("//");pos!=std::string::npos)line.erase(pos);
        auto first=line.find_first_not_of(" \t\r");if(first==std::string::npos)continue;
        line.erase(0,first);line.erase(line.find_last_not_of(" \t\r")+1);
        auto colon=line.find(':');if(colon==std::string::npos)return bad();
        auto tag=line.substr(0,colon);std::istringstream fields(line.substr(colon+1));
        if(tag=="@"){
            if(!finish())return bad();
            int id=-1;if(!(fields>>id)||id<0||id>65535||!ids.insert(unsigned(id)).second)return bad();
            patch={};std::getline(fields,patch.name);
            auto n=patch.name.find_first_not_of(" \t");patch.name=n==std::string::npos?"Instrument "+std::to_string(id):patch.name.substr(n);
            seen=0;active=true;continue;
        }
        if(!active)return bad();
        const std::array<std::string_view,6> tags={"LFO","CH","M1","C1","M2","C2"};
        auto it=std::find(tags.begin(),tags.end(),tag);if(it==tags.end())return bad();
        const unsigned row=unsigned(it-tags.begin()),bit=1u<<row;
        if(seen&bit)return bad();seen|=bit;
        const unsigned size=row==0?5:row==1?7:11;
        const unsigned lfo[]={255,127,127,3,31},ch[]={255,7,7,3,7,65535,128},op[]={31,31,31,15,15,127,3,15,7,3,128};
        const auto* limits=row==0?lfo:row==1?ch:op;
        std::array<unsigned,11> v{};
        for(unsigned i=0;i<size;++i){int x=-1;if(!(fields>>x)||x<0||unsigned(x)>limits[i])return bad();v[i]=unsigned(x);}
        std::string tail;if(fields>>tail)return bad();
        if(row==0){patch.approximate|=v[1]||v[2]||v[4];}
        else if(row==1){
            patch.settings.set(CS::FmFeedback,int(v[1]));patch.settings.set(CS::FmAlgorithm,int(v[2]));
            patch.approximate|=v[3]||v[4]||(v[5]!=120&&v[5]!=15)||v[6];
        }else{
            // Both OPN and OPM native slots are M1,M2,C1,C2.
            // VOPM text labels are M1,C1,M2,C2.
            const unsigned slot=std::array<unsigned,4>{0,2,1,3}[row-2];
            import_operator(k,patch,slot,v[7],v[5],v[0],v[1],v[4],v[3],v[8],v[6],v[2],v[9],0);
            patch.approximate|=v[10]!=0;
        }
    }
    if(!active)return fail("No instruments in OPM bank.");
    if(!finish())return bad();
    return result;
}
}
