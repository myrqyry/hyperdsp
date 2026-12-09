#pragma once
#include "instrument.hpp"
#include <algorithm>
#include <cmath>
namespace hyperdsp {
// MIDI excitation, not a chromatic oscillator. Feed the normal OBS source
// filter chain into a resonator. Note-ons within one render interval sum.
inline constexpr unsigned impulse_engine_id=1003;
class ImpulseInstrument final:public Instrument{
 float gain_,pending_=0;
public:
 explicit ImpulseInstrument(float gain):gain_(std::isfinite(gain)?std::clamp(gain,0.f,1.f):0.f){}
 bool midi(MidiMessage m)override{
  if(!m.valid())return false;
  if((m.status&0xf0)==0x90&&m.data2)pending_=std::min(1.f,pending_+gain_*m.data2/127.f);
  if((m.status&0xf0)==0xb0&&(m.data1==120||m.data1==123))panic();
  return true;
 }
 bool render(float* l,float* r,unsigned n)override{
  if(!l||!r||!n)return false;
  std::fill_n(l,n,0.f);std::fill_n(r,n,0.f);l[0]=r[0]=pending_;pending_=0;return true;
 }
 void panic()override{pending_=0;}
};
}
