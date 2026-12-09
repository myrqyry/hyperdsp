#pragma once
#include "song_composer.hpp"
#include <numbers>
#include <span>
#include <vector>

namespace hyperdsp {
struct ShapePoint {
    double x,y;
    bool operator==(const ShapePoint&)const=default;
};
enum class ShapeScale {Major,Minor,MajorPentatonic,MinorPentatonic,Dorian,Chromatic,Count};
inline constexpr std::array<const char*,6> shape_scale_names{"Major","Natural minor","Major pentatonic","Minor pentatonic","Dorian","Chromatic"};
struct ShapeSettings {
    int root=60;
    ShapeScale scale=ShapeScale::Major;
    int velocity=100,gate=75;
    bool reverse=false;
};
using ShapeRow=std::array<SongStep,song_steps>;

inline std::span<const int> shape_scale(ShapeScale scale){
    static constexpr int major[]{0,2,4,5,7,9,11},minor[]{0,2,3,5,7,8,10},
        majPent[]{0,2,4,7,9},minPent[]{0,3,5,7,10},dorian[]{0,2,3,5,7,9,10},
        chromatic[]{0,1,2,3,4,5,6,7,8,9,10,11};
    switch(scale){
    case ShapeScale::Major:return major;
    case ShapeScale::Minor:return minor;
    case ShapeScale::MajorPentatonic:return majPent;
    case ShapeScale::MinorPentatonic:return minPent;
    case ShapeScale::Dorian:return dorian;
    case ShapeScale::Chromatic:return chromatic;
    default:return {};
    }
}
inline int shape_pitch(int root,int degree,std::span<const int> scale){
    const int n=int(scale.size());
    auto pitch=[&](int d){
        int octave=d/n,index=d%n;
        if(index<0){--octave;index+=n;}
        return root+12*octave+scale[index];
    };
    // Fold by octaves so the output never leaves MIDI or the chosen scale.
    int note=pitch(degree);
    while(note<0)note+=12;
    while(note>127)note-=12;
    return note;
}
inline std::optional<ShapeRow> shape_song_row(std::vector<ShapePoint> points,ShapeSettings settings){
    auto scale=shape_scale(settings.scale);
    if(points.size()<3||points.size()>song_steps||scale.empty()||
       settings.root<0||settings.root>127||settings.velocity<1||settings.velocity>127||
       settings.gate<1||settings.gate>100)return {};
    double centerY=0;
    for(auto p:points){
        if(!std::isfinite(p.x)||!std::isfinite(p.y)||p.x<0||p.x>1||p.y<0||p.y>1)return {};
        centerY+=p.y;
    }
    // Keep the first vertex as the loop origin when reversing traversal.
    if(settings.reverse)std::reverse(points.begin()+1,points.end());
    std::array<double,song_steps> lengths{};
    const unsigned n=unsigned(points.size());
    double total=0,area=0;
    for(unsigned i=0;i<n;++i){
        const auto a=points[i],b=points[(i+1)%n];
        lengths[i]=std::hypot(b.x-a.x,b.y-a.y);
        if(lengths[i]<1e-5)return {};
        total+=lengths[i];area+=a.x*b.y-a.y*b.x;
    }
    // Reject collinear/zero signed-area loops rather than generating
    // arbitrary pitches. Crossed loops with nonzero signed area are allowed.
    if(std::abs(area)<1e-6)return {};
    // Quantize proportional edge lengths, retaining at least one step
    // per vertex. Resolve rounding by largest residual in traversal order.
    std::array<unsigned,song_steps> steps{};
    std::array<double,song_steps> ideal{};
    unsigned assigned=0;
    for(unsigned i=0;i<n;++i){
        ideal[i]=song_steps*lengths[i]/total;
        steps[i]=std::max(1u,unsigned(std::floor(ideal[i])));
        assigned+=steps[i];
    }
    while(assigned<song_steps){
        unsigned best=0;
        for(unsigned i=1;i<n;++i)
            if(ideal[i]-steps[i]>ideal[best]-steps[best]+1e-9)best=i;
        ++steps[best];++assigned;
    }
    while(assigned>song_steps){
        unsigned best=n;
        for(unsigned i=0;i<n;++i)
            if(steps[i]>1&&(best==n||steps[i]-ideal[i]>steps[best]-ideal[best]+1e-9))best=i;
        if(best==n)return {};
        --steps[best];--assigned;
    }
    int degree=int(std::lround((.5-centerY/n)*2*scale.size()));
    ShapeRow row{};unsigned onset=0;
    for(unsigned i=0;i<n;++i){
        if(i){
            auto a=points[i-1],b=points[i],c=points[(i+1)%n];
            const double ax=b.x-a.x,ay=b.y-a.y,bx=c.x-b.x,by=c.y-b.y;
            const double turn=std::atan2(ax*by-ay*bx,ax*bx+ay*by);
            degree+=int(std::lround(4*turn/std::numbers::pi));
        }
        const int gate=std::clamp(int(std::lround(steps[i]*4*settings.gate/100.)),1,int(steps[i]*4));
        row[onset]={shape_pitch(settings.root,degree,scale),settings.velocity,gate};
        onset+=steps[i];
    }
    return row;
}
}
