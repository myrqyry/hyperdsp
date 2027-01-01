#pragma once
#include "song_composer.hpp"
namespace hyperdsp {
// Render the same rational clock as live song mode. No wall-clock wait,
// OBS access, large output allocation, or file I/O in the synth core.
inline uint64_t song_render_frames(const Song& song,unsigned rate){
    if(!valid_song(song)||rate<8000||rate>192000)return 0;
    return uint64_t(song.bars)*240*rate/song.bpm;
}
template<class Writer,class Progress>
bool render_song_wav(const Song& song,unsigned rate,Writer&& write,Progress&& progress,const std::vector<std::string>& allowed={}){
    const auto frames=song_render_frames(song,rate);
    if(!frames||frames>(UINT32_MAX-36u)/4||!progress(0,frames))return false;
    SongPlayer player(song,rate,allowed);
    player.start(-1,false);
    std::string header="RIFF";
    auto le=[](std::string& out,uint32_t v,unsigned n){for(unsigned i=0;i<n;++i)out.push_back(char(v>>(8*i)));};
    le(header,uint32_t(36+frames*4),4);header+="WAVEfmt ";le(header,16,4);le(header,1,2);le(header,2,2);
    le(header,rate,4);le(header,rate*4,4);le(header,4,2);le(header,16,2);
    header+="data";le(header,uint32_t(frames*4),4);
    if(!write(header))return false;
    std::array<float,960> left{},right{};
    std::string pcm;pcm.reserve(left.size()*4);
    for(uint64_t done=0;done<frames;){
        unsigned n=unsigned(std::min<uint64_t>(left.size(),frames-done));
        player.render(left.data(),right.data(),n);
        if(!player.healthy())return false;
        pcm.clear();
        for(unsigned i=0;i<n;++i)for(float value:{left[i],right[i]}){
            if(!std::isfinite(value))return false;
            le(pcm,uint16_t(int16_t(std::lround(std::clamp(value,-1.f,1.f)*32767.f))),2);
        }
        if(!write(pcm))return false;
        done+=n;
        if(!progress(done,frames))return false;
    }
    return true;
}
}
