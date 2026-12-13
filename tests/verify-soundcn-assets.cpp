#include "ui/soundcn_assets.hpp"
#include <cstdio>
#define CHECK(x) do {if(!(x)){std::fprintf(stderr,"FAIL line %d: %s\n",__LINE__,#x);return 1;}}while(0)
int main(){
    using namespace hyperdsp::soundcn;
    const auto items=catalog(R"({"items":[{"name":"click-soft","title":"Click Soft","author":"Kenney <https://kenney.nl>","meta":{"license":"CC0","format":"mp3","duration":0.2}},{"name":"wow","title":"Restricted","author":"Blizzard","meta":{"license":"CC0","format":"mp3","duration":0.2}},{"name":"../evil","author":"Kenney","meta":{"license":"CC0","format":"mp3","duration":0.2}},{"name":"missing-license","author":"Kenney","meta":{"format":"mp3","duration":0.2}}]})");
    CHECK(items.size()==1&&items[0].slug=="click-soft");
    const QByteArray good=R"(export const asset={name: "click-soft",dataUri: "data:audio/mpeg;base64,SUQz",format: "mp3",license: "CC0",author: "Kenney"};)";
    CHECK(mp3(good,"click-soft")=="ID3");
    CHECK(mp3(good,"other").isEmpty());
    auto bad=good;bad.replace("CC0","restricted");CHECK(mp3(bad,"click-soft").isEmpty());
    bad=good;bad.replace("SUQz","!!!");CHECK(mp3(bad,"click-soft").isEmpty());
    bad=good;bad.replace("Kenney","Blizzard");CHECK(mp3(bad,"click-soft").isEmpty());
    CHECK(mp3(good+good,"click-soft").isEmpty());
    CHECK(catalog(QByteArray(3*1024*1024,'x')).isEmpty());
    std::puts("SOUNDCN_ASSETS_PASS");
}
