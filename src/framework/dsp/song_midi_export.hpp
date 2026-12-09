#pragma once
#include "song_composer.hpp"
namespace hyperdsp {
// Standard MIDI File format 1; the conductor track carries tempo and meter.
// No General MIDI program mapping is fabricated for native chip presets.
inline std::string encode_song_midi(const Song& song){
    if(!valid_song(song))return {};
    constexpr unsigned ppqn=480,stepTicks=ppqn/4;
    const unsigned endTick=song.bars*song_steps*stepTicks;
    auto big=[](std::string& out,uint32_t n,unsigned bytes){
        for(unsigned i=bytes;i>0;--i)out.push_back(char((n>>((i-1)*8))&255));
    };
    auto delta=[](std::string& out,unsigned n){
        unsigned char v[4];unsigned count=0;v[count++]=n&127;
        while((n>>=7)!=0)v[count++]=(n&127)|128;
        while(count)out.push_back(char(v[--count]));
    };
    auto event=[](std::string& out,std::initializer_list<unsigned> bytes){for(auto b:bytes)out.push_back(char(b));};
    auto meta=[&](std::string& out,unsigned dt,unsigned type,std::string_view bytes){
        delta(out,dt);event(out,{255,type});delta(out,unsigned(bytes.size()));out.append(bytes);
    };
    std::string out="MThd";big(out,6,4);big(out,1,2);big(out,song_tracks+1,2);big(out,ppqn,2);
    auto chunk=[&](const std::string& data){out+="MTrk";big(out,uint32_t(data.size()),4);out+=data;};
    std::string conductor;
    meta(conductor,0,3,"HyperDSP Song Composer");
    std::string tempo;big(tempo,(60000000u+song.bpm/2)/song.bpm,3);
    meta(conductor,0,81,tempo);meta(conductor,0,88,std::string("\x04\x02\x18\x08",4));
    meta(conductor,endTick,47,{});chunk(conductor);
    const auto mix=song_mix(song);
    for(unsigned t=0;t<song_tracks;++t){
        const auto& track=song.tracks[t];std::string data;
        std::string name="Track "+std::to_string(t+1)+" - ";
        if(track.engine==sample_engine_id)name+="WAV trigger";
        else if(track.engine==bass_engine_id)name+="Bass Finger";
        else if(track.engine==clap_engine_id)name+="CLAP "+track.clap_id.substr(track.clap_id.find('\t')+1);
        else name+=chip_names[track.engine-1];
        meta(data,0,3,name);
        delta(data,0);event(data,{0xb0|t,7,(track.volume*127+50)/100});
        delta(data,0);event(data,{0xb0|t,10,unsigned((track.pan+100)*127+100)/200});
        unsigned last=0;
        if(song_audible(mix,t))for(unsigned bar=0;bar<song.bars;++bar){
            const auto& row=song.patterns[song.order[bar]][t];
            for(unsigned s=0;s<song_steps;++s){
                const auto cell=row[s];if(cell.note<0)continue;
                const unsigned start=unsigned(song_tick(bar*song_steps+s,0,song.swing));
                // Sample tracks have no pitch semantics in OBS; export a
                // consistent C4 trigger on the channel for reassignment.
                auto pitches=song_pitches(track,cell);
                if(track.engine==sample_engine_id&&!track.sample.pitched)pitches={60,-1,-1};
                unsigned dt=start-last;
                for(int pitch:pitches)if(pitch>=0){delta(data,dt);event(data,{0x90|t,unsigned(pitch),unsigned(cell.velocity)});dt=0;}
                const unsigned finish=unsigned(song_tick(bar*song_steps+s,song_gate_units(row,s),song.swing));
                dt=finish-start;
                for(int pitch:pitches)if(pitch>=0){delta(data,dt);event(data,{0x80|t,unsigned(pitch),0});dt=0;}
                last=finish;
            }
        }
        meta(data,endTick-last,47,{});chunk(data);
    }
    return out;
}
}
