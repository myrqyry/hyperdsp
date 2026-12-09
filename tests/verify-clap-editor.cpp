#include "clap-editor.hpp"
#include <QApplication>
#include <QEventLoop>
#include <QTimer>
#include <QTemporaryDir>
#include <cmath>
#include <cstring>
#include <cstdio>
using namespace hyperdsp;
int main(int argc,char** argv){
    QApplication app(argc,argv);
    if(argc<2||argc>4)return 2;
    const bool fixture=argc==2;
    QString path=QString::fromLocal8Bit(argv[1]),id=fixture?"org.hyperdsp.test.gain":QString::fromLocal8Bit(argv[2]);
    QJsonObject request{{"path",path},{"id",id},{"params",fixture?QJsonObject{{"param_17",.25}}:QJsonObject{}},{"limit",65536}};
    ClapEditor editor;
    QString error;
    if(!editor.open(request,error)){std::fprintf(stderr,"%s\n",qPrintable(error));return 3;}
    editor.show();
    QEventLoop loop;QTimer::singleShot(250,&loop,&QEventLoop::quit);loop.exec();
    auto state=editor.capture(error);
    if(!state){std::fprintf(stderr,"%s\n",qPrintable(error));return 4;}
    if(fixture){
        double value=0;if(state->size()!=sizeof(value))return 5;
        std::memcpy(&value,state->data(),sizeof(value));
        if(std::abs(value-.75)>1e-9)return 6;
    }
    if(argc==4)editor.grab().save(QString::fromLocal8Bit(argv[3]));
    editor.closePlugin();
    ClapEditor restored;request.remove("params");request["state"]=QString::fromStdString(encode_clap_state(*state));
    if(!restored.open(request,error)){std::fprintf(stderr,"%s\n",qPrintable(error));return 7;}
    auto roundtrip=restored.capture(error);
    if(!roundtrip||*roundtrip!=*state)return 8;
    std::printf("CLAP_EDITOR_PASS bytes=%zu\n",state->size());return 0;
}
