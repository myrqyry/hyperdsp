#pragma once
#include "native_library.hpp"
#include <cstdlib>
#include <initializer_list>
#include <stdexcept>
#include <string>
#include <filesystem>

namespace hyperdsp::platform {
// Set once during module load, before OBS registers sources. The directory
// is global to HyperDSP, not a scene-controlled executable path.
inline std::filesystem::path runtime_root;
inline void set_runtime_root(std::filesystem::path root){
    // Headless libobs may return a relative config path. Do not load from cwd.
    runtime_root=root.is_absolute()?std::move(root):std::filesystem::path{};
}
inline std::filesystem::path external_runtime_root(){
    if(const char* override_root=std::getenv("HYPERDSP_RUNTIME_ROOT");override_root&&*override_root)
        return native_path(override_root);
    return runtime_root;
}
inline bool exclusive_runtime_root(){const char* p=std::getenv("HYPERDSP_RUNTIME_ROOT");return p&&*p;}
struct RuntimeLibrary{
    void* handle=nullptr;
    std::string backend,loaded_from;
    RuntimeLibrary(const char* id,std::initializer_list<const char*> names):backend(id){
        auto root=external_runtime_root();
        if(!root.empty()&&!root.is_absolute())throw std::runtime_error("Runtime directory must be absolute");
        auto try_absolute=[&](const std::filesystem::path& path){
            if(handle)return;
            std::error_code ec;
            if(std::filesystem::is_regular_file(path,ec)&&!ec){
                auto utf8=utf8_path(path);handle=open_library(utf8);
                if(handle)loaded_from=utf8;
            }
        };
        if(!root.empty())for(auto name:names)try_absolute(root/backend/name);
        if(!exclusive_runtime_root()&&!handle){
            for(auto name:names){
#ifdef _WIN32
                // No current directory or scene-provided DLL search path.
                handle=LoadLibraryExW(native_path(name).c_str(),nullptr,
                    LOAD_LIBRARY_SEARCH_SYSTEM32|LOAD_LIBRARY_SEARCH_USER_DIRS);
#else
#ifdef __APPLE__
                try_absolute(std::filesystem::path("/opt/homebrew/lib")/name);
                try_absolute(std::filesystem::path("/usr/local/lib")/name);
#endif
                if(!handle)handle=dlopen(name,RTLD_NOW|RTLD_LOCAL);
#endif
                if(handle){if(loaded_from.empty())loaded_from=name;break;}
            }
        }
        if(!handle)throw std::runtime_error("Runtime missing or could not load: "+backend+". Install the compatible runtime, then restart OBS. See Runtime in source properties.");
    }
    ~RuntimeLibrary(){close_library(handle);}
    RuntimeLibrary(const RuntimeLibrary&)=delete;
    RuntimeLibrary& operator=(const RuntimeLibrary&)=delete;
    template<class Function> Function required(const char* name){
        auto fn=library_symbol<Function>(handle,name);
        if(!fn)throw std::runtime_error("Runtime "+backend+" is incompatible: missing "+name);
        return fn;
    }
};
}
