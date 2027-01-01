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
// A dedicated teardown worker (not the polling worker) reclaims
// completed graph leases, so slow plugin destructors cannot stall
// external modulation. Registrations survive a stop/start cycle.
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
    // Aligned sidechain read for a main block starting at timestamp.
    // available[] marks frames backed by sidechain data (silence and
    // mute included); unmarked frames have no data and the caller
    // falls back to the main detector. Returns marked frame count.
    unsigned read_sidechain(float* dst,bool* available,unsigned frames,std::uint64_t timestamp,std::uint32_t rate)const noexcept;
    std::array<float,modulation_slots> snapshot()const;
};
// Properties-only discovery; keeps saved UUID even if absent.
void audio_source_choices(obs_property_t* p,const char* saved);
void sound_channel_choices(obs_property_t* p,const char* saved);
void sight_channel_choices(obs_property_t* p,const char* saved,int source);
}
