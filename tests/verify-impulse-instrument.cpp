#include "framework/dsp/impulse_instrument.hpp"
#include "framework/obs/source_audio_pacing.hpp"
#include <array>
#include <cmath>
#include <iostream>
#include <vector>
using namespace hyperdsp;
int main(){
 ImpulseInstrument inst(.5f);std::array<float,480> l{},r{};
 if(!inst.midi({0x90,60,127})||!inst.render(l.data(),r.data(),480)||l!=r||l[0]!=.5f)return 1;
 for(size_t i=1;i<480;++i)if(l[i]!=0)return 2;
 if(!inst.render(l.data(),r.data(),480)||l[0]!=0)return 3;
 inst.midi({0x90,60,64});inst.render(l.data(),r.data(),480);if(std::abs(l[0]-.5f*64/127)>1e-6)return 4;
 inst.midi({0x90,60,127});inst.panic();inst.render(l.data(),r.data(),480);if(l[0]!=0)return 5;
 inst.midi({0x90,60,0});inst.midi({0x80,60,127});inst.render(l.data(),r.data(),480);if(l[0]!=0)return 6;
 std::vector<float> highL(source_audio_frames(192000)),highR(source_audio_frames(192000));
 if(highL.size()!=1920||!inst.render(highL.data(),highR.data(),unsigned(highL.size())))return 10;
 if(!valid_source_audio_rate(8000)||!valid_source_audio_rate(48000)||!valid_source_audio_rate(96000)||!valid_source_audio_rate(192000)||valid_source_audio_rate(0)||valid_source_audio_rate(7999)||valid_source_audio_rate(192001))return 7;
 if(source_audio_frames(8000)!=80||source_audio_frames(48000)!=480||source_audio_frames(96000)!=960||source_audio_frames(192000)!=1920||source_audio_frames(0)!=0)return 8;
 if(source_audio_interval(48000)!=std::chrono::milliseconds(10)||source_audio_interval(192000)!=std::chrono::milliseconds(10)||source_audio_interval(0)!=std::chrono::nanoseconds::zero())return 9;
 std::cout<<"IMPULSE_CORE_PASS\n";
}
