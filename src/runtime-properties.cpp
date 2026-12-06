#include "framework/obs/runtime_properties.hpp"
#ifdef HYPERDSP_WITH_BUILDER
#include <QDesktopServices>
#include <QUrl>
#include <QMessageBox>
#endif
namespace hyperdsp::obs_runtime {
void add(obs_properties_t* p,const Info& info,const char* prefix){
    auto root=platform::external_runtime_root();
    auto dir=root.is_absolute()?root/info.id:std::filesystem::path{};
    std::string note=std::string("Runtime: ")+info.title+". "+info.instructions;
    if(info.url){note+="\nDownload: ";note+=info.url;}
    if(!dir.empty()){note+="\nRuntime folder: ";note+=platform::utf8_path(dir);}
    note+="\nRestart OBS after installation or replacement. Only install native libraries from trusted sources.";
    auto* property=obs_properties_add_text(p,(std::string(prefix)+"runtime_location").c_str(),note.c_str(),OBS_TEXT_INFO);
    obs_property_text_set_info_word_wrap(property,true);
#ifdef HYPERDSP_WITH_BUILDER
    // The static descriptors outlive all properties objects. Neither a scene
    // nor a downloaded archive can choose a URL or arbitrary load path.
    auto* data=const_cast<Info*>(&info);
    if(info.url)obs_properties_add_button2(p,(std::string(prefix)+"runtime_download").c_str(),"Download runtime",[](obs_properties_t*,obs_property_t*,void* raw){
        auto& i=*static_cast<Info*>(raw);
        if(!QDesktopServices::openUrl(QUrl(QString::fromUtf8(i.url))))
            QMessageBox::warning(nullptr,"HyperDSP","Could not open the browser. Use the download URL shown above.");
        return false;
    },data);
    obs_properties_add_button2(p,(std::string(prefix)+"runtime_folder").c_str(),"Open runtime folder",[](obs_properties_t*,obs_property_t*,void* raw){
        auto& i=*static_cast<Info*>(raw);auto root=platform::external_runtime_root();
        if(root.empty()||!root.is_absolute())return false;
        auto folder=root/i.id;std::error_code ec;std::filesystem::create_directories(folder,ec);
        if(ec){QMessageBox::warning(nullptr,"HyperDSP","Could not create runtime folder.");return false;}
        QDesktopServices::openUrl(QUrl::fromLocalFile(QString::fromUtf8(platform::utf8_path(folder).c_str())));return false;
    },data);
#endif
}
}
