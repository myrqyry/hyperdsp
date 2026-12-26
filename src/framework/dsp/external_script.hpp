#pragma once
#include "platform/native_library.hpp"
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <string_view>
namespace hyperdsp {
inline constexpr size_t external_script_limit=256*1024;
struct ExternalScript {std::filesystem::path path;std::string source;};
inline ExternalScript read_external_script(std::string_view value,std::string_view extension){
    if(value.empty()||value.size()>4096||value.find_first_of("\t\r\n")!=value.npos||value.find('\0')!=value.npos)
        throw std::invalid_argument("Invalid DSP path");
    std::filesystem::path path;
    try{path=platform::native_path(value);}catch(...){throw std::invalid_argument("Invalid DSP path");}
    if(!path.is_absolute()||path.extension()!=extension)
        throw std::invalid_argument("Choose an absolute "+std::string(extension)+" file");
    std::error_code ec;
    if(!std::filesystem::is_regular_file(path,ec)||ec)
        throw std::runtime_error("DSP file is missing or is not a regular file");
    std::ifstream in(path,std::ios::binary);
    if(!in)throw std::runtime_error("Cannot open DSP file");
    std::string source(external_script_limit+1,'\0');
    in.read(source.data(),std::streamsize(external_script_limit+1));
    const auto count=in.gcount();
    if(count<=0||count>std::streamsize(external_script_limit)||(!in.eof()&&in.fail()))
        throw std::runtime_error("Invalid or oversized DSP file (256 KiB limit)");
    source.resize(std::size_t(count));
    if(source.find('\0')!=source.npos)throw std::runtime_error("Invalid DSP source");
    return {std::move(path),std::move(source)};
}
}
