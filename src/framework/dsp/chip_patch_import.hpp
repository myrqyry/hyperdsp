#pragma once
#include "chip_instrument.hpp"
#include <vector>
#include <sstream>
#include <set>
#include <cctype>
#include <map>
#ifdef HYPERDSP_VGM_ZLIB
#include <zlib.h>
#endif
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
inline constexpr size_t chip_vgm_limit=16*1024*1024;
inline bool chip_vgm_format(std::string_view format){return format=="vgm"||format=="vgz";}
inline bool chip_vgm_supported(ChipKind k){
    return chip_import_opm(k)||k==ChipKind::YM2612||k==ChipKind::YM3438||k==ChipKind::YMF276;
}
inline bool inflate_chip_vgz(std::string_view compressed,std::string& decoded,std::string& error){
#ifdef HYPERDSP_VGM_ZLIB
    if(compressed.empty()||compressed.size()>chip_vgm_limit){error="Invalid or oversized VGZ file.";return false;}
    z_stream z{};if(inflateInit2(&z,16+MAX_WBITS)!=Z_OK){error="Cannot initialize gzip reader.";return false;}
    z.next_in=reinterpret_cast<Bytef*>(const_cast<char*>(compressed.data()));z.avail_in=unsigned(compressed.size());
    std::array<char,32768> chunk{};decoded.clear();int ret=Z_OK;
    while(ret==Z_OK){
        z.next_out=reinterpret_cast<Bytef*>(chunk.data());z.avail_out=unsigned(chunk.size());
        ret=inflate(&z,Z_NO_FLUSH);
        size_t count=chunk.size()-z.avail_out;
        if(count>chip_vgm_limit-decoded.size()){inflateEnd(&z);decoded.clear();error="VGZ expands beyond 16 MiB.";return false;}
        decoded.append(chunk.data(),count);
    }
    bool ok=ret==Z_STREAM_END&&z.avail_in==0;inflateEnd(&z);
    if(!ok){decoded.clear();error="Malformed or truncated VGZ stream.";}
    return ok;
#else
    (void)compressed;(void)decoded;error="VGZ requires a build with zlib; decompress to VGM locally.";return false;
#endif
}
// Snapshot the supported patch registers immediately before each note-on.
// Other chip commands are skipped using their specified framing, never searched
// as raw bytes (sample payloads can contain apparent register commands).
inline std::vector<ImportedChipPatch> extract_chip_vgm(ChipKind k,std::string_view name,std::string_view data,std::string& error){
    error.clear();auto fail=[&](std::string why){error=std::move(why);return std::vector<ImportedChipPatch>{};};
    if(!chip_vgm_supported(k))return fail("VGM extraction currently supports YM2612-compatible OPN2 or YM2151-compatible OPM.");
    if(data.size()<64||data.size()>chip_vgm_limit||data.substr(0,4)!="Vgm ")return fail("Invalid or oversized VGM header.");
    auto b=[&](size_t at){return unsigned(static_cast<unsigned char>(data[at]));};
    auto le32=[&](size_t at){return uint32_t(b(at)|(b(at+1)<<8)|(b(at+2)<<16)|(b(at+3)<<24));};
    const auto version=le32(8);if(version<0x100||version>0x172)return fail("Unsupported VGM version.");
    const uint64_t eof=uint64_t(le32(4))+4;
    if(eof<64||eof>data.size())return fail("Invalid VGM end offset.");
    size_t end=size_t(eof);const auto gd3=le32(0x14);
    if(gd3){const uint64_t at=uint64_t(gd3)+0x14;if(at<64||at>end)return fail("Invalid VGM metadata offset.");end=size_t(at);}
    const auto offset=version>=0x150?le32(0x34):0;
    const uint64_t start=offset?uint64_t(offset)+0x34:64;
    if(start<64||start>=end)return fail("Invalid VGM data offset.");
    const bool opm=chip_import_opm(k);
    std::array<std::array<std::array<unsigned,256>,2>,2> regs{};
    std::array<std::array<std::array<bool,256>,2>,2> written{};
    std::vector<ImportedChipPatch> result;
    std::map<decltype(ChipSettings{}.values),size_t> seen;
    auto capture=[&](unsigned instance,unsigned channel){
        unsigned port=opm?0:channel/3,local=opm?channel:channel%3;
        auto& r=regs[instance][port];auto& w=written[instance][port];
        if(!opm&&channel==5&&(regs[instance][0][0x2b]&128))return true; // DAC channel
        unsigned control=(opm?0x20:0xb0)+local;
        if(!w[control])return true; // no initialized FM voice recipe
        ImportedChipPatch p;p.approximate=true; // source note context is not reconstructed
        p.settings.set(CS::FmAlgorithm,int(r[control]&7));p.settings.set(CS::FmFeedback,int((r[control]>>3)&7));
        bool attack=false;
        for(unsigned op=0;op<4;++op){
            unsigned slot=local+op*(opm?8:4);
            unsigned dtmul=r[(opm?0x40:0x30)+slot],tl=r[(opm?0x60:0x40)+slot];
            unsigned rsar=r[(opm?0x80:0x50)+slot],dr=r[(opm?0xa0:0x60)+slot];
            unsigned d2r=r[(opm?0xc0:0x70)+slot],slrr=r[(opm?0xe0:0x80)+slot];
            attack|=w[(opm?0x80:0x50)+slot]&&(rsar&31);
            import_operator(k,p,op,dtmul&15,tl&127,rsar&31,dr&31,slrr>>4,slrr&15,
                (dtmul>>4)&7,rsar>>6,d2r&31,opm?d2r>>6:0,opm?0:r[0x90+slot]&15);
        }
        if(!attack)return true;
        if(seen.contains(p.settings.values))return true;
        if(result.size()>=4096)return false;
        p.name=std::string(name)+" · "+(opm?"OPM":"OPN2")+" #"+std::to_string(result.size()+1)+
            " · chip "+std::to_string(instance+1)+" ch "+std::to_string(channel+1);
        seen.emplace(p.settings.values,result.size());result.push_back(std::move(p));return true;
    };
    size_t pos=size_t(start);bool finished=false;
    while(pos<end){
        const unsigned cmd=b(pos++);size_t n=0;
        if(cmd==0x66){finished=true;break;}
        if(cmd==0x67){
            if(end-pos<6||b(pos)!=0x66)return fail("Malformed VGM data block.");
            uint64_t length=le32(pos+2)&0x7fffffffu;
            if(length>end-pos-6)return fail("Truncated VGM data block.");
            pos+=6+size_t(length);continue;
        }
        if(cmd==0x68){
            if(end-pos<11||b(pos)!=0x66)return fail("Malformed VGM PCM RAM command.");
            pos+=11;continue;
        }
        if(cmd==0x61)n=2;
        else if(cmd==0x62||cmd==0x63||(cmd>=0x70&&cmd<=0x8f))n=0;
        else if(cmd==0x64)n=3;
        else if(cmd>=0x90&&cmd<=0x95)n=std::array<unsigned,6>{4,4,5,10,1,4}[cmd-0x90];
        else if((cmd>=0x30&&cmd<=0x3f)||cmd==0x4f||cmd==0x50)n=1;
        else if(cmd>=0x40&&cmd<=0x4e)n=version>=0x161?2:1;
        else if((cmd>=0x51&&cmd<=0x5f)||(cmd>=0xa0&&cmd<=0xbf))n=2;
        else if(cmd>=0xc0&&cmd<=0xdf)n=3;
        else if(cmd>=0xe0)n=4;
        else return fail("Unsupported VGM command "+std::to_string(cmd)+".");
        if(n>end-pos)return fail("Truncated VGM command.");
        const unsigned base=cmd>=0xa2&&cmd<=0xa4?cmd-0x50:cmd;
        if((opm&&base==0x54)||(!opm&&(base==0x52||base==0x53))){
            unsigned instance=cmd>=0xa2&&cmd<=0xa4?1:0,port=base==0x53?1:0;
            unsigned addr=b(pos),value=b(pos+1);
            regs[instance][port][addr]=value;written[instance][port][addr]=true;
            if(opm&&addr==8&&(value&0x78)){
                if(!capture(instance,value&7))return fail("VGM patch limit exceeded.");
            }else if(!opm&&!port&&addr==0x28&&(value&0xf0)&&(value&3)!=3){
                unsigned channel=(value&3)+((value&4)?3:0);
                if(!capture(instance,channel))return fail("VGM patch limit exceeded.");
            }
        }
        pos+=n;
    }
    if(!finished)return fail("VGM command stream has no end marker.");
    if(result.empty())return fail("No initialized key-on FM patches for the selected chip in this VGM.");
    return result;
}
inline std::vector<ImportedChipPatch> import_chip_patches(ChipKind k,std::string_view format,
    std::string_view name,std::string_view data,std::string& error){
    error.clear();
    auto fail=[&](std::string why){error=std::move(why);return std::vector<ImportedChipPatch>{};};
    if(!chip_import_supported(k))return fail("Select a four-operator OPN or OPM chip.");
    if(chip_vgm_format(format)){
        if(format=="vgz"){std::string decoded;if(!inflate_chip_vgz(data,decoded,error))return {};return extract_chip_vgm(k,name,decoded,error);}
        return extract_chip_vgm(k,name,data,error);
    }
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
