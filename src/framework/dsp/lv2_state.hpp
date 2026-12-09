#pragma once
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace hyperdsp {
using Lv2State=std::optional<std::string>;
inline constexpr size_t graph_lv2_state_limit=24*1024;
namespace lv2_state {
inline constexpr std::string_view magic="HDLV2S1";
inline constexpr std::string_view atom="http://lv2plug.in/ns/ext/atom#";
struct Property {
    std::string key,type;
    alignas(8) std::array<unsigned char,8> bytes{};
    unsigned size=0;
    bool operator==(const Property&)const=default;
};
inline bool uri(std::string_view s){
    return !s.empty()&&s.size()<=1023&&s.find(':')!=s.npos&&
        std::none_of(s.begin(),s.end(),[](unsigned char c){return c<=32||c>=127;});
}
inline unsigned scalar_size(std::string_view type){
    if(!type.starts_with(atom))return 0;
    type.remove_prefix(atom.size());
    return type=="Float"||type=="Int"||type=="Bool"?4:type=="Double"||type=="Long"?8:0;
}
inline bool valid(const Property& p){
    if(!uri(p.key)||!uri(p.type)||!p.size||p.size!=scalar_size(p.type))return false;
    if(p.type==std::string(atom)+"Float"){float v;std::memcpy(&v,p.bytes.data(),4);return std::isfinite(v);}
    if(p.type==std::string(atom)+"Double"){double v;std::memcpy(&v,p.bytes.data(),8);return std::isfinite(v);}
    if(p.type==std::string(atom)+"Bool"){int32_t v;std::memcpy(&v,p.bytes.data(),4);return v==0||v==1;}
    return true;
}
// Canonical little-endian scalar bits, URI identities rather than instance URIDs.
inline std::string encode(std::string_view plugin,std::vector<Property> properties){
    if(!uri(plugin)||properties.size()>256)return {};
    std::sort(properties.begin(),properties.end(),[](auto& a,auto& b){return a.key<b.key;});
    std::string out(magic);
    auto u16=[&](size_t n){out.push_back(char(n&255));out.push_back(char(n>>8));};
    auto str=[&](std::string_view s){u16(s.size());out.append(s);};
    str(plugin);u16(properties.size());
    std::string previous;
    for(auto& p:properties){
        if(!valid(p)||p.key==previous)return {};
        previous=p.key;str(p.key);str(p.type);
        for(unsigned i=0;i<p.size;++i)out.push_back(char(p.bytes[std::endian::native==std::endian::little?i:p.size-1-i]));
        if(out.size()>graph_lv2_state_limit)return {};
    }
    return out;
}
inline bool decode(std::string_view raw,std::string_view plugin,std::vector<Property>& result){
    if(raw.size()>graph_lv2_state_limit||!raw.starts_with(magic))return false;
    raw.remove_prefix(magic.size());
    auto u16=[&](unsigned& n){
        if(raw.size()<2)return false;
        n=static_cast<unsigned char>(raw[0])|(unsigned(static_cast<unsigned char>(raw[1]))<<8);raw.remove_prefix(2);return true;
    };
    auto str=[&](std::string& s){unsigned n=0;if(!u16(n)||n>1023||raw.size()<n)return false;s=raw.substr(0,n);raw.remove_prefix(n);return uri(s);};
    std::string identity;unsigned count=0;
    if(!str(identity)||identity!=plugin||!u16(count)||count>256)return false;
    std::vector<Property> next;next.reserve(count);
    for(unsigned i=0;i<count;++i){
        Property p;if(!str(p.key)||!str(p.type))return false;
        p.size=scalar_size(p.type);if((p.size!=4&&p.size!=8)||raw.size()<p.size)return false;
        std::memcpy(p.bytes.data(),raw.data(),p.size);
        if constexpr(std::endian::native==std::endian::big)std::reverse(p.bytes.begin(),p.bytes.begin()+p.size);
        raw.remove_prefix(p.size);
        if(!valid(p)||(!next.empty()&&next.back().key>=p.key))return false;
        next.push_back(std::move(p));
    }
    if(!raw.empty())return false;
    result=std::move(next);return true;
}
}
}
