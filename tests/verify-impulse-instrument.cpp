#include "framework/dsp/impulse_instrument.hpp"
#include <array>
#include <cmath>
#include <iostream>
using namespace hyperdsp;
int main(){
 ImpulseInstrument inst(.5f);std::array<float,480> l{},r{};
 if(!inst.midi({0x90,60,127})||!inst.render(l.data(),r.data(),480)||l!=r||l[0]!=.5f)return 1;
 for(size_t i=1;i<480;++i)if(l[i]!=0)return 2;
 if(!inst.render(l.data(),r.data(),480)||l[0]!=0)return 3;
 inst.midi({0x90,60,64});inst.render(l.data(),r.data(),480);if(std::abs(l[0]-.5f*64/127)>1e-6)return 4;
 inst.midi({0x90,60,127});inst.panic();inst.render(l.data(),r.data(),480);if(l[0]!=0)return 5;
 inst.midi({0x90,60,0});inst.midi({0x80,60,127});inst.render(l.data(),r.data(),480);if(l[0]!=0)return 6;
 std::cout<<"IMPULSE_CORE_PASS\n";
}
