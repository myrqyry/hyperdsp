#pragma once
#include "ladspa-catalog.hpp"
#include "lv2-catalog.hpp"
#include <span>
#include <set>
namespace hyperdsp {
struct NativeMode {int value;const char* name;const char* category;const char* description;};
struct NativeFamily {const char* source;const char* name;const char* mode_key;std::span<const NativeMode> modes;};
inline constexpr NativeMode mic_modes[]={
    {0,"None (bypass)","Utility","Unprocessed audio"},
    {1,"Dynamic: low cut and presence","Microphone","Procedural dynamic microphone coloration"},
    {2,"Condenser: extended high end","Microphone","Procedural condenser coloration"},
    {3,"Ribbon: warm top end","Microphone","Procedural ribbon coloration"},
    {4,"Telephone: narrow band","Microphone","Narrow-band telephone coloration"},
    {5,"Vintage radio: band-limited","Microphone","Band-limited radio coloration"},
    {6,"Tape: saturation and roll-off","Microphone","Tape-inspired coloration"}};
inline constexpr NativeMode filter_modes[]={
    {0,"Bypass","Utility","Unprocessed audio"},
    {1,"Low-pass","EQ / Filter","Attenuate high frequencies"},
    {2,"High-pass","EQ / Filter","Attenuate low frequencies"},
    {3,"Band-pass","EQ / Filter","Isolate a frequency band"},
    {4,"Notch","EQ / Filter","Reject a narrow frequency band"},
    {5,"Peaking EQ","EQ / Filter","Boost or cut around a center frequency"},
    {6,"Low shelf","EQ / Filter","Shape low-frequency gain"},
    {7,"High shelf","EQ / Filter","Shape high-frequency gain"},
    {8,"Comb (feedforward notch)","EQ / Filter","Periodic cancellation notches"},
    {9,"All-pass","EQ / Filter","Phase shaping"}};
inline constexpr NativeMode dynamics_modes[]={
    {0,"Bypass","Utility","Unprocessed audio"},
    {1,"Compressor","Dynamics","Reduce dynamic range"},
    {2,"Downward expander","Dynamics","Attenuate quieter signals"},
    {3,"Noise gate","Dynamics","Gate with hold and hysteresis"},
    {4,"Sample-peak limiter","Dynamics","Immediate wet-branch sample attenuation; not true peak"}};
inline constexpr NativeMode dynamic_eq_modes[]={{0,"Bypass","Utility","Unprocessed audio"},{1,"Dynamic EQ / de-esser","Dynamics","Frequency-selective gain controlled by band level"}};
inline constexpr NativeMode transient_modes[]={{0,"Bypass","Utility","Unprocessed audio"},{1,"Transient shaper","Dynamics","Independent onset and decay contour gain"},{2,"Three-band transient shaper","Dynamics","Independent low, mid and high onset and decay shaping"}};
inline constexpr NativeMode stereo_modes[]={{0,"Bypass","Utility","Unprocessed audio"},{1,"Stereo imaging","Stereo","Mid/side gain, width and balance"}};
inline constexpr NativeMode multiband_modes[]={{0,"Bypass","Utility","Unprocessed audio"},{1,"Three-band compressor","Dynamics","Phase-matched crossover with independent band compression"}};
inline constexpr NativeMode color_modes[]={
    {0,"Bypass","Utility","Unprocessed audio"},
    {1,"Tanh saturation","Distortion","Gradual nonlinear saturation"},
    {2,"Cubic soft clipping","Distortion","Rounded clipping"},
    {3,"Hard clipping","Distortion","Bounded hard clipping"},
    {4,"Wavefolding","Distortion","Fold waveform peaks"},
    {5,"Bitcrusher / sample hold","Distortion","Quantization and sample repetition"},
    {6,"Damped wavefolding","Distortion","Reflect peaks with decreasing fold slope"}};
inline constexpr NativeMode time_modes[]={
    {0,"Bypass","Utility","Unprocessed audio"},
    {1,"Echo / delay","Delay / Reverb","Fractional delay with feedback"},
    {2,"Ping-pong delay","Delay / Reverb","Cross-channel feedback repeats"},
    {3,"Chorus (two taps)","Modulation","Two modulated delay taps"},
    {4,"Flanger","Modulation","Short moving delay with feedback"},
    {5,"Vibrato","Modulation","Moving delay for pitch modulation"},
    {6,"Retro pitch shifter","Modulation","Dual moving delay heads, adjustable 10–120 ms window"},
    {7,"Beat repeat / stutter","Delay / Reverb","Triggered sample capture and rhythmic repetition"}};
inline constexpr NativeMode space_modes[]={
    {0,"Bypass","Utility","Unprocessed audio"},
    {1,"Phaser","Modulation","Swept all-pass cascade"},
    {2,"Algorithmic reverb","Delay / Reverb","Damped feedback delay network"}};
inline constexpr NativeMode spectral_modes[]={
    {0,"Bypass","Utility","Unprocessed audio"},
    {1,"Spectral gate","Spectral","Attenuate quiet frequency bins"},
    {2,"Spectral freeze","Spectral","Sustain captured spectral magnitudes and phase advance"},
    {3,"Spectral smear","Spectral","Temporal magnitude memory"},
    {4,"Pitch shift","Pitch","Multiply spectral partial frequencies"},
    {5,"Frequency shift","Pitch","Add a fixed frequency offset"}};
inline constexpr NativeMode formant_modes[]={
    {0,"Bypass","Utility","Unprocessed audio"},
    {1,"Vowel morph","Resonators","Interpolate illustrative vowel resonances"},
    {2,"Custom resonator bank","Resonators","Three independently tunable bands"}};
inline constexpr NativeMode pedal_modes[]={
    {0,"Bypass","Utility","Unprocessed audio"},
    {1,"Classic overdrive","Guitar / Pedals","Soft clipping and tonal shaping"},
    {2,"Vintage hard distortion","Guitar / Pedals","Hard clipping and tone controls"},
    {3,"Vintage fuzz","Guitar / Pedals","Asymmetric nonlinear fuzz"},
    {4,"Chainsaw metal","Guitar / Pedals","Two-stage high-gain clipping and EQ"},
    {5,"Sustainer","Guitar / Pedals","Compression and sustain"},
    {6,"Pedal phaser","Guitar / Pedals","Swept phase effect"},
    {7,"Manual wah","Guitar / Pedals","Expression-controlled resonant bandpass"},
    {8,"Performance wah","Guitar / Pedals","Audio-driven expression and rhythmic response"}};
inline constexpr NativeMode amp_modes[]={
    {0,"Bypass","Utility","Unprocessed audio"},
    {1,"American clean","Guitar / Amplifiers","6L6 power stage, American-style tone stack"},
    {2,"British crunch","Guitar / Amplifiers","Two triodes and EL34 power stage"},
    {3,"Modern high gain","Guitar / Amplifiers","Three triodes and KT88 power stage"},
    {4,"British chime","Guitar / Amplifiers","EL84 power stage and chime tone stack"},
    {5,"American tone stack","Guitar / Amplifiers","Fender-inspired EQ network"},
    {6,"British tone stack","Guitar / Amplifiers","Marshall-inspired EQ network"},
    {7,"Modern tone stack","Guitar / Amplifiers","Mesa-inspired EQ network"},
    {8,"Chime tone stack","Guitar / Amplifiers","Vox-inspired EQ network"},
    {9,"Triode preamp","Guitar / Amplifiers","Independent tube preamp"},
    {10,"EL34 power amp","Guitar / Amplifiers","Push-pull EL34 coloration"},
    {11,"6L6 power amp","Guitar / Amplifiers","Push-pull 6L6 coloration"},
    {12,"KT88 power amp","Guitar / Amplifiers","Push-pull KT88 coloration"},
    {13,"EL84 power amp","Guitar / Amplifiers","Push-pull EL84 coloration"}};
inline constexpr NativeMode neural_modes[]={
    {0,"Bypass","Utility","Unprocessed audio"},
    {1,"NNComp RNN 8","Neural Audio","48 kHz pretrained recurrent effect"},
    {2,"NNComp GRU 8","Neural Audio","48 kHz pretrained gated recurrent effect"},
    {3,"NNComp LSTM 8","Neural Audio","48 kHz pretrained long short-term memory effect"}};
inline constexpr NativeFamily native_families[]={
    {"hyperdsp_mic_filter","HyperDSP Microphone DSP","mic_type",mic_modes},
    {"hyperdsp_native_filter","HyperDSP Filter","mode",filter_modes},
    {"hyperdsp_dynamics_filter","HyperDSP Dynamics","mode",dynamics_modes},
    {"hyperdsp_dynamic_eq_filter","HyperDSP Dynamic EQ","mode",dynamic_eq_modes},
    {"hyperdsp_transient_filter","HyperDSP Transient","mode",transient_modes},
    {"hyperdsp_stereo_filter","HyperDSP Stereo","mode",stereo_modes},
    {"hyperdsp_multiband_filter","HyperDSP Multiband","mode",multiband_modes},
    {"hyperdsp_color_filter","HyperDSP Color","mode",color_modes},
    {"hyperdsp_time_filter","HyperDSP Time","mode",time_modes},
    {"hyperdsp_space_filter","HyperDSP Space","mode",space_modes},
    {"hyperdsp_spectral_filter","HyperDSP Spectral","mode",spectral_modes},
    {"hyperdsp_formant_filter","HyperDSP Formant","mode",formant_modes},
    {"hyperdsp_pedal_filter","HyperDSP Pedals","mode",pedal_modes},
    {"hyperdsp_amp_filter","HyperDSP Amplifier","mode",amp_modes},
    {"hyperdsp_neural_filter","HyperDSP Neural Audio","mode",neural_modes}};
inline void add_native_modes(obs_property_t* property,std::span<const NativeMode> modes){
    for(auto& m:modes)obs_property_list_add_int(property,m.name,m.value);
}
struct EffectEntry {
    std::string id,name,category,description,format,source,mode_key,path,label,maker;
    int mode=0,channels=0;
    bool compatible=false;
    std::vector<ControlHint> controls;
    bool controls_complete=false;
    std::vector<ClapParameterHint> clap_parameters;
    std::vector<Lv2ParameterHint> lv2_parameters;
    bool lv2_state_interface=false;
};
// Metadata-only inventory. No native libraries opened by this function.
inline std::vector<EffectEntry> effect_library(const Catalog& catalog,unsigned channels){
    std::vector<EffectEntry> entries;std::set<std::string> ids;
    for(auto& family:native_families)for(auto& m:family.modes)if(m.value){
        EffectEntry e;e.id=std::string("native:")+(std::string_view(family.source)=="hyperdsp_mic_filter"?"mic_modeler_filter":family.source)+":"+std::to_string(m.value);
        e.name=m.name;e.category=m.category;e.description=m.description;e.format="native";
        e.source=family.source;e.mode_key=family.mode_key;e.mode=m.value;e.maker="HyperDSP";
        e.compatible=channels>=1&&channels<=8&&(e.source!="hyperdsp_stereo_filter"||channels==2);
        entries.push_back(std::move(e));
    }
    for(auto& plugin:catalog){
        EffectEntry e;e.id="ladspa:"+plugin.id();
        if(!ids.insert(e.id).second)continue;
        e.name=plugin.name;e.category=plugin.category.empty()?"Other":plugin.category;
        e.format="ladspa";e.source="hyperdsp_ladspa_filter";e.path=plugin.path;e.label=plugin.label;
        e.maker=plugin.maker;e.channels=plugin.channels;e.controls=plugin.controls;e.controls_complete=plugin.controls_complete;
        e.description="Scanned descriptor; processing not individually qualified";
        std::error_code ec;
        e.compatible=channels>=1&&channels<=8&&(plugin.channels==1||channels==2)&&std::filesystem::is_regular_file(platform::native_path(e.path),ec);
        entries.push_back(std::move(e));
    }
    return entries;
}
inline void append_clap_effects(std::vector<EffectEntry>& entries,const std::vector<ClapCatalogEntry>& catalog,unsigned channels){
#ifdef __linux__
    std::set<std::string> ids;
    for(auto& plugin:catalog){
        EffectEntry e;e.id=plugin.effect_id();
        if(!plugin.inspected||plugin.instrument||!ids.insert(e.id).second)continue;
        e.name=plugin.name;e.maker=plugin.vendor;e.category="External effects";e.format="clap";e.source="hyperdsp_graph_filter";
        e.path=plugin.path;e.label=plugin.id;e.channels=int(plugin.channels);e.clap_parameters=plugin.parameters;
        e.description="Inspected CLAP descriptor; live graph preparation revalidates parameters and layout";
        std::error_code ec;
        e.compatible=channels==plugin.channels&&std::filesystem::is_regular_file(platform::native_path(e.path),ec);
        entries.push_back(std::move(e));
    }
#else
    (void)entries;(void)catalog;(void)channels;
#endif
}
inline void append_lv2_effects(std::vector<EffectEntry>& entries,const std::vector<Lv2CatalogEntry>& catalog,unsigned channels){
    for(auto& plugin:catalog){
        EffectEntry e;e.id=plugin.effect_id();e.name=plugin.name;e.category="External effects";e.format="lv2";
        e.source="hyperdsp_graph_filter";e.path=plugin.path;e.label=plugin.id;e.channels=int(plugin.channels);
        e.lv2_parameters=plugin.parameters;e.lv2_state_interface=plugin.state_interface;e.description="Offline-qualified LV2 effect; "+(plugin.latency_known?std::to_string(plugin.latency_samples)+" samples latency at scan settings/48 kHz":std::string("latency unknown"))+"; revalidated on Apply";
        if(plugin.unconnected_ports)e.description+="; "+std::to_string(plugin.unconnected_ports)+" optional port(s) disconnected";
        if(plugin.discarded_cv_outputs)e.description+="; "+std::to_string(plugin.discarded_cv_outputs)+" CV output(s) not routed";
        std::error_code ec;
        e.compatible=channels>=1&&channels<=8&&(plugin.channels==1||plugin.channels==channels)&&
            std::filesystem::is_regular_file(platform::native_path(e.path)/"manifest.ttl",ec);
        entries.push_back(std::move(e));
    }
}
inline void append_graph_effects(std::vector<EffectEntry>& entries,unsigned channels){
    {
        EffectEntry e;e.id="native:hyperdsp_vocoder_filter:1";e.name="Vocoder";e.category="Vocoder";
        e.description="Channel vocoder with internal carrier, pitch tracking, and harmony";
        e.format="native";e.source="hyperdsp_vocoder_filter";e.mode=1;e.maker="HyperDSP";
        e.compatible=channels>=1&&channels<=8;
        entries.push_back(std::move(e));
    }
#ifdef HYPERDSP_RETRO_SPACE_GRAPH
    {
        EffectEntry e;e.id="native:hyperdsp_retro_space_filter:1";e.name="Retro Space (SC-55)";e.category="Delay / Reverb";
        e.description="EmuSC hardware-effect reverb and chorus model (mono/stereo only)";
        e.format="native";e.source="hyperdsp_retro_space_filter";e.mode=1;e.maker="HyperDSP";
        e.compatible=channels>=1&&channels<=2;
        entries.push_back(std::move(e));
    }
#endif
#ifdef HYPERDSP_CONVOLUTION_GRAPH
    {
        EffectEntry e;e.id="native:hyperdsp_convolution_filter:1";e.name="Convolution Reverb";e.category="Delay / Reverb";
        e.description="Procedural partitioned convolution reverb";
        e.format="native";e.source="hyperdsp_convolution_filter";e.mode=1;e.maker="HyperDSP";
        e.compatible=channels>=1&&channels<=8;
        entries.push_back(std::move(e));
    }
#endif
#ifdef HYPERDSP_FAUST_GRAPH
    {
        EffectEntry e;e.id="faust:";e.name="Faust DSP script";e.category="External effects";
        e.description="Compile a local Faust .dsp script node in the graph";
        e.format="faust";e.source="hyperdsp_graph_filter";e.maker="HyperDSP";
        e.compatible=channels>=1&&channels<=8;
        entries.push_back(std::move(e));
    }
#endif
#ifdef HYPERDSP_CSOUND_GRAPH
    {
        EffectEntry e;e.id="csound:";e.name="Csound CSD script";e.category="External effects";
        e.description="Compile a local Csound .csd script node in the graph";
        e.format="csound";e.source="hyperdsp_graph_filter";e.maker="HyperDSP";
        e.compatible=channels>=1&&channels<=8;
        entries.push_back(std::move(e));
    }
#endif
}
inline std::vector<EffectEntry> search_effects(const std::vector<EffectEntry>& entries,const std::string& query,const std::string& format=""){
    std::vector<EffectEntry> result;
    for(auto& e:entries){
        if(!format.empty()&&format!=e.format)continue;
        if(match_words(e.name+" "+e.category+" "+e.description+" "+e.format+" "+e.source+" "+e.maker+" "+e.label+" "+
            platform::utf8_path(platform::native_path(e.path).filename())+" "+(e.channels==1?"mono":e.channels==2?"stereo":""),query))
            result.push_back(e);
    }
    return result;
}
}
