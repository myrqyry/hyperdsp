#pragma once
#include "framework/dsp/modulation_matrix.hpp"
#include <obs.h>
#include <obs-properties.h>
#include <cstdint>
#include <memory>
#include <string>
namespace hyperdsp {
struct ExternalSubscription;
struct SidechainTap;
void start_external_polling();
void stop_external_polling();
// Existing non-audio polling worker also reclaims completed graph leases.
struct DeferredGraphRelease {
    virtual ~DeferredGraphRelease()=default;
    virtual bool reclaim_if_ready() noexcept=0;
};
void watch_graph_release(const std::shared_ptr<DeferredGraphRelease>& job);
class ExternalInputs {
    friend struct ExternalInputsTestAccess;
    std::array<std::shared_ptr<ExternalSubscription>,modulation_slots> slots_;
    std::shared_ptr<ExternalSubscription> sidechain_;
public:
    void configure(unsigned slot,int source,const char* channel,const char* category);
    void configure_sidechain(const char* channel);
    bool has_sidechain()const noexcept{return bool(sidechain_);}
    unsigned read_sidechain(float* dst,unsigned frames,std::uint64_t timestamp)const noexcept;
    std::array<float,modulation_slots> snapshot()const;
};
// Properties-only discovery; keeps saved UUID even if absent.
void audio_source_choices(obs_property_t* p,const char* saved);
void sound_channel_choices(obs_property_t* p,const char* saved);
void sight_channel_choices(obs_property_t* p,const char* saved,int source);
}
