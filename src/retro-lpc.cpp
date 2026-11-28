#include "retro-lpc.hpp"
#include "tms5220_core.h"
#include <algorithm>
#include <array>
namespace hyperdsp {
namespace {
int hex_digit(char c){
    if(c>='0'&&c<='9')return c-'0';
    if(c>='a'&&c<='f')return c-'a'+10;
    if(c>='A'&&c<='F')return c-'A'+10;
    return -1;
}
bool validate_frames(const std::vector<uint8_t>& bytes){
    size_t bit=0;
    auto read=[&](unsigned n){
        if(bit+n>bytes.size()*8)return -1;
        int value=0;
        for(unsigned i=0;i<n;++i,++bit)value=(value<<1)|((bytes[bit/8]>>(bit%8))&1);
        return value;
    };
    bool coefficients=false;
    for(unsigned frame=0;frame<380;++frame){
        const int energy=read(4);
        if(energy<0)return false;
        if(energy==15){
            // Exactly one stop frame, with only zero padding to byte boundary.
            if(!frame||bytes.size()*8-bit>7)return false;
            while(bit<bytes.size()*8)if(read(1)!=0)return false;
            return true;
        }
        if(!energy)continue;
        const int repeat=read(1),pitch=read(6);
        if(repeat<0||pitch<0)return false;
        if(repeat){if(!coefficients)return false;continue;}
        constexpr unsigned widths[]={5,5,4,4,4,4,4,3,3,3};
        for(unsigned k=0;k<(pitch?10u:4u);++k)if(read(widths[k])<0)return false;
        coefficients=true;
    }
    return false;
}
}
bool render_tms5220(std::string_view hex,std::vector<int16_t>& out){
    if(hex.empty()||hex.size()>8192)return false;
    std::vector<uint8_t> bytes;
    int high=-1;
    for(char c:hex){
        if(c==' '||c=='\t'||c=='\r'||c=='\n')continue;
        int n=hex_digit(c);
        if(n<0)return false;
        if(high<0)high=n;else{bytes.push_back(uint8_t(high*16+n));high=-1;}
    }
    if(high>=0||bytes.empty()||!validate_frames(bytes))return false;
    // The 16-byte FIFO starts speech at nine bytes. One trailing zero
    // byte prevents FIFO-empty from masking a byte-aligned stop frame.
    bytes.resize(std::max<size_t>(9,bytes.size()+1),0);
    tms5220_state chip{};
    tms5220_reset(&chip,TMS5220_IS_5220);
    tms5220_data_w(&chip,0x60);
    std::vector<int16_t> candidate;
    candidate.reserve(lpc_rate*10);
    size_t pos=0;
    do {
        while(pos<bytes.size()&&chip.m_DDIS&&chip.m_fifo_count<FIFO_SIZE)
            tms5220_data_w(&chip,bytes[pos++]);
        int16_t sample=0;tms5220_process(&chip,&sample,1);
        candidate.push_back(sample);
        if(candidate.size()>=lpc_rate*10)return false;
    }while(chip.m_SPEN||chip.m_TALKD||chip.m_TALK);
    if(pos!=bytes.size())return false;
    out=std::move(candidate);
    return true;
}
}
