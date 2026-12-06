#pragma once
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStringList>
namespace hyperdsp::obs_runtime {
inline QStringList runtime_filenames(const QString& id){
#ifdef _WIN32
    if(id=="fluidsynth")return {"libfluidsynth-3.dll","libfluidsynth.dll","fluidsynth.dll"};
    if(id=="csound")return {"csound64.dll","libcsound64.dll"};
    if(id=="faust")return {"libfaust.dll","faust.dll"};
    if(id=="sam")return {"voice_sam_experimental.dll"};
    if(id=="echotalk")return {"say.exe","textalker.dsk","LICENSE","THIRD_PARTY_LICENSES.md"};
#elif defined(__APPLE__)
    if(id=="fluidsynth")return {"libfluidsynth.3.dylib","libfluidsynth.dylib"};
    if(id=="csound")return {"libcsound64.6.0.dylib","libcsound64.dylib"};
    if(id=="faust")return {"libfaust.2.dylib","libfaust.dylib"};
    if(id=="sam")return {"libvoice_sam_experimental.dylib"};
    if(id=="echotalk")return {"say","textalker.dsk","LICENSE","THIRD_PARTY_LICENSES.md"};
#else
    if(id=="fluidsynth")return {"libfluidsynth.so.3"};
    if(id=="csound")return {"libcsound64.so.6.0","libcsound64.so.6"};
    if(id=="faust")return {"libfaust.so.2"};
    if(id=="sam")return {"libvoice_sam_experimental.so"};
    if(id=="echotalk")return {"say","textalker.dsk","LICENSE","THIRD_PARTY_LICENSES.md"};
#endif
    return {};
}
// Empty result means success. Only explicitly selected local files are
// copied; never launch, extract, rename or overwrite a runtime here.
inline QString import_runtime_file(const QString& root,const QString& id,const QString& source){
    const QFileInfo input(source);
    const auto name=input.fileName();
    if(!QDir::isAbsolutePath(root)||!input.isAbsolute()||!runtime_filenames(id).contains(name))
        return "Select a supported runtime filename for this backend.";
    const qint64 cap=name=="textalker.dsk"?4ll*1024*1024:512ll*1024*1024;
    if(!input.isFile()||!input.isReadable()||input.size()<=0||input.size()>cap)
        return "Runtime file is missing, unreadable, empty or too large.";
    QDir folder(QDir(root).filePath(id));
    if(!folder.mkpath("."))return "Could not create runtime folder.";
    const auto target=folder.filePath(name);
    const QFileInfo existing(target);
    if(existing.exists()||existing.isSymLink())return "A file with this name already exists. Close OBS and replace it manually if needed.";
    QFile file(source);
    if(!file.copy(target))return "Could not copy runtime file: "+file.errorString();
#ifndef _WIN32
    if(id=="echotalk"&&name=="say"){
        QFile executable(target);
        if(!executable.setPermissions(executable.permissions()|QFileDevice::ExeOwner|QFileDevice::ExeUser)){
            executable.remove();return "Could not set the helper's executable permission.";
        }
    }
#endif
    return {};
}
}
