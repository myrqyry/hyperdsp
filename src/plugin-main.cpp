#include "framework/obs/deferred_properties.hpp"
#include <obs-module.h>
#include <util/bmem.h>
#include "platform/runtime_library.hpp"
#include "interop/external_inputs.hpp"
#include "interop/timeline_tempo.hpp"
#include "ladspa-catalog.hpp"
#ifdef HYPERDSP_CLAP_MAIN_OWNER
#include "framework/dsp/clap_engine.hpp"
#endif
#ifdef HYPERDSP_WITH_BUILDER
#include "ui/effect_builder.hpp"
#include "ui/vocoder_pitch.hpp"
#include "ui/instrument_keyboard.hpp"
#include "ui/song_composer_dialog.hpp"
#include "ui/sound_pad_panel.hpp"
#include "ui/ui_future.hpp"
#include <chrono>
#include <future>
#endif

extern "C" struct obs_source_info retro_speech_source;
extern "C" struct obs_source_info midi_instrument_source;
extern "C" struct obs_source_info midi_keyboard_source;
extern "C" struct obs_source_info song_composer_source;
extern "C" struct obs_source_info sequencer_source;
extern "C" struct obs_source_info sound_pad_source;
extern "C" struct obs_source_info vocoder_filter;
extern "C" struct obs_source_info mic_filter;
extern "C" struct obs_source_info ladspa_filter;
extern "C" struct obs_source_info native_filter;
extern "C" struct obs_source_info dynamics_filter;
extern "C" struct obs_source_info multiband_filter;
extern "C" struct obs_source_info stereo_filter;
extern "C" struct obs_source_info surround_filter;
extern "C" struct obs_source_info transient_filter;
extern "C" struct obs_source_info dynamic_eq_filter;
extern "C" struct obs_source_info color_filter;
extern "C" struct obs_source_info pedal_filter;
extern "C" struct obs_source_info amp_filter;
extern "C" struct obs_source_info neural_filter;
extern "C" struct obs_source_info time_filter;
extern "C" struct obs_source_info space_filter;
extern "C" struct obs_source_info convolution_filter;
extern "C" struct obs_source_info retro_space_filter;
extern "C" struct obs_source_info csound_filter;
extern "C" struct obs_source_info faust_filter;
extern "C" struct obs_source_info spectral_filter;
extern "C" struct obs_source_info formant_filter;
extern "C" struct obs_source_info graph_filter;
#ifdef HYPERDSP_WITH_OPUS_LAB
extern "C" struct obs_source_info opus_lab_filter;
#endif
#ifdef HYPERDSP_WITH_CLOCK_SYNC
extern "C" struct obs_source_info clock_sync_filter;
#endif
OBS_DECLARE_MODULE()

bool obs_module_load(void)
{
    if(char* path=obs_module_config_path("runtimes")){
        hyperdsp::platform::set_runtime_root(hyperdsp::platform::native_path(path));bfree(path);
    }
#ifdef HYPERDSP_CLAP_MAIN_OWNER
    hyperdsp::clap_live::Service::instance().bind_main_thread();
#endif
    hyperdsp::start_properties_refresh();
    hyperdsp::start_external_polling();
    hyperdsp::start_timeline_tempo();
#ifdef HYPERDSP_WITH_BUILDER
    hyperdsp::ui::start_ui_futures();
#endif
    obs_register_source(&retro_speech_source);
    obs_register_source(&midi_instrument_source);
    obs_register_source(&midi_keyboard_source);
    obs_register_source(&song_composer_source);
    obs_register_source(&sequencer_source);
    obs_register_source(&sound_pad_source);
    obs_register_source(&vocoder_filter);
    obs_register_source(&mic_filter);
    obs_register_source(&ladspa_filter);
    obs_register_source(&native_filter);
    obs_register_source(&dynamics_filter);
    obs_register_source(&multiband_filter);
    obs_register_source(&stereo_filter);
    obs_register_source(&surround_filter);
    obs_register_source(&transient_filter);
    obs_register_source(&dynamic_eq_filter);
    obs_register_source(&color_filter);
    obs_register_source(&pedal_filter);
    obs_register_source(&amp_filter);
    obs_register_source(&neural_filter);
    obs_register_source(&time_filter);
    obs_register_source(&space_filter);
    obs_register_source(&convolution_filter);
    obs_register_source(&retro_space_filter);
    obs_register_source(&csound_filter);
    obs_register_source(&faust_filter);
    obs_register_source(&spectral_filter);
    obs_register_source(&formant_filter);
    obs_register_source(&graph_filter);
#ifdef HYPERDSP_WITH_OPUS_LAB
    obs_register_source(&opus_lab_filter);
#endif
#ifdef HYPERDSP_WITH_CLOCK_SYNC
    obs_register_source(&clock_sync_filter);
#endif
#ifdef HYPERDSP_WITH_BUILDER
    hyperdsp::register_effect_builder();
    hyperdsp::register_song_properties();
#endif
    return true;
}

void obs_module_unload(void){
#ifdef HYPERDSP_WITH_BUILDER
    hyperdsp::ui::stop_ui_futures();
    hyperdsp::unregister_sound_pads();
    hyperdsp::close_song_composers();
    hyperdsp::close_instrument_keyboards();
    hyperdsp::close_vocoder_pitch();
    hyperdsp::unregister_effect_builder();
    try{
        auto drain=std::async(std::launch::async,[]{hyperdsp::ui::drain_ui_futures();});
        while(drain.wait_for(std::chrono::milliseconds(10))!=std::future_status::ready){
#ifdef HYPERDSP_CLAP_MAIN_OWNER
            hyperdsp::clap_live::Service::instance().pump();
#endif
        }
        drain.get();
    }catch(const std::exception& e){blog(LOG_WARNING,"[HyperDSP] UI job drain failed: %s",e.what());}
#endif
hyperdsp::stop_properties_refresh();hyperdsp::stop_timeline_tempo();hyperdsp::CatalogScan::stop();hyperdsp::stop_external_polling();}
