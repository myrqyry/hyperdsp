#include "framework/obs/runtime_properties.hpp"
#ifdef HYPERDSP_WITH_BUILDER
#include <QDesktopServices>
#include <QUrl>
#include <QMessageBox>
#include <QFileDialog>
#include "framework/obs/runtime_import.hpp"
#endif
namespace hyperdsp::obs_runtime {
void add(obs_properties_t* p,const Info& info,const char* prefix){
    auto root=platform::external_runtime_root();
    auto dir=root.is_absolute()?root/info.id:std::filesystem::path{};
    std::string note=std::string("Runtime: ")+info.title+". "+info.instructions;
    if(info.url){note+="\nDownload: ";note+=info.url;}
    if(!dir.empty()){note+="\nRuntime folder: ";note+=platform::utf8_path(dir);}
    note+="\nUse Add runtime file to copy a compatible local file, or Open runtime folder for dependencies and manual updates.";
    note+="\nRestart OBS after installation or replacement. Only install native libraries from trusted sources.";
    auto* property=obs_properties_add_text(p,(std::string(prefix)+"runtime_location").c_str(),note.c_str(),OBS_TEXT_INFO);
    obs_property_text_set_info_word_wrap(property,true);
#ifdef HYPERDSP_WITH_BUILDER
    // The static descriptors outlive all properties objects. Neither a scene
    // nor a downloaded archive can choose a URL or arbitrary load path.
    auto* data=const_cast<Info*>(&info);
    obs_properties_add_button2(p,(std::string(prefix)+"runtime_import").c_str(),(std::string("Add ")+info.title+" file…").c_str(),[](obs_properties_t*,obs_property_t*,void* raw){
        const auto& i=*static_cast<Info*>(raw);
        const auto root=platform::external_runtime_root();
        if(!root.is_absolute()){
            QMessageBox::warning(nullptr,"HyperDSP","Runtime folder is unavailable.");return false;
        }
        const auto names=runtime_filenames(QString::fromUtf8(i.id));
        const auto file=QFileDialog::getOpenFileName(nullptr,QString("Add %1 runtime file").arg(QString::fromUtf8(i.title)),
            QString{},QString("Supported files (%1);;All files (*)").arg(names.join(' ')));
        if(file.isEmpty())return false;
        if(QMessageBox::question(nullptr,"HyperDSP","Only add files from sources you trust and have permission to use. Copy the selected file into HyperDSP's runtime folder?")!=QMessageBox::Yes)return false;
        const auto error=import_runtime_file(QString::fromUtf8(platform::utf8_path(root).c_str()),QString::fromUtf8(i.id),file);
        if(!error.isEmpty())QMessageBox::warning(nullptr,"HyperDSP",error);
        else QMessageBox::information(nullptr,"HyperDSP","Runtime file added. Install any remaining dependencies, then restart OBS.");
        return false;
    },data);
    if(info.url)obs_properties_add_button2(p,(std::string(prefix)+"runtime_download").c_str(),(std::string("Download ")+info.title).c_str(),[](obs_properties_t*,obs_property_t*,void* raw){
        auto& i=*static_cast<Info*>(raw);
        if(!QDesktopServices::openUrl(QUrl(QString::fromUtf8(i.url))))
            QMessageBox::warning(nullptr,"HyperDSP","Could not open the browser. Use the download URL shown above.");
        return false;
    },data);
    obs_properties_add_button2(p,(std::string(prefix)+"runtime_folder").c_str(),(std::string("Open ")+info.title+" folder").c_str(),[](obs_properties_t*,obs_property_t*,void* raw){
        auto& i=*static_cast<Info*>(raw);auto root=platform::external_runtime_root();
        if(root.empty()||!root.is_absolute())return false;
        auto folder=root/i.id;std::error_code ec;std::filesystem::create_directories(folder,ec);
        if(ec){QMessageBox::warning(nullptr,"HyperDSP","Could not create runtime folder.");return false;}
        if(!QDesktopServices::openUrl(QUrl::fromLocalFile(QString::fromUtf8(platform::utf8_path(folder).c_str()))))
            QMessageBox::warning(nullptr,"HyperDSP","Could not open the runtime folder. Use the path displayed above.");
        return false;
    },data);
#endif
}
}
