#include "ui/pad_svg.hpp"
#include <QApplication>
#include <cstdio>
#define CHECK(x) do {if(!(x)){std::fprintf(stderr,"FAIL %d: %s\n",__LINE__,#x);return 1;}}while(0)
int main(int argc,char**argv){
 QApplication app(argc,argv);
 using namespace hyperdsp::padsvg;
 QByteArray source=R"(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24"><rect width="24" height="24" fill="#22bb88"/><circle cx="12" cy="12" r="5" fill="#ee3366"/></svg>)";
 CHECK(valid(source));
 CHECK(decode(source.toBase64())==source);
 auto original=icon(source,false,Qt::white).pixmap(96,96).toImage();
 CHECK(original.size()==QSize(96,96)&&original.pixelColor(48,48)==QColor("#ee3366")&&original.pixelColor(10,10)==QColor("#22bb88"));
 auto tinted=icon(source,true,Qt::black).pixmap(96,96).toImage();
 CHECK(tinted.pixelColor(48,48)==QColor(Qt::black));
 CHECK(!valid("<svg><script/></svg>"));
 CHECK(!valid("<svg><image href='file:///tmp/test.png'/></svg>"));
 CHECK(!valid("<svg><path fill='url(https://example.com/a)'/></svg>"));
 CHECK(!valid("<!DOCTYPE svg><svg/>"));
 CHECK(!valid("<svg><g></svg>"));
 CHECK(!valid(QByteArray(70000,'x')));
 CHECK(decode("!!!").isEmpty());
 std::puts("PAD_SVG_PASS");
}
