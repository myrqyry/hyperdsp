#pragma once
#include <string>
#include <string_view>
#include <optional>
#include <cstddef>
namespace hyperdsp {
inline constexpr size_t clap_state_limit=65536;
using ClapState=std::optional<std::string>;
inline std::string encode_clap_state(std::string_view bytes){
    constexpr char hex[]="0123456789abcdef";
    std::string out;out.reserve(bytes.size()*2);
    for(unsigned char c:bytes){out+=hex[c>>4];out+=hex[c&15];}
    return out;
}
inline ClapState decode_clap_state(std::string_view hex){
    if(hex.size()>2*clap_state_limit||hex.size()%2)return {};
    auto nibble=[](char c){return c>='0'&&c<='9'?c-'0':c>='a'&&c<='f'?c-'a'+10:-1;};
    std::string out;out.reserve(hex.size()/2);
    for(size_t i=0;i<hex.size();i+=2){
        int a=nibble(hex[i]),b=nibble(hex[i+1]);if(a<0||b<0)return {};
        out+=char(a*16+b);
    }
    return out;
}
}
