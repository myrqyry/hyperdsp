#pragma once
#include "song_composer.hpp"
#include <map>
#include <string_view>
namespace hyperdsp {
struct ImportedNote {double start,end;int pitch,velocity;};
namespace midi_import_detail {
struct Reader {
    std::string_view bytes;size_t pos=0;
    size_t left()const{return bytes.size()-pos;}
    unsigned byte(){if(!left())throw std::runtime_error("Truncated MIDI");return static_cast<unsigned char>(bytes[pos++]);}
    uint32_t big(unsigned n){uint32_t v=0;while(n--)v=(v<<8)|byte();return v;}
    uint32_t vlq(){uint32_t v=0;for(int i=0;i<4;++i){auto b=byte();v=(v<<7)|(b&127);if(!(b&128))return v;}throw std::runtime_error("Invalid MIDI delta");}
    std::string_view take(size_t n){if(n>left())throw std::runtime_error("Truncated MIDI chunk");auto v=bytes.substr(pos,n);pos+=n;return v;}
};
struct TickNote {uint64_t start,end;int pitch,velocity;};
}
inline std::vector<ImportedNote> decode_midi_notes(std::string_view bytes){
    using namespace midi_import_detail;
    if(bytes.size()>4*1024*1024)throw std::runtime_error("MIDI file exceeds 4 MiB");
    Reader r{bytes};
    if(r.take(4)!="MThd")throw std::runtime_error("Not a Standard MIDI File");
    Reader h{r.take(r.big(4))};
    auto format=h.big(2),tracks=h.big(2),ppqn=h.big(2);
    if(format>1||!tracks||tracks>64||(format==0&&tracks!=1)||!ppqn||(ppqn&0x8000))
        throw std::runtime_error("Only format 0/1 PPQN MIDI is supported");
    std::vector<TickNote> notes;
    std::map<uint64_t,uint32_t> tempos;
    for(unsigned track=0;track<tracks;++track){
        if(r.take(4)!="MTrk")throw std::runtime_error("Expected MIDI track");
        Reader t{r.take(r.big(4))};uint64_t tick=0;unsigned running=0;bool ended=false;
        std::map<unsigned,std::pair<uint64_t,int>> active;
        while(t.left()){
            tick+=t.vlq();if(tick>0xffffffffu)throw std::runtime_error("MIDI time exceeds limit");
            unsigned status=t.byte();
            if(status<128){if(!running)throw std::runtime_error("Invalid running status");--t.pos;status=running;}
            if(status==255){
                running=0;auto type=t.byte();auto payload=t.take(t.vlq());
                if(type==0x51){
                    if(payload.size()!=3)throw std::runtime_error("Invalid tempo event");
                    Reader p{payload};auto us=p.big(3);if(!us)throw std::runtime_error("Invalid tempo");
                    auto [it,added]=tempos.emplace(tick,us);
                    if(!added&&it->second!=us)throw std::runtime_error("Conflicting tempo events");
                }
                if(type==0x2f){if(!payload.empty()||t.left())throw std::runtime_error("Invalid end of track");ended=true;break;}
                continue;
            }
            if(status==0xf0||status==0xf7){running=0;t.take(t.vlq());continue;}
            if(status>=0xf0)throw std::runtime_error("Unsupported MIDI event");
            running=status;unsigned kind=status&0xf0,channel=status&15;
            auto a=t.byte();unsigned b=kind==0xc0||kind==0xd0?0:t.byte();
            if(a>127||b>127)throw std::runtime_error("Invalid MIDI data byte");
            if(kind!=0x80&&kind!=0x90)continue;
            if(channel==9)throw std::runtime_error("Percussion-channel import is not supported");
            unsigned key=channel*128+a;
            if(kind==0x90&&b){
                if(!active.emplace(key,std::make_pair(tick,int(b))).second)throw std::runtime_error("Overlapping same-channel MIDI note");
            }else{
                auto i=active.find(key);
                if(i==active.end()||tick<=i->second.first)throw std::runtime_error("Unmatched or zero-duration MIDI note");
                notes.push_back({i->second.first,tick,int(a),i->second.second});active.erase(i);
                if(notes.size()>4096)throw std::runtime_error("MIDI exceeds 4096 notes");
            }
        }
        if(!ended||!active.empty())throw std::runtime_error("Incomplete MIDI track or note");
    }
    if(r.left())throw std::runtime_error("Unexpected trailing MIDI bytes");
    if(notes.empty())throw std::runtime_error("No pitched notes found");
    struct Tempo {uint64_t tick;double time;uint32_t us;};
    std::vector<Tempo> clock{{0,0,500000}};
    for(auto [tick,us]:tempos){
        auto p=clock.back();
        if(tick==0)clock.back().us=us;
        else clock.push_back({tick,p.time+double(tick-p.tick)*p.us/(ppqn*1000000.),us});
    }
    auto seconds=[&](uint64_t tick){auto i=std::upper_bound(clock.begin(),clock.end(),tick,[](auto v,const Tempo& t){return v<t.tick;});auto p=*--i;return p.time+double(tick-p.tick)*p.us/(ppqn*1000000.);};
    std::vector<ImportedNote> out;out.reserve(notes.size());
    for(auto n:notes)out.push_back({seconds(n.start),seconds(n.end),n.pitch,n.velocity});
    std::sort(out.begin(),out.end(),[](auto a,auto b){if(a.start!=b.start)return a.start<b.start;if(a.pitch!=b.pitch)return a.pitch<b.pitch;return a.end<b.end;});
    return out;
}
struct MidiImportPlan {Song song;size_t notes=0,splits=0;double max_error_ms=0;};
inline MidiImportPlan plan_midi_import(const Song& original,const std::vector<ImportedNote>& notes,unsigned bpm){
    if(bpm<40||bpm>300||notes.empty()||notes.size()>4096)throw std::runtime_error("Invalid import tempo or note count");
    MidiImportPlan plan;plan.song=original;auto& song=plan.song;
    song.bpm=bpm;song.swing=0;song.patterns={};song.shapes={};song.order={};song.bars=1;
    const double unit=60./bpm/16.; // quarter of a sixteenth
    constexpr int limit=song_patterns*song_steps*4;
    struct Quantized{int first,last,pitch,velocity;};
    std::vector<Quantized> quantized;
    for(auto n:notes){
        if(!std::isfinite(n.start)||!std::isfinite(n.end)||n.start<0||n.end<=n.start||n.end>limit*unit+unit/2||n.pitch<0||n.pitch>127||n.velocity<1||n.velocity>127)
            throw std::runtime_error("Note exceeds eight-bar import capacity or is invalid");
        int start=int(std::llround(n.start/(4*unit)))*4;
        int end=std::max(start+1,int(std::llround(n.end/unit)));
        if(end>limit||start>=limit)throw std::runtime_error("Note exceeds eight-bar import capacity after quantization");
        plan.max_error_ms=std::max({plan.max_error_ms,std::abs(start*unit-n.start)*1000,std::abs(end*unit-n.end)*1000});
        quantized.push_back({start,end,n.pitch,n.velocity});
    }
    std::sort(quantized.begin(),quantized.end(),[](auto a,auto b){if(a.first!=b.first)return a.first<b.first;if(a.pitch!=b.pitch)return a.pitch<b.pitch;return a.last<b.last;});
    std::array<int,song_tracks> freeAt{};
    for(auto n:quantized){
        unsigned lane=0;
        while(lane<song_tracks&&(freeAt[lane]>n.first||
            (song.tracks[lane].engine==sample_engine_id&&!song.tracks[lane].sample.pitched)))++lane;
        if(lane==song_tracks)throw std::runtime_error("More overlapping notes than the available pitched lanes; choose another tempo or a simpler passage");
        freeAt[lane]=n.last;
        for(int pos=n.first;pos<n.last;){
            unsigned bar=pos/64,step=(pos%64)/4;int end=std::min(n.last,int((bar+1)*64));
            song.patterns[bar][lane][step]={n.pitch,n.velocity,end-pos,SongChord::Single};
            song.bars=std::max(song.bars,bar+1);song.order[bar]=bar;
            pos=end;if(pos<n.last)++plan.splits;
        }
        ++plan.notes;
    }
    for(unsigned bar=0;bar<song.bars;++bar)song.order[bar]=bar;
    if(!valid_song(song))throw std::runtime_error("Complete the current instrument settings before importing");
    return plan;
}
}
