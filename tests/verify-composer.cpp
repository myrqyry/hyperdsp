#include "framework/dsp/song_composer.hpp"
#include "framework/dsp/song_shape.hpp"
#include "framework/dsp/song_midi_export.hpp"
#include "framework/dsp/song_wav_export.hpp"
#include <cstdio>
#include <cmath>
#include <vector>
#include <filesystem>
#include <fstream>
#include <chrono>
using namespace hyperdsp;
static std::vector<float> render(SongPlayer& player,unsigned frames,unsigned block){
    std::vector<float> a(frames),b(frames);
    for(unsigned p=0;p<frames;){unsigned n=std::min(block,frames-p);player.render(a.data()+p,b.data()+p,n);p+=n;}
    for(float v:a)if(!std::isfinite(v)||std::abs(v)>1)throw 1;
    return a;
}
static double rms(const std::vector<float>& a,unsigned l,unsigned r){double s=0;for(unsigned i=l;i<r;++i)s+=a[i]*a[i];return std::sqrt(s/(r-l));}
int main(int argc,char** argv){
#ifdef HYPERDSP_CLAP_MAIN_OWNER
    if(!clap_live::Service::instance().bind_main_thread())return 2;
#endif
#ifdef HYPERDSP_CLAP_ENGINE_AVAILABLE
    if(argc==2||argc==3){
        const bool fixture=argc==2||std::string_view(argv[2])=="org.hyperdsp.test.mono";
        std::string id=std::string("clap:")+argv[1]+"\t"+(argc==2?"org.hyperdsp.test.synth":argv[2]);
        Song s;s.bars=1;s.tracks[0].engine=clap_engine_id;s.tracks[0].clap_id=id;s.tracks[0].volume=100;
        for(unsigned t=1;t<song_tracks;++t)s.tracks[t].volume=0;
        s.patterns[0][0][0]={60,100,4,SongChord::Major};
        Song decoded;if(!decode_song(encode_song(s),decoded)||decoded!=s)return 110;
        if(fixture){
            ClapInstrument direct(id,48000,1);
            std::array<float,256> l{},r{};direct.midi({0x90,60,100});
            if(!direct.render(l.data(),r.data(),256)||l!=r||l[0]<=0)return 116;
            direct.panic();if(!direct.render(l.data(),r.data(),256)||l!=r||l[0]!=0)return 117;
        }

        try{SongPlayer denied(s,48000);return 111;}catch(const std::exception&){}
        SongPlayer player(s,48000,{id}),other(s,48000,{id});
        player.start(0,false);other.start(0,false);
        auto a=render(player,12000,317),b=render(other,12000,960);
        if(fixture&&(a!=b||rms(a,0,6000)<.01||rms(a,6000,12000)>1e-6))return 112;
        if(!fixture&&rms(a,0,6000)<.0001)return 112;
        player.start(0,false);if(fixture&&render(player,12000,499)!=a)return 113;
        std::printf("CLAP_INSTRUMENT_RMS %g\n",rms(a,0,6000));
        std::string wav;
        if(!render_song_wav(s,48000,[&](std::string_view v){wav+=v;return true;},[](uint64_t,uint64_t){return true;},{id})||wav.size()!=384044)return 114;
        if(encode_song_midi(s).find("CLAP")==std::string::npos)return 115;
        if(fixture){
            auto patch=s;patch.tracks[0].clap_params={{17,.25}};
            if(same_song_layout(s,patch)||!decode_song(encode_song(patch),decoded)||decoded!=patch)return 118;
            SongPlayer edited(patch,48000,{id});edited.start(0,false);
            auto quieter=render(edited,12000,317);
            if(std::abs(rms(quieter,0,6000)/rms(a,0,6000)-.25)>1e-6)return 119;
            edited.start(0,false);if(render(edited,12000,317)!=quieter)return 120;
            for(auto bad:ClapPatch{{17,3},{18,.5},{99,1}}){
                auto invalid=patch;invalid.tracks[0].clap_params={{bad.first,bad.second}};
                try{SongPlayer denied(invalid,48000,{id});return 121;}catch(const std::exception&){}
            }
            auto invalid=patch;invalid.tracks[0].clap_params={{17,std::numeric_limits<double>::infinity()}};
            if(valid_song(invalid)||!encode_song(invalid).empty())return 122;
            invalid=s;invalid.tracks[1].clap_params={{17,.5}};
            if(valid_song(invalid))return 123;
            ClapInstrument frozen(id,48000,1,{{17,.25}});
            auto state=frozen.snapshot();
            if(!state||state->empty())return 124;
            auto native=s;native.tracks[0].clap_state=state;
            if(!decode_song(encode_song(native),decoded)||decoded!=native||same_song_layout(s,native))return 125;
            SongPlayer restored(native,48000,{id});restored.start(0,false);
            if(render(restored,12000,317)!=quieter)return 126;
            auto badState=native;badState.tracks[0].clap_state=std::string("bad");
            try{SongPlayer denied(badState,48000,{id});return 127;}catch(const std::exception&){}
            badState=native;badState.tracks[0].clap_state=std::string(clap_state_limit+1,'x');
            if(valid_song(badState)||!encode_song(badState).empty())return 128;
            badState=native;badState.tracks[0].clap_params={{17,.5}};
            if(valid_song(badState))return 129;
            std::puts("CLAP_NATIVE_STATE_PASS=1");
            std::puts("CLAP_PATCH_PASS=1");
        }
        std::puts("CLAP_SONG_PASS=1");return 0;
    }
#endif
    {
    const std::vector<ShapePoint> square{{.25,.25},{.75,.25},{.75,.75},{.25,.75}};
    auto row=shape_song_row(square,{60,ShapeScale::Major,100,75,false});
    if(!row)return 90;
    for(unsigned i=0;i<song_steps;++i){
        const int expected=i==0?60:i==4?64:i==8?67:i==12?71:-1;
        if((*row)[i].note!=expected|| (expected>=0&&((*row)[i].length!=12||(*row)[i].velocity!=100)))return 91;
    }
    auto reverse=shape_song_row(square,{60,ShapeScale::Major,100,75,true});
    if(!reverse||(*reverse)[4].note!=57||(*reverse)[8].note!=53||(*reverse)[12].note!=50)return 92;
    auto moved=square;for(auto& p:moved)p.y-=.2;
    auto higher=shape_song_row(moved,{60,ShapeScale::Major,100,75,false});
    if(!higher||(*higher)[0].note<=(*row)[0].note)return 93;
    auto thin=shape_song_row({{.1,.4},{.9,.4},{.9,.5},{.1,.5}},{60,ShapeScale::Minor,81,100,false});
    if(!thin||(*thin)[0].note<0||(*thin)[7].note<0||(*thin)[8].note<0||(*thin)[15].note<0)return 94;
    for(auto bad:std::vector<std::vector<ShapePoint>>{{},{ {0,0},{0,0},{1,1} },{{0,0},{.5,.5},{1,1}},{{0,0},{1,0},{0,2}}})
        if(shape_song_row(bad,{}))return 95;
    if(shape_song_row(square,{127,ShapeScale::Major,100,0,false})||
       shape_song_row(square,{60,ShapeScale(99),100,75,false}))return 96;
    Song song;song.patterns[0][0]=*row;
    Song original=song;
    song.shapes[0][0]={square,{60,ShapeScale::Major,100,75,true},false,true};
    song.shapes[7][3].points={{.1,.2}};
    if(!same_song_layout(original,song)||original.patterns!=song.patterns)return 100;
    auto invalid=song;invalid.shapes[0][0].points[0].x=2;
    if(valid_song(invalid)||!encode_song(invalid).empty())return 101;
    invalid=song;invalid.shapes[0][0].settings.gate=0;
    if(valid_song(invalid))return 102;
    Song untouched=original;
    if(decode_song(R"({"schema":7})",untouched)||untouched!=original)return 103;

    for(unsigned t=1;t<song_tracks;++t)song.tracks[t].volume=0;
    Song decoded;if(!decode_song(encode_song(song),decoded)||decoded!=song)return 97;
    SongPlayer player(song,48000),partition(song,48000);player.start(0,true);partition.start(0,true);
    auto audio=render(player,96000,317);
    if(audio!=render(partition,96000,1024)||rms(audio,0,24000)<.002)return 98;
    if(encode_song_midi(song).empty())return 99;
    std::puts("COMPOSER_SHAPE geometry, scale, reverse, validation, persistence and real DSP pass");
    }
    {
    Song mix;mix.tracks[0]={17,0,100};for(unsigned t=1;t<song_tracks;++t)mix.tracks[t].volume=0;
    mix.patterns[0][0][0]={60,100,64};mix.patterns[0][1][0]={67,100,64};
    SongPlayer mixing(mix,48000);mixing.start(0,true);
    std::array<float,960> left{},right{};
    mixing.render(left.data(),right.data(),960);
    auto controls=song_mix(mix);controls[0].pan=-100;
    if(!mixing.set_mix(controls))return 80;
    mixing.render(left.data(),right.data(),960);
    if(mixing.peaks()[0][0]<.001||mixing.peaks()[0][1]<.001)return 81; // ramp includes earlier stereo
    mixing.render(left.data(),right.data(),960);
    if(mixing.peaks()[0][0]<.001||mixing.peaks()[0][1]!=0||!mixing.playing())return 82;
    controls[0].mute=true;mixing.set_mix(controls);mixing.render(left.data(),right.data(),960);mixing.render(left.data(),right.data(),960);
    if(mixing.peaks()[0][0]!=0||!mixing.playing())return 83;
    controls[0].mute=false;controls[0].pan=0;controls[1].solo=true;controls[1].volume=100;mixing.set_mix(controls);
    mixing.render(left.data(),right.data(),960);mixing.render(left.data(),right.data(),960);
    if(mixing.peaks()[0][0]!=0||mixing.peaks()[1][0]<.001||!mixing.playing())return 84;
    mix.tracks[0].pan=-100;mix.tracks[0].mute=true;mix.tracks[1].solo=true;
    Song mixed;if(!decode_song(encode_song(mix),mixed)||mixed!=mix)return 85;
    auto dry=mix;dry.tracks[0].pan=0;dry.tracks[0].mute=false;dry.tracks[1].solo=false;
    if(!same_song_layout(dry,mix))return 86;
    std::puts("COMPOSER_MIX live gain, pan, mute, solo, meters and persistence pass");
    }

    Song groove;groove.swing=100;groove.tracks[0]={1,0,100};for(unsigned t=1;t<song_tracks;++t)groove.tracks[t].volume=0;
    groove.patterns[0][0][1]={60,100,4,SongChord::Major};
    Song decoded;if(!decode_song(encode_song(groove),decoded)||decoded!=groove)return 70;
    if(song_tick(0,0,100)!=0||song_tick(1,0,100)!=180||song_tick(2,0,100)!=240||song_tick(1,4,100)!=240||song_tick(1,3,0)!=210)return 71;
    {
        SongTrack wave=groove.tracks[0];
        wave.engine=unsigned(ChipKind::GameBoy)+1;wave.preset=10;
        if(song_chord_capacity(wave)!=1)return 74;
        wave.preset=0;if(song_chord_capacity(wave)!=3)return 74;
        wave.engine=unsigned(ChipKind::SCC)+1;wave.preset=8;
        if(song_chord_capacity(wave)!=3)return 74;
    }
    auto pitches=song_pitches(groove.tracks[0],groove.patterns[0][0][1]);
    if(pitches!=std::array<int,3>{60,64,67})return 72;
    auto single=groove;single.patterns[0][0][1].chord=SongChord::Single;
    if(same_song_layout(groove,single))return 73;
    SongPlayer chord(groove,48000),partition(groove,48000),mono(single,48000);
    chord.start(0,false);partition.start(0,false);mono.start(0,false);
    auto chordAudio=render(chord,24000,317),monoAudio=render(mono,24000,317);
    auto partitionAudio=render(partition,24000,1);
    std::printf("CHORD partition=%d different=%d idle=%g active=%g\n",chordAudio==partitionAudio,chordAudio!=monoAudio,rms(chordAudio,0,9000),rms(chordAudio,9200,11900));
    if(chordAudio!=partitionAudio||chordAudio==monoAudio||rms(chordAudio,0,9000)>.00001||rms(chordAudio,9200,11900)<.002)return 74;
    // Compare the actual native polyphonic synth with three simultaneous note-ons.
    ChipInstrument native(ChipKind::YM2612,48000,.22f,0,ChipSettings{},false);
    std::vector<float> lChord(9000),rChord(9000);native.panic();for(unsigned p=0;p<9000;p+=300)native.render(lChord.data()+p,rChord.data()+p,300);
    for(int pitch:pitches)native.midi({0x90,unsigned(pitch),100});
    for(unsigned p=0;p<3000;p+=300)native.render(lChord.data()+p,rChord.data()+p,300);
    if(!std::equal(lChord.begin(),lChord.begin()+3000,chordAudio.begin()+9000))return 75;
    auto midiChord=encode_song_midi(groove);
    if(midiChord.find(std::string("\x81\x34\x90\x3c\x64",5))==std::string::npos||
       midiChord.find(std::string("\x00\x90\x40\x64\x00\x90\x43\x64",8))==std::string::npos)return 76;
    std::puts("COMPOSER_CHORD swing boundaries, native simultaneous notes, MIDI and persistence pass");

    // Sustained note extends across empty steps, but not a later onset.
    Song longNote;longNote.tracks[0]={17,0,100};longNote.patterns[0][0][0]={60,100,12};
    Song roundTrip;if(!decode_song(encode_song(longNote),roundTrip)||roundTrip!=longNote)return 60;
    SongPlayer extended(longNote,48000),reference(longNote,48000);
    extended.start(0,false);reference.start(0,false);
    auto sound=render(extended,30000,317);
    if(sound!=render(reference,30000,1)||rms(sound,9000,15000)<.005||rms(sound,23000,28000)>.001)return 61;
    longNote.patterns[0][0][2]={67,100};
    if(song_gate_units(longNote.patterns[0][0],0)!=8)return 62;
    longNote.patterns[0][0][15]={60,100,64};
    if(song_gate_units(longNote.patterns[0][0],15)!=4)return 63;
    longNote.patterns[0][0][0].length=0;if(valid_song(longNote))return 64;
    std::puts("COMPOSER_LENGTH sustained audio, next onset/bar clipping and persistence pass");

    // Evenly distribute all possible hit counts, including empty/full rows.
    for(unsigned hits=0;hits<=song_steps;++hits){
        auto row=euclidean_song_row(hits,0,60,100);
        std::vector<unsigned> active;
        for(unsigned i=0;i<song_steps;++i)if(row[i].note>=0){
            if(row[i]!=SongStep{60,100})return 20;
            active.push_back(i);
        }
        if(active.size()!=hits)return 21;
        for(unsigned j=0;j<hits;++j){
            unsigned gap=(active[(j+1)%hits]+song_steps-active[j])%song_steps;
            if(hits==1)gap=song_steps;
            if(gap<song_steps/hits||gap>(song_steps+hits-1)/hits)return 22;
        }
        for(unsigned rotation=0;rotation<song_steps;++rotation){
            auto shifted=euclidean_song_row(hits,rotation,60,100);
            for(unsigned i=0;i<song_steps;++i)
                if(shifted[(i+rotation)%song_steps]!=row[i])return 23;
        }
    }
    auto five=euclidean_song_row(5,0,64,91);
    for(unsigned i=0;i<song_steps;++i)
        if((five[i].note>=0)!=(i==0||i==4||i==7||i==10||i==13))return 24;
    std::puts("COMPOSER_EUCLIDEAN all hit counts, cyclic gaps, rotation pass");
    auto file=std::filesystem::temp_directory_path()/("hyperdsp-composer-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+".wav");
    struct Cleanup{std::filesystem::path path;~Cleanup(){std::error_code ec;std::filesystem::remove(path,ec);}} cleanup{file};
    // A 250 ms, stereo 24 kHz PCM16 one-shot. Deliberately distinct channels.
    {std::ofstream f(file,std::ios::binary);auto put=[&](uint32_t n,unsigned count){for(unsigned i=0;i<count;++i)f.put(char(n>>(8*i)));};
     f.write("RIFF",4);put(36+6000*4,4);f.write("WAVEfmt ",8);put(16,4);put(1,2);put(2,2);put(24000,4);put(96000,4);put(4,2);put(16,2);
     f.write("data",4);put(6000*4,4);for(unsigned i=0;i<6000;++i){int16_t a=int16_t(std::sin(6.283185307179586*440*i/24000)*16384);put(uint16_t(a),2);put(uint16_t(a/2),2);}}
    {
        SampleSettings config;config.pitched=true;config.start=250;config.end=750;
        config.tune=12;config.reverse=true;
        SampleInstrument shaped(platform::utf8_path(file),48000,1.f,config);
        shaped.midi({0x90,60,127});std::vector<float> l(6000),r(6000);
        shaped.render(l.data(),r.data(),6000);
        if(rms(l,100,2900)<.2||rms(l,3001,6000)!=0)return 87;
        auto audio=load_sample_audio(platform::utf8_path(file),48000);
        for(unsigned i=0;i<3000;++i)if(l[i]!=audio[0][8999-i*2]||r[i]!=audio[1][8999-i*2])return 93;
        SampleInstrument split(platform::utf8_path(file),48000,1.f,config);
        split.midi({0x90,60,127});std::vector<float> sl(6000),sr(6000);
        for(unsigned i=0;i<6000;){auto n=std::min(317u,6000-i);split.render(sl.data()+i,sr.data()+i,n);i+=n;}
        if(l!=sl||r!=sr)return 94;

        // Octave transposition halves the trimmed duration.
        SampleSettings gated;gated.pitched=true;gated.loop=true;gated.gated=true;
        gated.attack=10;gated.decay=10;gated.sustain=50;gated.release=20;
        SampleInstrument sustain(platform::utf8_path(file),48000,1.f,gated);
        sustain.midi({0x90,72,127});sustain.render(l.data(),r.data(),6000);
        if(rms(l,0,100)>.09||rms(l,2000,5000)<.1)return 88;
        sustain.render(l.data(),r.data(),6000);
        if(rms(l,2000,5000)<.1)return 89;
        sustain.midi({0x80,72,0});sustain.render(l.data(),r.data(),6000);
        if(rms(l,0,400)<.025||rms(l,1000,6000)!=0)return 90;
        Song settings;settings.tracks[0]={sample_engine_id,0,100,platform::utf8_path(file)};
        settings.tracks[0].sample=config;
        Song decodedSample;if(!decode_song(encode_song(settings),decodedSample)||decodedSample!=settings)return 91;
        auto bytes=encode_song(settings);
        auto* v5=json_loads(bytes.c_str(),0,nullptr);json_object_set_new(v5,"schema",json_integer(5));
        auto* tracks=json_object_get(v5,"tracks");
        for(unsigned t=0;t<song_tracks;++t)json_array_remove(json_array_get(tracks,t),7);
        char* old=json_dumps(v5,JSON_COMPACT);json_decref(v5);
        auto legacy=settings;legacy.tracks[0].sample={};
        bool ok=old&&decode_song(old,decodedSample)&&decodedSample==legacy;std::free(old);if(!ok)return 95;
        settings.tracks[0].sample.start=750;if(valid_song(settings))return 92;
        std::puts("COMPOSER_SAMPLER trim/pitch/reverse/loop/ADSR and persistence pass");
    }
    {
        SampleSettings warp;warp.start=250;warp.end=750;warp.duration=150;
        Song project;project.tracks[0]={sample_engine_id,0,100,platform::utf8_path(file)};
        project.tracks[0].sample=warp;Song restored;
        if(!decode_song(encode_song(project),restored)||restored!=project)return 160;
        SampleInstrument warped(platform::utf8_path(file),48000,1.f,warp);
        warped.midi({0x90,60,127});
        std::vector<float> l(12000),r(12000);warped.render(l.data(),r.data(),12000);
        int crossings=0;for(unsigned i=1;i<9000;++i)if(l[i-1]<0&&l[i]>=0)++crossings;
        if(crossings<78||crossings>87||rms(l,7000,8500)<.08||rms(l,9000,12000)!=0)return 161;
        SampleInstrument split(platform::utf8_path(file),48000,1.f,warp);
        split.midi({0x90,60,127});std::vector<float> a(12000),b(12000);
        for(unsigned i=0;i<12000;){auto n=std::min(317u,12000-i);split.render(a.data()+i,b.data()+i,n);i+=n;}
        if(a!=l||b!=r)return 162;
        project.bars=1;project.patterns[0][0][0]={60,127};
        for(unsigned t=1;t<song_tracks;++t)project.tracks[t].volume=0;
        SongPlayer player(project,48000),other(project,48000);
        player.start(0,false);other.start(0,false);
        auto sequenced=render(player,12000,317);
        if(sequenced!=render(other,12000,1)||rms(sequenced,7000,8500)<.01||rms(sequenced,9000,12000)!=0)return 164;
        std::string wav;
        if(!render_song_wav(project,48000,[&](std::string_view v){wav+=v;return true;},[](uint64_t,uint64_t){return true;})||wav.size()<44+12000*4)return 165;
        for(unsigned i=0;i<12000;++i){
            auto value=uint16_t(uint8_t(wav[44+4*i]))|uint16_t(uint8_t(wav[45+4*i]))<<8;
            if(int16_t(value)!=int16_t(std::lround(sequenced[i]*32767.f)))return 166;
        }
        project.tracks[0].sample.duration=201;if(valid_song(project))return 163;
        std::puts("COMPOSER_WARP_SEQUENCE_EXPORT live pattern and offline WAV parity pass");
        std::printf("COMPOSER_WARP 9000 frames, %d cycles, exact partition and persistence pass\n",crossings);
    }
    Song sample;sample.tracks[0]={sample_engine_id,0,100,platform::utf8_path(file)};sample.patterns[0][0][0]={60,127};sample.patterns[0][0][4]={60,127};
    Song copy;
    if(!decode_song(encode_song(sample),copy)||copy!=sample)return 10;
    // Stereo playback uses the native rate-converted sample amplitudes,
    // without the convolution loader's coefficient-density compensation.
    SampleInstrument direct(platform::utf8_path(file),48000,1.f);
    direct.midi({0x90,60,127});
    std::vector<float> l(12000),r(12000);direct.render(l.data(),r.data(),12000);
    auto left=rms(l,1000,11000),right=rms(r,1000,11000);
    if(std::abs(left-.35355)>.005||std::abs(right-.17678)>.005)return 14;
    SongPlayer sampler(sample,48000),sampler2(sample,48000);
    sampler.start(0,false);sampler2.start(0,false);
    auto shot=render(sampler,48000,317),same=render(sampler2,48000,1);
    // Original sample duration is longer than a step, and must survive note-off.
    if(shot!=same||rms(shot,7000,10000)<.03||rms(shot,15000,20000)>.00001||rms(shot,26000,30000)<.03)return 11;
    sampler.stop();if(rms(render(sampler,480,317),0,480)!=0)return 12;
    sample.tracks[0].sample_path=platform::utf8_path(file)+".missing";
    try{SongPlayer missing(sample,48000);return 13;}catch(const std::exception&){}
    std::printf("COMPOSER_SAMPLE rate conversion, one-shot tail, retrigger, exact partitions and missing file pass\n");

    Song song; song.bpm=123;song.bars=2;song.order[0]=0;song.order[1]=1;
    song.tracks[0]={1,0,80};song.tracks[1]={17,0,60};
    song.patterns[0][0][0]={60,100,12};song.patterns[1][1][0]={69,100};
    // SMF format 1, 480 PPQN, conductor and four separate tracks.
    auto midi=encode_song_midi(song);
    if(midi.size()<14||midi.substr(0,14)!=std::string("MThd\0\0\0\6\0\1\0\5\1\xe0",14))return 40;
    auto bad=song;bad.bpm=0;if(!encode_song_midi(bad).empty())return 41;
    // Parse every chunk and delta independently, with strict end and note checks.
    size_t cursor=14;
    auto byte=[&](){return static_cast<unsigned char>(midi.at(cursor++));};
    for(unsigned t=0;t<5;++t){
        if(midi.substr(cursor,4)!="MTrk")return 42;cursor+=4;
        unsigned size=0;for(int i=0;i<4;++i)size=(size<<8)|byte();
        size_t end=cursor+size;unsigned tick=0,notes=0,offs=0;bool tempo=false,ended=false;
        while(cursor<end){
            unsigned delta=0;int count=0;unsigned v;
            do{v=byte();delta=(delta<<7)|(v&127);if(++count>4)return 43;}while(v&128);
            tick+=delta;auto type=byte();
            if(type==255){auto meta=byte(),length=byte();
                if(meta==81){if(t!=0||tick||length!=3)return 44;unsigned us=0;for(int i=0;i<3;++i)us=(us<<8)|byte();if(us!=487805)return 45;tempo=true;}
                else if(meta==47){if(length||tick!=3840||cursor!=end)return 46;ended=true;}
                else cursor+=length;
            }else if((type&240)==144||(type&240)==128){
                if(t==0||(type&15)!=t-1)return 47;
                unsigned note=byte(),vel=byte();bool on=(type&240)==144;
                if(t>2||note!=(t==1?60u:69u)||tick!=(t==1?0u:1920u)+(on?0:t==1?360:90)||vel!=(on?100u:0u))return 48;
                if(on)++notes;else ++offs;
            }else if((type&240)==176){byte();byte();}
            else return 49;
        }
        if(cursor!=end||!ended||(t==0&&!tempo)||notes!=(t==1||t==2?1u:0u)||offs!=notes)return 50;
    }
    if(cursor!=midi.size())return 51;
    std::puts("COMPOSER_MIDI format/tempo/tracks/absolute ticks/gate pass");
    // Compare the exported PCM against a separately rendered player.
    for(unsigned rate:{44100u,48000u,96000u,192000u}){
        std::string wav;
        auto frames=song_render_frames(song,rate);
        auto write=[&](std::string_view bytes){wav.append(bytes);return true;};
        if(!render_song_wav(song,rate,write,[](uint64_t,uint64_t){return true;}))return 52;
        if(wav.size()!=44+frames*4||wav.substr(0,4)!="RIFF"||wav.substr(8,8)!="WAVEfmt "||wav.substr(36,4)!="data")return 53;
        auto le=[&](size_t p,unsigned n){uint32_t v=0;for(unsigned i=0;i<n;++i)v|=uint32_t(uint8_t(wav[p+i]))<<(8*i);return v;};
        if(le(4,4)!=wav.size()-8||le(22,2)!=2||le(24,4)!=rate||le(34,2)!=16||le(40,4)!=frames*4)return 54;
        SongPlayer reference(song,rate);reference.start(-1,false);
        std::array<float,317> l{},r{};
        for(uint64_t p=0;p<frames;){
            unsigned n=unsigned(std::min<uint64_t>(317,frames-p));reference.render(l.data(),r.data(),n);
            for(unsigned i=0;i<n;++i)for(unsigned c=0;c<2;++c){
                auto expected=std::lround(std::clamp(c?r[i]:l[i],-1.f,1.f)*32767.f);
                if(int16_t(le(44+(p+i)*4+c*2,2))!=expected)return 55;
            }
            p+=n;
        }
        unsigned writes=0;
        if(render_song_wav(song,rate,[&](std::string_view){++writes;return true;},[](uint64_t done,uint64_t){return done==0;})||writes>2)return 56;
    }
    std::puts("COMPOSER_WAV PCM header, exact length, stereo render parity and cancellation pass");
    Song parsed;auto bytes=encode_song(song);
    if(!decode_song(bytes,parsed)||parsed!=song||decode_song("{}",parsed)||parsed!=song)return 1;
    // Existing saved schema-1 arrangements remain readable.
    auto* legacy=json_loads(bytes.c_str(),0,nullptr);json_object_set_new(legacy,"schema",json_integer(1));
    auto* tracks=json_object_get(legacy,"tracks");
    for(unsigned i=0;i<song_tracks;++i){auto* track=json_array_get(tracks,i);for(int j=7;j>=3;--j)json_array_remove(track,j);}
    auto* patterns=json_object_get(legacy,"patterns");
    for(unsigned p=0;p<song_patterns;++p)for(unsigned t=0;t<song_tracks;++t)for(unsigned s=0;s<song_steps;++s)
        {auto* cell=json_array_get(json_array_get(json_array_get(patterns,p),t),s);json_array_remove(cell,3);json_array_remove(cell,2);}
    char* old=json_dumps(legacy,JSON_COMPACT);json_decref(legacy);
    auto legacyExpected=song;legacyExpected.patterns[0][0][0].length=3;
    bool migrated=old&&decode_song(old,parsed)&&parsed==legacyExpected;std::free(old);
    if(!migrated)return 15;
    auto* v2=json_loads(bytes.c_str(),0,nullptr);json_object_set_new(v2,"schema",json_integer(2));
    auto* cells=json_object_get(v2,"patterns");
    auto* oldTracks=json_object_get(v2,"tracks");for(unsigned i=0;i<song_tracks;++i)for(int j=7;j>=4;--j)json_array_remove(json_array_get(oldTracks,i),j);
    for(unsigned p=0;p<song_patterns;++p)for(unsigned t=0;t<song_tracks;++t)for(unsigned i=0;i<song_steps;++i)
        {auto* cell=json_array_get(json_array_get(json_array_get(cells,p),t),i);json_array_remove(cell,3);json_array_remove(cell,2);}
    char* old2=json_dumps(v2,JSON_COMPACT);json_decref(v2);
    bool v2ok=old2&&decode_song(old2,parsed)&&parsed==legacyExpected;std::free(old2);
    if(!v2ok)return 65;


    // Edits preserve the already-playing step, gate and instrument state.
    Song original;original.tracks[0]={1,0,80};
    original.patterns[0][0][0]={60,100};original.patterns[0][0][1]={62,100};
    auto changed=original;changed.patterns[0][0][0]={72,90};changed.patterns[0][0][1]={67,100};
    auto expected=changed;expected.patterns[0][0][0]=original.patterns[0][0][0];
    for(unsigned rate:{44100u,48000u,96000u}){
        SongPlayer live(original,rate),reference(expected,rate);
        live.start(0,true);reference.start(0,true);
        auto x=render(live,1000,317);
        auto obsolete=original.patterns;obsolete[0][0][1]={80,100};
        if(!live.replace_patterns(obsolete)||!live.replace_patterns(changed.patterns)||!live.patterns_pending())return 25;
        auto invalid=changed.patterns;invalid[0][0][1].note=128;
        if(live.replace_patterns(invalid))return 26;
        auto edge=unsigned(uint64_t(rate)*60/(4*120));
        auto mid=render(live,edge-1000,317);x.insert(x.end(),mid.begin(),mid.end());
        if(!live.patterns_pending())return 27;
        auto tail=render(live,edge,317);x.insert(x.end(),tail.begin(),tail.end());
        if(live.patterns_pending()||!live.playing()||x!=render(reference,edge*2,1))return 28;
        // Stop commits a queued pattern so the next play starts with the saved notes.
        if(!live.replace_patterns(SongPatterns{}))return 29;
        live.stop();if(live.patterns_pending())return 30;
        live.start(0,true);auto cleared=render(live,edge*2,317);
        // Chip reset can leave a tiny filter tail; require silence after settling.
        if(rms(cleared,edge,edge*2)>.00001){std::printf("COMPOSER_LIVE restart residual=%g\n",rms(cleared,edge,edge*2));return 31;}
    }
    std::puts("COMPOSER_LIVE exact step boundary, latest wins, invalid rejection and stop pass");
    for(unsigned rate:{44100u,48000u,96000u,192000u}){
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
