#include <obs-module.h>
#include <callback/calldata.h>
#include <graphics/graphics.h>
#include <algorithm>
#include <array>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>
#include <memory>
namespace {
constexpr int key_width=60;
struct Config{
    std::string target;
    int octave=4,octaves=2,height=160,channel=0,velocity=100;
    uint32_t white=0xfff4f4f4,black=0xff292929,highlight=0xffc58548;
    bool operator==(const Config&)const=default;
    int first()const{return (octave+1)*12;}
    int width()const{return octaves*7*key_width;}
};
struct Rect{int x,y,w,h,note;};
std::vector<Rect> layout(const Config& c,bool black){
    std::vector<Rect> out;
    constexpr int whites[]={0,2,4,5,7,9,11},blacks[]={1,3,6,8,10},boundaries[]={1,2,4,5,6};
    for(int o=0;o<c.octaves;++o){
        if(!black){
            for(int k=0;k<7;++k)out.push_back({(o*7+k)*key_width+1,0,key_width-2,c.height,c.first()+o*12+whites[k]});
        }else{
            for(int k=0;k<5;++k)out.push_back({(o*7+boundaries[k])*key_width-18,0,36,c.height*62/100,c.first()+o*12+blacks[k]});
        }
    }
    return out;
}
int hit(const Config& c,int x,int y){
    if(x<0||x>=c.width()||y<0||y>=c.height)return -1;
    for(bool black:{true,false})for(auto r:layout(c,black))
        if(x>=r.x&&x<r.x+r.w&&y>=r.y&&y<r.y+r.h)return r.note;
    return -1;
}
using Notes=std::array<unsigned char,128>;
using Ref=std::unique_ptr<obs_source_t,decltype(&obs_source_release)>;
Ref target(const std::string& uuid){
    Ref s(uuid.empty()?nullptr:obs_get_source_by_uuid(uuid.c_str()),obs_source_release);
    if(s&&(!obs_source_get_id(s.get())||std::string_view(obs_source_get_id(s.get()))!="hyperdsp_midi_instrument"||obs_source_removed(s.get())))s.reset();
    return s;
}
bool send(const Config& c,int note,bool down){
    if(note<0||note>127)return false;
    auto s=target(c.target);if(!s)return false;
    calldata_t d;calldata_init(&d);
    calldata_set_int(&d,"status",(down?0x90:0x80)|c.channel);
    calldata_set_int(&d,"data1",note);calldata_set_int(&d,"data2",down?c.velocity:0);
    bool ok=proc_handler_call(obs_source_get_proc_handler(s.get()),"hyperdsp_instrument_midi_v1",&d)&&calldata_bool(&d,"accepted");
    calldata_free(&d);return ok;
}
Notes read_notes(const std::string& uuid){
    Notes out{};auto s=target(uuid);if(!s)return out;
    calldata_t d;calldata_init(&d);
    if(proc_handler_call(obs_source_get_proc_handler(s.get()),"hyperdsp_instrument_notes_v1",&d)){
        const char* p=calldata_string(&d,"velocities");
        if(p&&std::string_view(p).size()==256){
            auto digit=[](char c){return c>='0'&&c<='9'?c-'0':c>='a'&&c<='f'?c-'a'+10:-1;};
            for(size_t i=0;i<out.size();++i){int a=digit(p[2*i]),b=digit(p[2*i+1]);if(a>=0&&b>=0)out[i]=static_cast<unsigned char>(a*16+b);}
        }
    }
    calldata_free(&d);return out;
}
struct State{
    std::mutex mutex;
    Config config,rendered;
    Notes notes{};
    int held=-1;
    bool dragging=false,dirty=true,have_texture=false;
    gs_texture_t* texture=nullptr;
    std::vector<uint32_t> pixels;
    void release_locked(){if(held>=0)send(config,held,false);held=-1;dragging=false;}
    void release(){std::lock_guard lock(mutex);release_locked();}
    ~State(){release();if(texture){obs_enter_graphics();gs_texture_destroy(texture);obs_leave_graphics();}}
    void change(const Config& c){
        std::lock_guard lock(mutex);
        if(c==config)return;
        release_locked();config=c;notes.fill(0);dirty=true;
    }
    void move_locked(int x,int y){
        int note=hit(config,x,y);
        if(note==held)return;
        if(held>=0)send(config,held,false);
        held=-1;
        if(note>=0&&send(config,note,true))held=note;
    }
    void tick(){
        std::string uuid;{std::lock_guard lock(mutex);uuid=config.target;}
        auto snapshot=read_notes(uuid);
        std::lock_guard lock(mutex);if(uuid!=config.target)return;
        if(notes!=snapshot){notes=snapshot;dirty=true;}
    }
    void render(gs_effect_t* effect){
        Config c;Notes snapshot;bool redraw=false;
        {std::lock_guard lock(mutex);c=config;snapshot=notes;redraw=dirty||!have_texture;dirty=false;}
        if(redraw){
            const bool resize=!have_texture||rendered.width()!=c.width()||rendered.height!=c.height;
            if(resize&&texture){gs_texture_destroy(texture);texture=nullptr;have_texture=false;}
            pixels.assign(size_t(c.width())*c.height,0xff161616);
            auto draw=[&](Rect r,bool black){
                uint32_t color=snapshot[r.note]?c.highlight:(black?c.black:c.white);
                for(int y=r.y;y<r.y+r.h;++y){
                    auto line=pixels.begin()+size_t(y)*c.width()+r.x;
                    std::fill_n(line,r.w,color);
                    // A small inset bottom edge gives the keys a physical lip.
                    if(y>=r.y+r.h-3)std::fill_n(line,r.w,(color&0xff000000)|((color&0x00fefefe)>>1));
                }
            };
            for(bool black:{false,true})for(auto r:layout(c,black))draw(r,black);
            const auto* data=reinterpret_cast<const uint8_t*>(pixels.data());
            if(!texture){const uint8_t* planes[]={data};texture=gs_texture_create(c.width(),c.height,GS_RGBA,1,planes,GS_DYNAMIC);}
            else gs_texture_set_image(texture,data,c.width()*4,false);
            have_texture=texture!=nullptr;rendered=c;
        }
        if(!texture)return;
        const bool custom=effect==nullptr;
        if(custom)effect=obs_get_base_effect(OBS_EFFECT_DEFAULT);
        if(!effect)return;
        auto* image=gs_effect_get_param_by_name(effect,"image");
        if(!image)return;
        gs_effect_set_texture(image,texture);
        // OBS supplies an active effect for ordinary source rendering.
        if(custom){while(gs_effect_loop(effect,"Draw"))gs_draw_sprite(texture,0,0,0);}
        else gs_draw_sprite(texture,0,0,0);
    }
};
void defaults(obs_data_t* s){
    obs_data_set_default_int(s,"octave",4);obs_data_set_default_int(s,"octaves",2);obs_data_set_default_int(s,"height",160);
    obs_data_set_default_int(s,"channel",1);obs_data_set_default_int(s,"velocity",100);
    obs_data_set_default_int(s,"white",0xfff4f4f4);obs_data_set_default_int(s,"black",0xff292929);obs_data_set_default_int(s,"highlight",0xffc58548);
}
void update(void* p,obs_data_t* s){
    Config c;c.target=obs_data_get_string(s,"target_uuid");
    c.octave=int(std::clamp<int64_t>(obs_data_get_int(s,"octave"),-1,8));
    c.octaves=int(std::clamp<int64_t>(obs_data_get_int(s,"octaves"),1,std::min(5,9-c.octave)));
    c.height=int(std::clamp<int64_t>(obs_data_get_int(s,"height"),80,400));
    c.channel=int(std::clamp<int64_t>(obs_data_get_int(s,"channel"),1,16))-1;
    c.velocity=int(std::clamp<int64_t>(obs_data_get_int(s,"velocity"),1,127));
    c.white=uint32_t(obs_data_get_int(s,"white"))|0xff000000;
    c.black=uint32_t(obs_data_get_int(s,"black"))|0xff000000;
    c.highlight=uint32_t(obs_data_get_int(s,"highlight"))|0xff000000;
    static_cast<State*>(p)->change(c);
}
void* create(obs_data_t* s,obs_source_t*){try{auto p=std::make_unique<State>();update(p.get(),s);return p.release();}catch(...){return nullptr;}}
void destroy(void* p){delete static_cast<State*>(p);}
const char* name(void*){return "HyperDSP MIDI Keyboard";}
uint32_t width(void* p){auto& s=*static_cast<State*>(p);std::lock_guard lock(s.mutex);return s.config.width();}
uint32_t height(void* p){auto& s=*static_cast<State*>(p);std::lock_guard lock(s.mutex);return s.config.height;}
void tick(void* p,float){static_cast<State*>(p)->tick();}
void render(void* p,gs_effect_t* effect){static_cast<State*>(p)->render(effect);}
void release(void* p){static_cast<State*>(p)->release();}
void focus(void* p,bool on){if(!on)release(p);}
void click(void* p,const obs_mouse_event* e,int32_t type,bool up,uint32_t){
    if(type!=MOUSE_LEFT)return;auto& s=*static_cast<State*>(p);std::lock_guard lock(s.mutex);
    if(up){s.release_locked();return;}
    s.dragging=true;s.move_locked(e->x,e->y);
}
void move(void* p,const obs_mouse_event* e,bool leave){
    auto& s=*static_cast<State*>(p);std::lock_guard lock(s.mutex);
    if(leave||!(e->modifiers&INTERACT_MOUSE_LEFT)){s.release_locked();return;}
    if(s.dragging)s.move_locked(e->x,e->y);
}
obs_properties_t* properties(void* p){
    auto* props=obs_properties_create();
    auto* list=obs_properties_add_list(props,"target_uuid","MIDI Instrument / Chip Lab",OBS_COMBO_TYPE_LIST,OBS_COMBO_FORMAT_STRING);
    obs_property_list_add_string(list,"Choose an instrument","");
    obs_enum_sources([](void* ctx,obs_source_t* s){
        if(std::string_view(obs_source_get_id(s))=="hyperdsp_midi_instrument"&&!obs_source_removed(s))
            obs_property_list_add_string(static_cast<obs_property_t*>(ctx),obs_source_get_name(s),obs_source_get_uuid(s));
        return true;
    },list);
    if(p){auto& s=*static_cast<State*>(p);std::string id;{std::lock_guard lock(s.mutex);id=s.config.target;}
        if(!id.empty()&&!target(id)){auto n=obs_property_list_add_string(list,"Unavailable instrument",id.c_str());obs_property_list_item_disable(list,n,true);}
    }
    obs_properties_add_int(props,"octave","Starting octave (C4 = MIDI 60)",-1,8,1);
    obs_properties_add_int(props,"octaves","Octaves",1,5,1);
    obs_properties_add_int(props,"height","Key height",80,400,1);
    obs_properties_add_int(props,"channel","Play MIDI channel",1,16,1);
    obs_properties_add_int_slider(props,"velocity","Play velocity",1,127,1);
    obs_properties_add_color(props,"white","White keys");
    obs_properties_add_color(props,"black","Black keys");
    obs_properties_add_color(props,"highlight","Active keys");
    obs_properties_add_text(props,"help","Add a MIDI Instrument / Chip Lab source to the active scene, select it above, and open Interact to play. The keyboard is video-only and mirrors delivered MIDI note activity.",OBS_TEXT_INFO);
    return props;
}
}
extern "C" {
obs_source_info midi_keyboard_source={
    .id="hyperdsp_midi_keyboard",.type=OBS_SOURCE_TYPE_INPUT,.output_flags=OBS_SOURCE_VIDEO|OBS_SOURCE_INTERACTION,
    .get_name=name,.create=create,.destroy=destroy,.get_width=width,.get_height=height,
    .get_defaults=defaults,.get_properties=properties,.update=update,.deactivate=release,.hide=release,
    .video_tick=tick,.video_render=render,.mouse_click=click,.mouse_move=move,.focus=focus
};
}
