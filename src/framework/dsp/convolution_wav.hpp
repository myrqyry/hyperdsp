#pragma once
#include "framework/dsp/convolution.hpp"
#include "framework/dsp/wav_audio.hpp"
namespace hyperdsp {
inline std::vector<std::vector<float>> load_convolution_wav(const std::filesystem::path& path,unsigned rate,unsigned channels,bool normalize=false,bool matrix=false){
    return load_bounded_wav(path,rate,channels,normalize,matrix,true);
}
}
