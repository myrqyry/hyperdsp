#include "framework/dsp/convolution.hpp"
#include <cmath>
#include <cstdio>
#include <vector>
#include <limits>
using namespace hyperdsp;
int main(){
    // Empty fftconvolver buffers own no storage; none of these may call
    // memset/memcpy(nullptr, ..., 0), which is UB (UBSan nonnull-attribute).
    {
        fftconvolver::Buffer<float> empty, other;
        empty.setZero();
        empty.copyFrom(other);
        fftconvolver::CopyAndPad<float>(empty, nullptr, 0);
        fftconvolver::Buffer<float> padded(4);
        padded[0] = 1;
        fftconvolver::CopyAndPad<float>(padded, nullptr, 0);
        if (padded[0] != 0 || padded[3] != 0) return 13;
    }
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
    // Matrix order: L->L, L->R, R->L, R->R.
    c.prepare(48000,2,{{.5f},{.25f},{-.125f},{.75f}},true,1);
    left.assign(n,0);right.assign(n,0);left[0]=1;right[1]=1;
    for(unsigned i=0;i<n;){unsigned k=std::min(73u,n-i);float* q[]={left.data()+i,right.data()+i};c.process(q,2,k,1,1);i+=k;}
    for(unsigned i=0;i<n;++i){
        const float l=i==48?.5f:i==49?-.125f:0;
        const float r=i==48?.25f:i==49?.75f:0;
        if(std::abs(left[i]-l)>1e-6||std::abs(right[i]-r)>1e-6)return 7;
    }
    // Null input still advances every route (no history shifted in time).
    c.prepare(48000,2,{{1.f},{0.f,1.f},{0.f},{1.f}},true);
    float v=1;float* first[]={&v,nullptr};c.process(first,2,1,1,1);
    float a=0,b=0;float* second[]={&a,&b};c.process(second,2,1,1,1);
    if(std::abs(a)>1e-6||std::abs(b-1)>1e-6)return 8;
    try{c.prepare(48000,1,{{1.f},{1.f},{1.f},{1.f}},true);return 9;}catch(const std::invalid_argument&){}
    // All four matrix paths exercise head and multiple tail partitions.
    std::vector<std::vector<float>> matrix_ir(4,std::vector<float>(4097));
    for(unsigned c=0;c<4;++c)for(unsigned j=0;j<4097;++j)
        matrix_ir[c][j]=.009f*std::cos(j*(.02f+c*.035f)+c)*std::exp(-float(j)/3000);
    c.prepare(96000,2,matrix_ir,true);
    left=input;for(unsigned i=0;i<n;++i)right[i]=.2f*std::cos(i*.093f);
    const auto matrix_left=left,matrix_right=right;
    for(unsigned i=0;i<n;){unsigned k=std::min(121u,n-i);float* q[]={left.data()+i,right.data()+i};c.process(q,2,k,1,1);i+=k;}
    double matrix_error=0;
    for(unsigned i=0;i<n;++i){
        double l=0,r=0;
        for(unsigned j=0;j<4097&&j<=i;++j){
            l+=matrix_left[i-j]*matrix_ir[0][j]+matrix_right[i-j]*matrix_ir[2][j];
            r+=matrix_left[i-j]*matrix_ir[1][j]+matrix_right[i-j]*matrix_ir[3][j];
        }
        matrix_error=std::max({matrix_error,std::abs(left[i]-l),std::abs(right[i]-r)});
    }
    if(matrix_error>3e-5)return 10;
    // Start at the requested value on a fresh engine; live targets ramp
    // for exactly 10 ms and share the same sample clock across channels.
    auto render_ramp=[](unsigned rate,unsigned partition){
        Convolution processor;processor.prepare(rate,2,{{.5f}});
        float a=.4f,b=.2f;float* warm[]={&a,&b};processor.process(warm,2,1,0,1);
        const unsigned steps=rate/100,frames=steps*2;
        std::vector<float> l(frames,.4f),r(frames,.2f);
        for(unsigned i=0;i<frames;){
            unsigned count=std::min({partition,frames-i,i<steps?steps-i:frames-i});
            float* q[]={l.data()+i,r.data()+i};
            processor.process(q,2,count,1,i<steps?1.f:.25f);
            i+=count;
        }
        double error=std::max(std::abs(a-.4f),std::abs(b-.2f));
        for(unsigned i=0;i<frames;++i){
            const float expected=i<steps?.4f-.2f*float(i+1)/steps:.2f*(1-.75f*float(i-steps+1)/steps);
            error=std::max({error,double(std::abs(l[i]-expected)),double(std::abs(r[i]-.5f*expected))});
        }
        return std::pair{std::move(l),error};
    };
    for(unsigned rate:{32000u,48000u,96000u}){
        const auto one=render_ramp(rate,1),block=render_ramp(rate,73),large=render_ramp(rate,1024);
        std::printf("CONVOLUTION_RAMP rate=%u error=%g,%g,%g\n",rate,one.second,block.second,large.second);
        if(std::max({one.second,block.second,large.second})>1e-5)return 11;
        for(unsigned i=0;i<one.first.size();++i)if(std::abs(one.first[i]-block.first[i])>1e-6||std::abs(one.first[i]-large.first[i])>1e-6)return 12;
    }
    std::printf("CONVOLUTION_MATRIX direct-reference max-error=%g\n",matrix_error);
    std::printf("CONVOLUTION direct-reference max-error=%g\n",err);
}
