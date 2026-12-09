#include "clap-editor.hpp"
#include <QApplication>
#include <QFile>
#include <QSaveFile>
#include <QJsonDocument>
int main(int argc,char** argv){
    QApplication app(argc,argv);
    if(argc!=3)return 2;
    QFile request(QString::fromLocal8Bit(argv[1]));
    if(!request.open(QIODevice::ReadOnly)||request.size()>196608)return 3;
    auto json=QJsonDocument::fromJson(request.readAll());if(!json.isObject())return 3;
    hyperdsp::ClapEditor editor;QString error;
    if(!editor.open(json.object(),error)){qWarning("%s",qPrintable(error));return 4;}
    if(editor.exec()==QDialog::Accepted){
        auto state=editor.capture(error);
        if(!state){qWarning("%s",qPrintable(error));return 4;}
        QSaveFile out(QString::fromLocal8Bit(argv[2]));auto data=QByteArray::fromStdString(hyperdsp::encode_clap_state(*state));
        if(out.open(QIODevice::WriteOnly)&&out.write(data)==data.size()&&out.commit())return 0;
        return 5;
    }
    return 1;
}
