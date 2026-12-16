#include "framework/dsp/song_midi_import.hpp"
#include "framework/dsp/song_midi_export.hpp"
#include <fstream>
#include <iostream>
using namespace hyperdsp;
static void require(bool b){if(!b)throw std::runtime_error("assertion failed");}
int main(int argc,char**argv)try{
 Song original;original.bars=1;original.patterns[0][0][0]={60,100,4,SongChord::Major};
 auto notes=decode_midi_notes(encode_song_midi(original));
 require(notes.size()==3);
 auto imported=plan_midi_import(original,notes,120);
 require(imported.notes==3&&imported.song.bars==1&&imported.song.tracks==original.tracks);
 require(imported.song.patterns[0][0][0].note==60&&imported.song.patterns[0][1][0].note==64&&imported.song.patterns[0][2][0].note==67);
 require(imported.max_error_ms==0);
 auto split=plan_midi_import(original,{{1.875,2.25,60,90}},120);
 require(split.splits==1&&split.song.bars==2&&split.song.patterns[0][0][15].length==4&&split.song.patterns[1][0][0].length==8);
 auto gap=plan_midi_import(original,{{0.0,0.1,60,80},{4.0,4.1,67,80}},120);
 require(gap.song.bars==3&&gap.song.order[0]==0&&gap.song.order[1]==1&&gap.song.order[2]==2);
 require(gap.song.patterns[0][0][0].note==60&&gap.song.patterns[1][0][0].note==-1&&gap.song.patterns[2][0][0].note==67);
 auto reject=[&](auto fn){try{fn();}catch(const std::exception&){return;}throw std::runtime_error("unexpected admission");};
 reject([&]{decode_midi_notes("MThd");});
 reject([&]{decode_midi_notes(encode_song_midi(original).substr(0,30));});
 reject([&]{plan_midi_import(original,{{0,1,60,80},{0,1,61,80},{0,1,62,80},{0,1,63,80},{0,1,64,80}},120);});
 reject([&]{plan_midi_import(original,{{0,17,60,80}},120);});
 require(original.patterns[0][0][0].chord==SongChord::Major);
 // Format 0: 480 ticks at 500000 us/qn then 480 at 1000000.
 // A running-status note-on with velocity zero terminates the note.
 std::string track("\x00\x90\x3c\x64\x83\x60\xff\x51\x03\x0f\x42\x40\x00\x90\x40\x64\x83\x60\x40\x00\x00\x80\x3c\x00\x00\xff\x2f\x00",28);
 std::string midi("MThd\x00\x00\x00\x06\x00\x00\x00\x01\x01\xe0MTrk",18);
 midi.append("\x00\x00\x00\x1c",4);midi+=track;
 auto tempo=decode_midi_notes(midi);
 require(tempo.size()==2&&tempo[0].start==0&&tempo[0].end==1.5&&tempo[1].start==.5&&tempo[1].end==1.5);
 auto collision=original;collision.tracks[0].engine=sample_engine_id;collision.tracks[0].sample_path="/tmp/test.wav";collision.tracks[0].sample.pitched=false;
 reject([&]{plan_midi_import(collision,{{0,1,60,80},{0,1,61,80},{0,1,62,80},{0,1,63,80}},120);});

 if(argc==2){std::ifstream f(argv[1],std::ios::binary);std::string data((std::istreambuf_iterator<char>(f)),{});auto real=decode_midi_notes(data);require(real.size()==4);auto p=plan_midi_import(original,real,120);require(p.notes==4&&valid_song(p.song));std::cout<<"REAL_BASIC_PITCH_IMPORT notes="<<p.notes<<" bars="<<p.song.bars<<" splits="<<p.splits<<" max_error_ms="<<p.max_error_ms<<"\n";}
 std::cout<<"MIDI_IMPORT_PASS\n";
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
