#pragma once
#include <array>
#include <cstdint>
#include <cstddef>
namespace hyperdsp {
struct MidiMessage {
    unsigned status=0,data1=0,data2=0;
    bool valid()const noexcept{
        return status>=0x80&&status<0xf0&&data1<128&&data2<128;
    }
};
// Backend ownership belongs to a single rendering worker; no host audio
// callback or MIDI producer may directly call an instrument.
class Instrument {
public:
    virtual ~Instrument()=default;
    virtual bool midi(MidiMessage)=0;
    virtual bool render(float* left,float* right,unsigned frames)=0;
    virtual void panic()=0;
    virtual bool healthy()const{return true;}
};
// Externally serialized, bounded FIFO. Overflow fails closed: discard
// pending notes and request a panic instead of losing a note-off silently.
class MidiQueue {
public:
    static constexpr unsigned capacity=512;
private:
    std::array<MidiMessage,capacity> events_{};
    unsigned read_=0,count_=0;
    bool panic_=false;
public:
    unsigned size()const noexcept{return count_;}
    void panic()noexcept{read_=count_=0;panic_=true;}
    bool take_panic()noexcept{bool p=panic_;panic_=false;return p;}
    bool push(MidiMessage event)noexcept{
        if(!event.valid())return false;
        if(count_==capacity){panic();return false;}
        events_[(read_+count_)%capacity]=event;++count_;return true;
    }
    bool pop(MidiMessage& event)noexcept{
        if(!count_)return false;
        event=events_[read_];read_=(read_+1)%capacity;--count_;return true;
    }
};
}
