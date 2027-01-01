#pragma once
#include "ladspa-catalog.hpp"
namespace hyperdsp {
struct ClapParameterHint {
    uint32_t id,flags;
    std::string name;
    double min,max,initial;
};
struct ClapCatalogEntry {
    std::string path,id,name,vendor;
    unsigned channels=0;
    std::vector<ClapParameterHint> parameters;
    bool inspected=false,instrument=false;
    std::string effect_id()const{return "clap:"+path+"\t"+id;}
};
inline std::string clap_catalog_path(){
#ifdef _WIN32
    if(const wchar_t* p=_wgetenv(L"HYPERDSP_CLAP_CATALOG"))return platform::utf8_path(std::filesystem::path(p));
#else
    if(const char* p=std::getenv("HYPERDSP_CLAP_CATALOG"))return p;
#endif
    char* config=obs_module_config_path("clap-catalog.json");
    std::string result=config?config:"";bfree(config);return result;
}
inline std::vector<ClapCatalogEntry> read_clap_catalog(const std::string& path){
    std::vector<ClapCatalogEntry> entries;
    if(path.empty()||!catalog_file_within_limit(path))return entries;
    auto* root=obs_data_create_from_json_file(path.c_str());
    if(!root)return entries;
    if(obs_data_get_int(root,"schema")==1){
        if(auto* plugins=obs_data_get_array(root,"plugins")){
            for(size_t i=0;i<std::min<size_t>(obs_data_array_count(plugins),20000);++i){
                auto* item=obs_data_array_item(plugins,i);
                ClapCatalogEntry e{obs_data_get_string(item,"path"),obs_data_get_string(item,"id"),
                    obs_data_get_string(item,"name"),obs_data_get_string(item,"vendor")};
                e.instrument=obs_data_get_bool(item,"instrument");
                const auto channels=obs_data_get_int(item,"channels");
                e.channels=channels>0&&channels<=8?unsigned(channels):0;
                if(auto* params=obs_data_get_array(item,"parameters")){
                    bool valid=obs_data_array_count(params)<=256;
                    for(size_t j=0;j<std::min<size_t>(obs_data_array_count(params),256);++j){
                        auto* p=obs_data_array_item(params,j);
                        auto id=obs_data_get_int(p,"id"),flags=obs_data_get_int(p,"flags");
                        double lo=obs_data_get_double(p,"min"),hi=obs_data_get_double(p,"max"),initial=obs_data_get_double(p,"default");
                        if(id>=0&&id<UINT32_MAX&&flags>=0&&flags<=UINT32_MAX&&
                           std::isfinite(lo)&&std::isfinite(hi)&&std::isfinite(initial)&&lo<=initial&&initial<=hi&&
                           std::none_of(e.parameters.begin(),e.parameters.end(),[&](auto& x){return x.id==id;}))
                            e.parameters.push_back({uint32_t(id),uint32_t(flags),obs_data_get_string(p,"name"),lo,hi,initial});
                        else valid=false;
                        obs_data_release(p);
                    }
                    e.inspected=valid&&obs_data_get_bool(item,"inspected")&&e.channels;
                    obs_data_array_release(params);
                }
                if(platform::absolute_library_path(e.path)&&!e.id.empty()&&!e.name.empty()&&
                   e.id.find_first_of("\t\r\n")==std::string::npos)entries.push_back(std::move(e));
                obs_data_release(item);
            }
            obs_data_array_release(plugins);
        }
    }
    obs_data_release(root);return entries;
}
inline std::vector<ClapCatalogEntry> read_clap_catalog(){return read_clap_catalog(clap_catalog_path());}
// A local scan is the admission authority. Plugin paths in graph JSON alone
// never authorize a new library. This is not a sandbox for native code.
inline std::vector<std::string> clap_instrument_allowlist(){
    std::vector<std::string> allowed;
#if defined(__linux__) || defined(HYPERDSP_CLAP_MAIN_OWNER)
    for(const auto& e:read_clap_catalog())if(e.inspected&&e.instrument&&(e.channels==1||e.channels==2))allowed.push_back(e.effect_id());
#endif
    return allowed;
}
inline std::vector<std::string> clap_effect_allowlist(){
    std::vector<std::string> allowed;
#if defined(__linux__) || defined(HYPERDSP_CLAP_MAIN_OWNER)
    for(const auto& e:read_clap_catalog())if(e.inspected&&!e.instrument)allowed.push_back(e.effect_id());
#endif
    return allowed;
}

}
