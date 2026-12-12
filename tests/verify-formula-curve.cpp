#include "framework/dsp/formula_curve.hpp"
#include "framework/dsp/modulation_matrix.hpp"
#include <cmath>
#include <cstdio>
#include <string>
using namespace hyperdsp;
int main(){
    auto c=compile_formula_curve("sin(2*pi*p)");
    if(!c.valid||std::abs(c.sample(.25)-1.f)>1e-5||std::abs(c.sample(.75)+1.f)>1e-5)return 1;
    for(auto f:{"","sin(","1/0","sqrt(-1)","fac(9)","ncr(9,2)","unknown","p;1","p,1"})
        if(compile_formula_curve(f).valid)return 2;
    if(compile_formula_curve(std::string(257,'1')).valid)return 3;
    if(compile_formula_curve("20").sample(.2)!=1.f)return 4;
    if(compile_formula_curve("floor(4*p)/2-1").sample(.25)!=-.5f)return 5;
    if(compile_formula_curve("0.5").sample(.99)!=.5f)return 6;
    ModulationMatrix matrix;
    RouteConfig r{1,0,4,1,1,10,100,0};r.curve=c;
    matrix.configure(0,48000,r,true);
    for(int n=0;n<48000;++n){
        float v=matrix.next(nullptr,0).sum(0);
        if(std::abs(v-std::sin(2*std::numbers::pi*n/48000))>.0001)return 7;
    }
    r.curve={};matrix.configure(0,48000,r,false);
    if(matrix.active(0)||matrix.next(nullptr,0).sum(0)!=0)return 8;
    std::puts("FORMULA_CURVE_PASS=1");return 0;
}
