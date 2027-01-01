#pragma once
#include "chip_instrument.hpp"
#include "bass_instrument.hpp"
#include "sample_instrument.hpp"
#include "clap_instrument.hpp"
#include "platform/native_library.hpp"
#include <jansson.h>
#include <string>
#include <cstdlib>
#include <optional>
#include <vector>
namespace hyperdsp {
inline constexpr unsigned song_tracks=4,song_patterns=8,song_steps=16,song_bars=32;
struct ShapePoint{
    double x,y;
    bool operator==(const ShapePoint&)const=default;
};
enum class ShapeScale {Major,Minor,MajorPentatonic,MinorPentatonic,Dorian,Chromatic,Count};
struct ShapeSettings{
    int root=60;
    ShapeScale scale=ShapeScale::Major;
    int velocity=100,gate=75;
    bool reverse=false;
    bool operator==(const ShapeSettings&)const=default;
};
struct ShapeSketch{
    std::vector<ShapePoint> points;
    ShapeSettings settings;
    bool snap=true,pan=false;
    bool operator==(const ShapeSketch&)const=default;
};
using ShapeSketches=std::array<ShapeSketch,song_tracks>;
using SongShapes=std::array<ShapeSketches,song_patterns>;
inline bool valid_song_shapes(const SongShapes& shapes){
    for(const auto& pattern:shapes)for(const auto& sketch:pattern){
        const auto& s=sketch.settings;
        if(sketch.points.size()>song_steps||s.root<0||s.root>127||unsigned(s.scale)>=unsigned(ShapeScale::Count)||
           s.velocity<1||s.velocity>127||s.gate<1||s.gate>100)return false;
        for(auto p:sketch.points)if(!std::isfinite(p.x)||!std::isfinite(p.y)||p.x<0||p.x>1||p.y<0||p.y>1)return false;
    }
    return true;
}
inline constexpr unsigned sample_engine_id=1001;
enum class SongChord:int{Single,Fifth,Major,Minor,Sus2,Sus4,Diminished,Augmented,Count};
inline constexpr std::array<const char*,8> song_chord_names{"Single","Fifth","Major","Minor","Sus2","Sus4","Diminished","Augmented"};
inline constexpr std::array<std::array<int,3>,8> song_chord_intervals{{{0,-1,-1},{0,7,-1},{0,4,7},{0,3,7},{0,2,7},{0,5,7},{0,3,6},{0,4,8}}};
struct SongStep{
    int note=-1,velocity=100,length=3; // quarter-step units (1/64 bar)
    SongChord chord=SongChord::Single;
    bool operator==(const SongStep&)const=default;
};
// Evenly spaced hits on the existing 16-step grid. Positive rotation
// moves hits later in the bar; generated cells are ordinary editable notes.
inline std::array<SongStep,song_steps> euclidean_song_row(unsigned hits,unsigned rotation,int note,int velocity){
    if(hits>song_steps||note<0||note>127||velocity<1||velocity>127)
        throw std::invalid_argument("Invalid rhythm generator settings");
    std::array<SongStep,song_steps> row{};
    rotation%=song_steps;
    for(unsigned i=0;i<song_steps;++i)
        if((i*hits)%song_steps<hits)row[(i+rotation)%song_steps]={note,velocity};
    return row;
}
// A monophonic lane sustains until its next onset or the end of the bar.
inline unsigned song_gate_units(const std::array<SongStep,song_steps>& row,unsigned step){
    if(step>=song_steps||row[step].note<0)return 0;
    unsigned end=song_steps;
    for(unsigned i=step+1;i<song_steps;++i)if(row[i].note>=0){end=i;break;}
    return std::min(unsigned(std::clamp(row[step].length,1,64)),(end-step)*4);
}
struct SongTrack{
    unsigned engine=1,preset=0,volume=80;
    std::string sample_path;
    int pan=0;
    bool mute=false,solo=false;
    SampleSettings sample;
    std::string clap_id;
    ClapPatch clap_params;
    ClapState clap_state;
    bool operator==(const SongTrack&)const=default;
};
struct SongMixChannel{
    unsigned volume=80;int pan=0;bool mute=false,solo=false;
    bool operator==(const SongMixChannel&)const=default;
};
using SongMix=std::array<SongMixChannel,song_tracks>;
using SongPeaks=std::array<std::array<float,2>,song_tracks>;
inline bool valid_song_mix(const SongMix& mix){
    for(auto m:mix)if(m.volume>100||m.pan< -100||m.pan>100)return false;
    return true;
}
inline bool song_audible(const SongMix& mix,unsigned t){
    return !mix[t].mute&&mix[t].volume&&
        (mix[t].solo||std::none_of(mix.begin(),mix.end(),[](auto m){return m.solo;}));
}
inline unsigned song_preset_count(unsigned engine){
    return (engine==sample_engine_id||engine==clap_engine_id)?1:engine==bass_engine_id?unsigned(bass_presets.size()):engine>0&&engine<=chip_count?unsigned(chip_presets(ChipKind(engine-1)).size()):0;
}
// Native pitched voice limits; noise presets on reserved-channel chips
// remain single-note. Never synthesize extra hardware instances for chords.
inline unsigned song_chord_capacity(const SongTrack& track){
    if(track.engine==clap_engine_id)return 3;
    if(track.engine==0||track.engine>chip_count)return 1;
    auto k=ChipKind(track.engine-1);
    switch(k){
    case ChipKind::SN76489:case ChipKind::NES:case ChipKind::GameBoy:case ChipKind::PCEngine:
        if(const auto& patch=chip_presets(k)[std::min<unsigned>(track.preset,chip_presets(k).size()-1)];
           patch.noise||(k==ChipKind::GameBoy&&chip_has_factory_wave(patch)))return 1;
        return 3;
    case ChipKind::TIA:return 2;
    default:return 3;
    }
}
inline std::array<int,3> song_pitches(const SongTrack& track,const SongStep& cell){
    std::array<int,3> pitches{-1,-1,-1};
    if(cell.note<0||cell.note>127)return pitches;
    auto c=unsigned(cell.chord);if(c>=song_chord_intervals.size())return pitches;
    for(unsigned i=0;i<song_chord_capacity(track);++i){
        int interval=song_chord_intervals[c][i];
        if(interval>=0&&cell.note+interval<=127)pitches[i]=cell.note+interval;
    }
    return pitches;
}
// 480 PPQN. Swing delays odd sixteenths by up to half a step;
// interpolate gate boundaries within the stretched/compressed step.
inline uint64_t song_tick(uint64_t step,unsigned quarter,unsigned swing){
    auto onset=[swing](uint64_t s){return s*120+(s%2?std::min(swing,100u)*60/100:0);};
    step+=quarter/4;quarter%=4;
    return onset(step)+(onset(step+1)-onset(step))*quarter/4;
}
using SongPatterns=std::array<std::array<std::array<SongStep,song_steps>,song_tracks>,song_patterns>;
struct Song{
    unsigned bpm=120,bars=4,swing=0;
    std::array<SongTrack,song_tracks> tracks{{{17,0,80},{19,0,65},{1,0,65},{bass_engine_id,0,70}}};
    SongPatterns patterns{};
    SongShapes shapes{};
    std::array<unsigned,song_bars> order{};
    bool operator==(const Song&)const=default;
};
inline SongMix song_mix(const Song& song){
    SongMix mix{};
    for(unsigned t=0;t<song_tracks;++t){auto& v=song.tracks[t];mix[t]={v.volume,v.pan,v.mute,v.solo};}
    return mix;
}
inline bool song_polyphonic(const Song& song,unsigned track){
    for(const auto& p:song.patterns)for(const auto& cell:p[track])
        if(song_pitches(song.tracks[track],cell)[1]>=0)return true;
    return false;
}
inline bool same_song_layout(const Song& a,const Song& b){
    if(a.bpm!=b.bpm||a.bars!=b.bars||a.swing!=b.swing||a.order!=b.order)return false;
    for(unsigned t=0;t<song_tracks;++t){
        const auto& x=a.tracks[t];const auto& y=b.tracks[t];
        if(x.engine!=y.engine||x.preset!=y.preset||x.sample_path!=y.sample_path||x.sample!=y.sample||x.clap_id!=y.clap_id||x.clap_params!=y.clap_params||x.clap_state!=y.clap_state||(x.engine!=clap_engine_id&&song_polyphonic(a,t)!=song_polyphonic(b,t)))return false;
    }
    return true;
}
inline bool valid_song_patterns(const SongPatterns& patterns){
    for(const auto& p:patterns)for(const auto& t:p)for(auto v:t)
        if(v.note< -1||v.note>127||v.velocity<1||v.velocity>127||v.length<1||v.length>64||unsigned(v.chord)>=unsigned(SongChord::Count))return false;
    return true;
}
inline bool valid_clap_identity(const std::string& id){
    if(id.size()>4096||!id.starts_with("clap:")||id.find(char(0))!=std::string::npos||id.find_first_of("\r\n")!=std::string::npos)return false;
    auto sep=id.find('\t');
    return sep!=std::string::npos&&sep>5&&sep+1<id.size()&&id.find('\t',sep+1)==std::string::npos&&
        platform::absolute_library_path(id.substr(5,sep-5));
}
inline bool valid_song(const Song& s){
    if(s.bpm<40||s.bpm>300||s.bars<1||s.bars>song_bars||s.swing>100||!valid_song_mix(song_mix(s)))return false;
    for(auto t:s.tracks)if(!song_preset_count(t.engine)||t.preset>=song_preset_count(t.engine)||t.volume>100||!valid_sample_settings(t.sample)||t.sample_path.size()>4096||t.sample_path.find(char(0))!=std::string::npos||(t.engine==sample_engine_id&&!platform::absolute_library_path(t.sample_path)))return false;
    for(const auto& t:s.tracks)if(t.engine==clap_engine_id?!valid_clap_identity(t.clap_id):!t.clap_id.empty())return false;
    for(const auto& t:s.tracks){
        if(t.clap_state&&(t.engine!=clap_engine_id||!t.clap_params.empty()||t.clap_state->size()>clap_state_limit))return false;
        if(t.clap_params.size()>256||(t.engine!=clap_engine_id&&!t.clap_params.empty()))return false;
        for(auto [id,value]:t.clap_params)if(id==UINT32_MAX||!std::isfinite(value))return false;
    }
    for(auto p:s.order)if(p>=song_patterns)return false;
    return valid_song_patterns(s.patterns)&&valid_song_shapes(s.shapes);
}
inline std::string encode_song(const Song& s){
    if(!valid_song(s))return {};
    const bool hasShapes=s.shapes!=SongShapes{};
    const bool hasClap=std::any_of(s.tracks.begin(),s.tracks.end(),[](const auto& t){return t.engine==clap_engine_id;});
    const bool hasPatch=std::any_of(s.tracks.begin(),s.tracks.end(),[](const auto& t){return !t.clap_params.empty();});
    const bool hasState=std::any_of(s.tracks.begin(),s.tracks.end(),[](const auto& t){return t.clap_state.has_value();});
    const bool hasWarp=std::any_of(s.tracks.begin(),s.tracks.end(),[](const auto& t){return t.sample.duration!=100;});
    auto* root=json_object();json_object_set_new(root,"schema",json_integer(hasWarp?11:hasState?10:hasPatch?9:hasClap?8:hasShapes?7:6));json_object_set_new(root,"bpm",json_integer(s.bpm));json_object_set_new(root,"bars",json_integer(s.bars));json_object_set_new(root,"swing",json_integer(s.swing));
    auto* tracks=json_array();auto* patterns=json_array();auto* order=json_array();
    json_object_set_new(root,"tracks",tracks);json_object_set_new(root,"patterns",patterns);json_object_set_new(root,"order",order);
    for(auto t:s.tracks){
        auto* track=json_pack("[iiisi bb]",int(t.engine),int(t.preset),int(t.volume),t.sample_path.c_str(),t.pan,int(t.mute),int(t.solo));
        const auto& x=t.sample;
        json_array_append_new(track,json_pack("[iiiiiiiibbbb]",x.start,x.end,x.root,x.tune,x.attack,x.decay,x.sustain,x.release,int(x.pitched),int(x.reverse),int(x.loop),int(x.gated)));
        if(hasWarp)json_array_append_new(json_array_get(track,7),json_integer(x.duration));
        if(hasClap||hasWarp)json_array_append_new(track,json_string(t.clap_id.c_str()));
        if(hasPatch||hasState||hasWarp){
            auto* params=json_array();
            for(auto [id,value]:t.clap_params)json_array_append_new(params,json_pack("[If]",static_cast<json_int_t>(id),value));
            json_array_append_new(track,params);
        }
        if(hasState||hasWarp)json_array_append_new(track,t.clap_state?json_string(encode_clap_state(*t.clap_state).c_str()):json_null());
        json_array_append_new(tracks,track);
    }
    for(auto p:s.order)json_array_append_new(order,json_integer(p));
    for(auto& p:s.patterns){
        auto* pattern=json_array();json_array_append_new(patterns,pattern);
        for(auto& t:p){auto* row=json_array();json_array_append_new(pattern,row);
            for(auto v:t)json_array_append_new(row,json_pack("[iiii]",v.note,v.velocity,v.length,int(v.chord)));}
    }
    if(hasShapes||hasClap||hasWarp){
        auto* shapes=json_array();json_object_set_new(root,"shapes",shapes);
        for(unsigned p=0;p<song_patterns;++p)for(unsigned t=0;t<song_tracks;++t){
            const auto& sketch=s.shapes[p][t];if(sketch==ShapeSketch{})continue;
            const auto& v=sketch.settings;auto* points=json_array();
            for(auto point:sketch.points)json_array_append_new(points,json_pack("[ff]",point.x,point.y));
            json_array_append_new(shapes,json_pack("[iiiiii bbbo]",int(p),int(t),v.root,int(v.scale),v.velocity,v.gate,int(v.reverse),int(sketch.snap),int(sketch.pan),points));
        }
    }
    char* bytes=json_dumps(root,JSON_COMPACT|JSON_SORT_KEYS);std::string out=bytes?bytes:"";std::free(bytes);json_decref(root);return out;
}
inline bool decode_song(std::string_view bytes,Song& result){
    if(bytes.empty()||bytes.size()>1048576)return false;
    auto* root=json_loadb(bytes.data(),bytes.size(),JSON_REJECT_DUPLICATES,nullptr);
    if(!root)return false;
    std::unique_ptr<json_t,decltype(&json_decref)> owner(root,json_decref);
    auto integer=[](json_t* v,int lo,int hi,int& out){if(!json_is_integer(v))return false;auto n=json_integer_value(v);if(n<lo||n>hi)return false;out=int(n);return true;};
    auto array=[](json_t* v,unsigned n){return json_is_array(v)&&json_array_size(v)==n;};
    Song candidate;int n=0,schema=0;
    if(!integer(json_object_get(root,"schema"),1,11,schema)||!integer(json_object_get(root,"bpm"),40,300,n))return false;
    candidate.bpm=unsigned(n);if(!integer(json_object_get(root,"bars"),1,song_bars,n))return false;candidate.bars=unsigned(n);
    if(schema>=4){if(!integer(json_object_get(root,"swing"),0,100,n))return false;candidate.swing=unsigned(n);}
    auto* tracks=json_object_get(root,"tracks");auto* patterns=json_object_get(root,"patterns");auto* order=json_object_get(root,"order");
    if(!array(tracks,song_tracks)||!array(patterns,song_patterns)||!array(order,song_bars))return false;
    for(unsigned i=0;i<song_tracks;++i){auto* t=json_array_get(tracks,i);int e,p,v;
        if(!array(t,schema>=10?11:schema>=9?10:schema>=8?9:schema>=6?8:schema>=5?7:schema==1?3:4)||!integer(json_array_get(t,0),1,schema>=8?clap_engine_id:schema==1?bass_engine_id:sample_engine_id,e)||!integer(json_array_get(t,1),0,127,p)||!integer(json_array_get(t,2),0,100,v))return false;
        candidate.tracks[i]={unsigned(e),unsigned(p),unsigned(v)};
        if(schema>=2){auto* path=json_array_get(t,3);if(!json_is_string(path)||json_string_length(path)>4096)return false;
            candidate.tracks[i].sample_path.assign(json_string_value(path),json_string_length(path));}
        if(schema>=5){
            int pan=0;auto* mute=json_array_get(t,5);auto* solo=json_array_get(t,6);
            if(!integer(json_array_get(t,4),-100,100,pan)||!json_is_boolean(mute)||!json_is_boolean(solo))return false;
            candidate.tracks[i].pan=pan;candidate.tracks[i].mute=json_is_true(mute);candidate.tracks[i].solo=json_is_true(solo);
        }
        if(schema>=8){
            auto* identity=json_array_get(t,8);
            if(!json_is_string(identity)||json_string_length(identity)>4096)return false;
            candidate.tracks[i].clap_id.assign(json_string_value(identity),json_string_length(identity));
        }
        if(schema>=9){
            auto* params=json_array_get(t,9);
            if(!json_is_array(params)||json_array_size(params)>256)return false;
            for(size_t j=0;j<json_array_size(params);++j){
                auto* param=json_array_get(params,j);
                if(!array(param,2)||!json_is_integer(json_array_get(param,0))||!json_is_number(json_array_get(param,1)))return false;
                auto id=json_integer_value(json_array_get(param,0));double value=json_number_value(json_array_get(param,1));
                if(id<0||id>=UINT32_MAX||!std::isfinite(value)||!candidate.tracks[i].clap_params.emplace(uint32_t(id),value).second)return false;
            }
        }
        if(schema>=10){
            auto* state=json_array_get(t,10);
            if(!json_is_null(state)){
                if(!json_is_string(state))return false;
                auto decoded=decode_clap_state({json_string_value(state),json_string_length(state)});
                if(!decoded)return false;
                candidate.tracks[i].clap_state=std::move(decoded);
            }
        }
        if(schema>=6){
            auto* x=json_array_get(t,7);auto& v=candidate.tracks[i].sample;
            if(!array(x,schema>=11?13:12)||!integer(json_array_get(x,0),0,999,v.start)||!integer(json_array_get(x,1),1,1000,v.end)||
                !integer(json_array_get(x,2),0,127,v.root)||!integer(json_array_get(x,3),-24,24,v.tune)||
                !integer(json_array_get(x,4),0,2000,v.attack)||!integer(json_array_get(x,5),0,2000,v.decay)||
                !integer(json_array_get(x,6),0,100,v.sustain)||!integer(json_array_get(x,7),0,2000,v.release))return false;
            for(unsigned j=8;j<12;++j)if(!json_is_boolean(json_array_get(x,j)))return false;
            v.pitched=json_is_true(json_array_get(x,8));v.reverse=json_is_true(json_array_get(x,9));
            v.loop=json_is_true(json_array_get(x,10));v.gated=json_is_true(json_array_get(x,11));
            if(schema>=11&&!integer(json_array_get(x,12),50,200,v.duration))return false;
        }
    }
    for(unsigned i=0;i<song_bars;++i){if(!integer(json_array_get(order,i),0,song_patterns-1,n))return false;candidate.order[i]=unsigned(n);}
    for(unsigned p=0;p<song_patterns;++p){
        auto* pattern=json_array_get(patterns,p);if(!array(pattern,song_tracks))return false;
        for(unsigned t=0;t<song_tracks;++t){
            auto* row=json_array_get(pattern,t);if(!array(row,song_steps))return false;
            for(unsigned i=0;i<song_steps;++i){auto* cell=json_array_get(row,i);int note,vel,len=3,chord=0;
                if(!array(cell,schema>=4?4:schema>=3?3:2)||!integer(json_array_get(cell,0),-1,127,note)||!integer(json_array_get(cell,1),1,127,vel))return false;
                if(schema>=3&&!integer(json_array_get(cell,2),1,64,len))return false;
                if(schema>=4&&!integer(json_array_get(cell,3),0,int(SongChord::Count)-1,chord))return false;
                candidate.patterns[p][t][i]={note,vel,len,SongChord(chord)};
            }
        }
    }
    if(schema>=7){
        auto* shapes=json_object_get(root,"shapes");
        if(!json_is_array(shapes)||json_array_size(shapes)>song_patterns*song_tracks)return false;
        std::array<std::array<bool,song_tracks>,song_patterns> seen{};
        for(size_t i=0;i<json_array_size(shapes);++i){
            auto* sketch=json_array_get(shapes,i);int p,t,scale;
            if(!array(sketch,10)||!integer(json_array_get(sketch,0),0,song_patterns-1,p)||
               !integer(json_array_get(sketch,1),0,song_tracks-1,t)||seen[p][t])return false;
            seen[p][t]=true;auto& out=candidate.shapes[p][t];auto& v=out.settings;
            if(!integer(json_array_get(sketch,2),0,127,v.root)||!integer(json_array_get(sketch,3),0,int(ShapeScale::Count)-1,scale)||
               !integer(json_array_get(sketch,4),1,127,v.velocity)||!integer(json_array_get(sketch,5),1,100,v.gate))return false;
            for(int j=6;j<9;++j)if(!json_is_boolean(json_array_get(sketch,j)))return false;
            v.scale=ShapeScale(scale);v.reverse=json_is_true(json_array_get(sketch,6));
            out.snap=json_is_true(json_array_get(sketch,7));out.pan=json_is_true(json_array_get(sketch,8));
            auto* points=json_array_get(sketch,9);if(!json_is_array(points)||json_array_size(points)>song_steps)return false;
            for(size_t j=0;j<json_array_size(points);++j){
                auto* point=json_array_get(points,j);
                if(!array(point,2)||!json_is_number(json_array_get(point,0))||!json_is_number(json_array_get(point,1)))return false;
                out.points.push_back({json_number_value(json_array_get(point,0)),json_number_value(json_array_get(point,1))});
            }
        }
    }
    if(!valid_song(candidate))return false;
    result=candidate;return true;
}
// One worker owns this player. Exact rational sixteenth-note boundaries,
// no GUI timer or per-block rounding. Note durations use quarter-step units; default gate is 3/4 step.
class SongPlayer{
    Song song_;unsigned rate_;
    std::optional<SongPatterns> pending_patterns_;
    void apply_patterns(){if(pending_patterns_){song_.patterns=*pending_patterns_;pending_patterns_.reset();}}
    std::array<std::unique_ptr<Instrument>,song_tracks> voices_;
    std::array<std::array<int,3>,song_tracks> held_{};
    std::array<float,960> l_{},r_{};
    SongMix mix_{};
    SongPeaks current_{},target_{},peaks_{};
    unsigned ramp_=0;
    void targets(){
        for(unsigned t=0;t<song_tracks;++t){
            float v=song_audible(mix_,t)?mix_[t].volume/100.f:0.f;
            target_[t]={v*(1-std::max(0,mix_[t].pan)/100.f),v*(1-std::max(0,-mix_[t].pan)/100.f)};
        }
    }
    std::array<uint64_t,song_tracks> off_{};
    bool playing_=false,loop_=false;
    int pattern_=-1;
    uint64_t frame_=0,step_=0;
    uint64_t boundary(uint64_t s,unsigned quarter=0)const{return song_tick(s,quarter,song_.swing)*uint64_t(rate_)*60/(480*song_.bpm);}
    void release(unsigned t){
        for(auto& pitch:held_[t])if(pitch>=0){voices_[t]->midi({0x80,unsigned(pitch),0});pitch=-1;}
    }
    unsigned total_steps()const{return pattern_>=0?song_steps:song_.bars*song_steps;}
    void begin(){
        unsigned pat=pattern_>=0?unsigned(pattern_):song_.order[(step_/song_steps)%song_.bars];
        for(unsigned t=0;t<song_tracks;++t){
            const auto& row=song_.patterns[pat][t];
            auto cell=row[step_%song_steps];
            if(cell.note>=0){
                release(t);off_[t]=boundary(step_,song_gate_units(row,unsigned(step_%song_steps)));
                held_[t]=song_pitches(song_.tracks[t],cell);
                for(int pitch:held_[t])if(pitch>=0)voices_[t]->midi({0x90,unsigned(pitch),unsigned(cell.velocity)});
            }
        }
    }
public:
    SongPlayer(const Song& song,unsigned rate,const std::vector<std::string>& allowed={}):song_(song),rate_(rate){
        if(!valid_song(song))throw std::invalid_argument("Invalid song");
        if(rate<8000||rate>192000)throw std::invalid_argument("Unsupported song sample rate: "+std::to_string(rate)+" Hz (supported 8000-192000 Hz)");
        for(auto& h:held_)h.fill(-1);
        mix_=song_mix(song);targets();current_=target_;
        for(unsigned t=0;t<song_tracks;++t){auto v=song.tracks[t];
            float gain=.22f;
            if(v.engine==clap_engine_id){
#ifdef HYPERDSP_CLAP_ENGINE_AVAILABLE
                if(std::find(allowed.begin(),allowed.end(),v.clap_id)==allowed.end())throw std::runtime_error("CLAP instrument missing from local scanned catalog");
                voices_[t]=std::make_unique<ClapInstrument>(v.clap_id,rate,gain,v.clap_params,v.clap_state);
#else
                throw std::runtime_error("CLAP instrument hosting requires Linux");
#endif
            }else if(v.engine==sample_engine_id)voices_[t]=std::make_unique<SampleInstrument>(v.sample_path,rate,gain,v.sample);
            else if(v.engine==bass_engine_id)voices_[t]=std::make_unique<BassInstrument>(rate,gain,v.preset);
            else voices_[t]=std::make_unique<ChipInstrument>(ChipKind(v.engine-1),rate,gain,v.preset,ChipSettings{},!song_polyphonic(song,t));
        }
    }
    // The rendering worker is the sole owner. A bounded value copy is
    // adopted at the next step, never halfway through a note or sample.
    bool replace_patterns(const SongPatterns& patterns){
        if(!valid_song_patterns(patterns))return false;
        Song candidate=song_;candidate.patterns=patterns;
        if(!same_song_layout(song_,candidate))return false;
        if(playing_)pending_patterns_=patterns;
        else{song_.patterns=patterns;pending_patterns_.reset();}
        return true;
    }
    bool set_mix(const SongMix& mix){
        if(!valid_song_mix(mix))return false;
        if(mix==mix_)return true;
        mix_=mix;targets();ramp_=playing_?std::max(1u,rate_/200):0;
        if(!ramp_)current_=target_;
        return true;
    }
    const SongPeaks& peaks()const{return peaks_;}
    bool patterns_pending()const{return pending_patterns_.has_value();}
    void stop(){playing_=false;peaks_={};current_=target_;ramp_=0;for(auto& h:held_)h.fill(-1);for(auto& v:voices_)v->panic();apply_patterns();}
    void start(int pattern,bool loop){
        stop();if(pattern< -1||pattern>=int(song_patterns))return;
        pattern_=pattern;loop_=loop;frame_=step_=0;playing_=true;begin();
    }
    bool healthy()const{return std::all_of(voices_.begin(),voices_.end(),[](const auto& v){return v->healthy();});}
    bool playing()const{return playing_;}
    unsigned step()const{return unsigned(step_%song_steps);}
    unsigned bar()const{return unsigned((step_/song_steps)%song_.bars);}
    unsigned pattern()const{return pattern_>=0?unsigned(pattern_):song_.order[bar()];}
    void render(float* left,float* right,unsigned count){
        std::fill_n(left,count,0.f);std::fill_n(right,count,0.f);
        peaks_={};
        unsigned offset=0;
        while(playing_&&offset<count){
            for(unsigned t=0;t<song_tracks;++t)if(held_[t][0]>=0&&frame_>=off_[t])release(t);
            auto edge=boundary(step_+1);
            if(frame_>=edge){
                ++step_;
                if(step_>=total_steps()&&!loop_){stop();break;}
                apply_patterns();begin();continue;
            }
            for(unsigned t=0;t<song_tracks;++t)if(held_[t][0]>=0)edge=std::min(edge,off_[t]);
            unsigned n=unsigned(std::min<uint64_t>({count-offset,l_.size(),edge-frame_}));
            // All channels keep advancing, including muted ones. The
            // shared ramp is evaluated by frame, not block partition.
            for(unsigned t=0;t<song_tracks;++t)if(voices_[t]->render(l_.data(),r_.data(),n)){
                auto gain=current_[t];
                for(unsigned i=0;i<n;++i){
                    if(i<ramp_)for(unsigned c=0;c<2;++c)gain[c]+=(target_[t][c]-gain[c])/float(ramp_-i);
                    else gain=target_[t];
                    float l=l_[i]*gain[0],r=r_[i]*gain[1];
                    peaks_[t][0]=std::max(peaks_[t][0],std::abs(l));peaks_[t][1]=std::max(peaks_[t][1],std::abs(r));
                    left[offset+i]+=l;right[offset+i]+=r;
                }
                current_[t]=gain;
            }
            ramp_-=std::min(ramp_,n);
            for(unsigned i=0;i<n;++i){
                left[offset+i]=std::clamp(left[offset+i],-1.f,1.f);
                right[offset+i]=std::clamp(right[offset+i],-1.f,1.f);
            }
            frame_+=n;offset+=n;
        }
    }
};
}
