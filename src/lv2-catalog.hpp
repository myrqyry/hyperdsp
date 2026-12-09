#pragma once
#include "clap-catalog.hpp"
namespace hyperdsp {
struct Lv2ParameterHint {
    std::string key,name;
    double min,max,initial;
    bool stepped;
    bool sample_scaled=false,cv=false;
    std::vector<std::pair<double,std::string>> choices;
};
struct Lv2CatalogEntry {
    std::string path,id,name;
    unsigned channels=0,unconnected_ports=0,discarded_cv_outputs=0,latency_samples=0;
    bool latency_known=false,state_interface=false;
    std::vector<Lv2ParameterHint> parameters;
    std::string effect_id()const{return "lv2:"+path+"\t"+id;}
};
inline std::string lv2_catalog_path(){
    if(const char* p=std::getenv("HYPERDSP_LV2_CATALOG"))return p;
    char* path=obs_module_config_path("lv2-catalog.json");
    std::string result=path?path:"";bfree(path);return result;
}
inline std::vector<Lv2CatalogEntry> read_lv2_catalog(const std::string& path){
    std::vector<Lv2CatalogEntry> result;
#ifdef __linux__
    if(path.empty())return result;
    std::error_code ec;auto size=std::filesystem::file_size(platform::native_path(path),ec);
    if(ec||size>16*1024*1024+1)return result;
    auto* root=obs_data_create_from_json_file(path.c_str());
    if(!root)return result;
    auto text=[](std::string_view s,size_t limit){return !s.empty()&&s.size()<=limit&&s.find_first_of("\t\r\n")==s.npos&&s.find('\0')==s.npos;};
    if(obs_data_get_int(root,"schema")==1)if(auto* items=obs_data_get_array(root,"plugins")){
        for(size_t i=0;i<std::min<size_t>(obs_data_array_count(items),20000);++i){
            auto* item=obs_data_array_item(items,i);
            Lv2CatalogEntry e{obs_data_get_string(item,"path"),obs_data_get_string(item,"id"),obs_data_get_string(item,"name")};
            auto ch=obs_data_get_int(item,"channels");
            bool valid=obs_data_get_bool(item,"qualified")&&ch>=1&&ch<=8&&platform::absolute_library_path(e.path)&&
                platform::native_path(e.path).extension()==".lv2"&&text(e.id,4096)&&text(e.name,4096)&&e.effect_id().size()<=4096;
            if(valid){
                e.channels=unsigned(ch);e.state_interface=obs_data_get_bool(item,"state_interface");
                auto disconnected=obs_data_get_int(item,"unconnected_ports"),discarded=obs_data_get_int(item,"discarded_cv_outputs");
                valid=disconnected>=0&&disconnected<=256&&discarded>=0&&discarded<=256;
                e.unconnected_ports=unsigned(disconnected);e.discarded_cv_outputs=unsigned(discarded);
                if(auto* params=obs_data_get_array(item,"parameters")){
                    valid=valid&&obs_data_array_count(params)<=256;
                    for(size_t j=0;valid&&j<obs_data_array_count(params);++j){
                        auto* p=obs_data_array_item(params,j);
                        Lv2ParameterHint hint{obs_data_get_string(p,"key"),obs_data_get_string(p,"name"),
                            obs_data_get_double(p,"min"),obs_data_get_double(p,"max"),obs_data_get_double(p,"default"),obs_data_get_bool(p,"stepped")};
                        valid=text(hint.key,64)&&text(hint.name,4096)&&
                            obs_data_has_user_value(p,"min")&&obs_data_has_user_value(p,"max")&&obs_data_has_user_value(p,"default")&&obs_data_has_user_value(p,"stepped")&&
                            std::isfinite(float(hint.min))&&std::isfinite(float(hint.max))&&std::isfinite(float(hint.initial))&&
                            hint.min<=hint.initial&&hint.initial<=hint.max&&(!hint.stepped||std::round(hint.initial)==hint.initial)&&
                            std::none_of(e.parameters.begin(),e.parameters.end(),[&](auto& x){return x.key==hint.key;});
                        hint.sample_scaled=obs_data_get_bool(p,"sample_scaled");hint.cv=obs_data_get_bool(p,"cv");
                        if(auto* choices=obs_data_get_array(p,"choices")){
                            valid=valid&&obs_data_array_count(choices)>0&&obs_data_array_count(choices)<=256&&!hint.sample_scaled;
                            for(size_t k=0;valid&&k<obs_data_array_count(choices);++k){
                                auto* choice=obs_data_array_item(choices,k);
                                double value=obs_data_get_double(choice,"value");
                                std::string label=obs_data_get_string(choice,"label");
                                valid=obs_data_has_user_value(choice,"value")&&text(label,256)&&std::isfinite(value)&&
                                    value>=hint.min&&value<=hint.max&&(!hint.stepped||std::round(value)==value)&&
                                    std::none_of(hint.choices.begin(),hint.choices.end(),[&](auto& x){return float(x.first)==float(value);});
                                if(valid)hint.choices.emplace_back(value,std::move(label));
                                obs_data_release(choice);
                            }
                            obs_data_array_release(choices);
                            valid=valid&&std::any_of(hint.choices.begin(),hint.choices.end(),[&](auto& x){return x.first==hint.initial;});
                        }
                        if(hint.sample_scaled)valid=valid&&!hint.stepped&&std::isfinite(float(hint.min*192000))&&std::isfinite(float(hint.max*192000));
                        if(valid)e.parameters.push_back(std::move(hint));
                        obs_data_release(p);
                    }
                    obs_data_array_release(params);
                }else valid=false;
                // Catalog flags alone are insufficient for admission: require the
                // bounded PCM qualification record produced by our scanner.
                if(auto* pcm=obs_data_get_obj(item,"qualification")){
                    auto dry=obs_data_get_double(pcm,"input_rms"),wet=obs_data_get_double(pcm,"output_rms");
                    valid=valid&&obs_data_get_int(pcm,"frames")==16384&&obs_data_get_int(pcm,"channels")==std::max(2LL,(long long)ch)&&
                        std::isfinite(dry)&&dry>0&&std::isfinite(wet)&&wet>=0&&obs_data_has_user_value(pcm,"output_rms");
                    e.latency_known=obs_data_get_bool(pcm,"latency_known");
                    auto latency=obs_data_get_int(pcm,"latency_samples");
                    valid=valid&&latency>=0&&latency<=16384&&(e.latency_known||latency==0);
                    if(e.latency_known)valid=valid&&obs_data_has_user_value(pcm,"latency_samples");
                    e.latency_samples=unsigned(latency);
                    obs_data_release(pcm);
                }else valid=false;
                if(valid&&std::none_of(result.begin(),result.end(),[&](auto& x){return x.effect_id()==e.effect_id();}))result.push_back(std::move(e));
            }
            obs_data_release(item);
        }
        obs_data_array_release(items);
    }
    obs_data_release(root);
#else
    (void)path;
#endif
    return result;
}
inline std::vector<Lv2CatalogEntry> read_lv2_catalog(){return read_lv2_catalog(lv2_catalog_path());}
inline std::vector<std::string> lv2_effect_allowlist(){
    std::vector<std::string> result;
    for(auto& e:read_lv2_catalog())result.push_back(e.effect_id());
    return result;
}
inline std::vector<std::string> draft_external_allowlist(const std::string& raw){
    std::vector<std::string> result;
    if(raw.find("clap:")!=raw.npos)result=clap_effect_allowlist();
    if(raw.find("lv2:")!=raw.npos)for(auto& id:lv2_effect_allowlist())result.push_back(std::move(id));
    return result;
}
}
