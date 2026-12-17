#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>

namespace hyperdsp {
enum class WavChunkError { None, InvalidSignature, InvalidRiffSize, TruncatedChunk };

struct WavChunk {
    std::size_t offset=0, size=0;
};
struct WavChunks {
    WavChunk format, samples;
    WavChunkError error=WavChunkError::None;
};

// Only RIFF framing is shared. Callers own file, format, and duration policy.
inline WavChunks scan_wav_chunks(std::span<const std::uint8_t> bytes)
{
    WavChunks chunks;
    if(bytes.size()<12||std::memcmp(bytes.data(),"RIFF",4)||std::memcmp(bytes.data()+8,"WAVE",4)){
        chunks.error=WavChunkError::InvalidSignature;
        return chunks;
    }
    const auto u32=[&](std::size_t p){
        return std::uint32_t(bytes[p])|(std::uint32_t(bytes[p+1])<<8)|
               (std::uint32_t(bytes[p+2])<<16)|(std::uint32_t(bytes[p+3])<<24);
    };
    const std::uint32_t riff_size=u32(4);
    if(riff_size<4||riff_size>bytes.size()-8){
        chunks.error=WavChunkError::InvalidRiffSize;
        return chunks;
    }
    const std::size_t end=std::size_t(riff_size)+8;
    // Match the readers' existing tolerance for a final partial chunk header.
    for(std::size_t at=12;end-at>=8;){
        const std::size_t start=at+8, size=u32(at+4), pad=size&1;
        if(size>end-start||pad>end-start-size){
            chunks.error=WavChunkError::TruncatedChunk;
            return chunks;
        }
        const auto* tag=bytes.data()+at;
        if(!chunks.format.offset&&!std::memcmp(tag,"fmt ",4))chunks.format={start,size};
        if(!chunks.samples.offset&&!std::memcmp(tag,"data",4))chunks.samples={start,size};
        at=start+size+pad;
    }
    return chunks;
}
}
