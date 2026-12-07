#include "framework/dsp/song_composer.hpp"
#include <cstdio>
#include <cmath>
#include <vector>
using namespace hyperdsp;
static std::vector<float> render(SongPlayer& player,unsigned frames,unsigned block){
    std::vector<float> a(frames),b(frames);
    for(unsigned p=0;p<frames;){unsigned n=std::min(block,frames-p);player.render(a.data()+p,b.data()+p,n);p+=n;}
    for(float v:a)if(!std::isfinite(v)||std::abs(v)>1)throw 1;
    return a;
}
static double rms(const std::vector<float>& a,unsigned l,unsigned r){double s=0;for(unsigned i=l;i<r;++i)s+=a[i]*a[i];return std::sqrt(s/(r-l));}
int main(){
    Song song; song.bpm=123;song.bars=2;song.order[0]=0;song.order[1]=1;
    song.tracks[0]={1,0,80};song.tracks[1]={17,0,60};
    song.patterns[0][0][0]={60,100};song.patterns[1][1][0]={69,100};
    Song parsed;auto bytes=encode_song(song);
    if(!decode_song(bytes,parsed)||parsed!=song||decode_song("{}",parsed)||parsed!=song)return 1;
    for(unsigned rate:{44100u,48000u,96000u}){
        SongPlayer a(song,rate),b(song,rate);
        a.start(-1,false);b.start(-1,false);
        unsigned bar=unsigned(uint64_t(rate)*240/123),total=bar*2+rate;
        auto x=render(a,total,317),y=render(b,total,1);
        if(x!=y||a.playing()||b.playing())return 2;
        if(rms(x,0,bar/20)<.001||rms(x,bar+100,bar+bar/20)<.001||rms(x,bar*2+rate/2,total)>.0001)return 3;
        a.start(0,true);auto z=render(a,bar+rate/8,317);
        if(!a.playing()||rms(z,bar,bar+rate/20)<.001)return 4;
        a.stop();if(rms(render(a,rate/4,317),0,rate/4)!=0)return 5;
        std::printf("COMPOSER rate=%u partition exact, pattern/song/stop pass\n",rate);
    }
}
