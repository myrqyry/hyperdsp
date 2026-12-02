#include "retro-tract.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <sstream>
#include <string>
#include <vector>
#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"PROSODY FAIL %d: %s\n",__LINE__,#x);return 1;}}while(0)
struct Note{std::string phone;unsigned ms,start,end;};
static std::vector<Note> notes(const std::string& score){
    std::istringstream stream(score);std::vector<Note> result;std::string token;
    while(stream>>token){
        std::replace(token.begin(),token.end(),':',' ');std::istringstream p(token);Note n{};
        if(!(p>>n.phone>>n.ms>>n.start>>n.end))return {};
        result.push_back(n);
    }
    return result;
}
int main(){
    using namespace hyperdsp;
    const std::string phones="h_@_l_'oU D_'e@";
    std::string legacy,zero,statement,question,excited,comma;
    CHECK(tract_score_from_espeak(phones,64,72,legacy));
    CHECK(tract_score_from_espeak(phones,64,72,zero,"Hello there?",0)&&zero==legacy);
    CHECK(tract_score_from_espeak(phones,64,72,statement,"Hello there.",100));
    CHECK(tract_score_from_espeak(phones,64,72,question,"Hello there?",100));
    CHECK(tract_score_from_espeak(phones,64,72,excited,"Hello there!",100));
    CHECK(statement!=question&&statement!=excited&&question!=excited);
    auto a=notes(statement),b=notes(question),c=notes(excited);
    CHECK(a.size()>5&&a.size()==b.size()&&b.size()==c.size());
    CHECK(a.back().end<a.front().start&&b.back().end>b.front().start);
    CHECK(b.back().end>a.back().end+30);
    CHECK(c.front().start>a.front().start);
    unsigned ms=0;for(unsigned i=0;i<a.size();++i){
        CHECK(a[i].phone==b[i].phone&&a[i].ms==b[i].ms);
        CHECK(a[i].start>=50&&a[i].end<=500&&b[i].start>=50&&b[i].end<=500);
        if(i)CHECK(a[i-1].end==a[i].start&&b[i-1].end==b[i].start);
        ms+=a[i].ms;
    }
    CHECK(tract_score_from_espeak("h_@_l_'oU\nD_'e@",64,72,comma,"Hello, there?",100));
    auto d=notes(comma);CHECK(d.size()==a.size()+1);
    CHECK(std::count_if(d.begin(),d.end(),[](auto n){return n.phone=="SIL";})==1);
    std::vector<int16_t> x,y,z;
    CHECK(render_tract_score(statement,x)&&render_tract_score(question,y)&&render_tract_score(statement,z));
    CHECK(x==z&&x!=y&&x.size()==y.size()&&x.size()==ms*20);
    CHECK(std::any_of(x.begin(),x.end(),[](auto v){return std::abs(int(v))>1000;}));
    const auto saved=statement;
    CHECK(!tract_score_from_espeak("h_FAKE",64,72,statement,"Hello",100)&&statement==saved);
    CHECK(!tract_score_from_espeak(phones,64,72,statement,"Hello",101)&&statement==saved);
    for(unsigned pitch:{1u,255u})for(unsigned speed:{1u,255u}){
        CHECK(tract_score_from_espeak(phones,pitch,speed,statement,"Hello there?",100));
        CHECK(render_tract_score(statement,z));
    }
    std::printf("RETRO_PROSODY_PASS statement=%u question=%u exclamation_start=%u duration_ms=%u\n",a.back().end,b.back().end,c.front().start,ms);
}
