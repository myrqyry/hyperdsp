#include "framework/dsp/convolution.hpp"
#include <cmath>
#include <cstdio>
#include <vector>
#include <limits>
using namespace hyperdsp;
int main(){
    constexpr unsigned n=8192;
    std::vector<float> ir(4097), input(n), expected(n), left(n), right(n);
    for(unsigned i=0;i<ir.size();++i)ir[i]=.06f*std::cos(i*.12f)*std::exp(-float(i)/1800.0f);
    ir[0]=.8f;
    for(unsigned i=0;i<n;++i)input[i]=.3f*std::sin(i*.071f)+.1f*std::cos(i*.113f);
    for(unsigned i=0;i<n;++i)for(unsigned j=0;j<ir.size()&&j<=i;++j)expected[i]+=input[i-j]*ir[j];
    Convolution c; c.prepare(48000,2,{ir});left=input;
    float* p[]={left.data(),right.data()};c.process(p,2,n,1,1);
    double err=0;for(unsigned i=0;i<n;++i){err=std::max(err,double(std::abs(left[i]-expected[i])));if(std::abs(right[i])>1e-6)return 1;}
    if(err>3e-5)return 2;
    c.prepare(48000,2,{ir});left=input;
    for(unsigned i=0;i<n;){unsigned k=std::min(73u,n-i);float* q[]={left.data()+i,right.data()+i};c.process(q,2,k,1,1);i+=k;}
    for(unsigned i=0;i<n;++i)if(std::abs(left[i]-expected[i])>3e-5)return 3;
    c.prepare(48000,2,{{1.f},{.5f}});left=input;right=input;c.process(p,2,n,1,1);
    for(unsigned i=0;i<n;++i)if(std::abs(left[i]-input[i])>1e-6||std::abs(right[i]-input[i]*.5f)>1e-6)return 4;
    c.prepare(48000,2,{{1.f}});left=input;right=input;c.process(p,2,n,0,1);
    if(left!=input||right!=input)return 5;
    left[0]=std::numeric_limits<float>::quiet_NaN();c.process(p,2,1,1,1);if(!std::isfinite(left[0]))return 6;
    std::printf("CONVOLUTION direct-reference max-error=%g\n",err);
}
