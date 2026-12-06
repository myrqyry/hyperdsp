#pragma once
#include "params.h"
#include <array>
#include <algorithm>
#include <cstdint>
namespace EmuSCEffectsProbe {
// Only the 12 effect controls read by the pinned kernels. This is a
// replacement parameter provider, not a simulated ROM or synthesizer.
class EffectSettings {
    std::array<uint8_t, 16> values_{};
    static unsigned index(PatchParam p) { return unsigned(p) - 0x130; }
public:
    EffectSettings() {
        set(PatchParam::ReverbCharacter,4);
        set(PatchParam::ReverbLevel,64);
        set(PatchParam::ReverbTime,64);
        set(PatchParam::ChorusLevel,64);
        set(PatchParam::ChorusFeedback,8);
        set(PatchParam::ChorusDelay,80);
        set(PatchParam::ChorusRate,3);
        set(PatchParam::ChorusDepth,19);
    }
    void set(PatchParam p,unsigned v) { values_.at(index(p))=uint8_t(std::min(v,127u)); }
    uint8_t get_param(PatchParam p) const { return values_.at(index(p)); }
};
}
