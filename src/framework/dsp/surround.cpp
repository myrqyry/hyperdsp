#include "surround.hpp"

namespace hyperdsp {
bool Surround::process(float*const* p,unsigned n,unsigned frames){
    meter_={};
    if(!active(n)||!p||!frames)return false;
    for(unsigned c=0;c<n;++c)if(!p[c])return false;
    std::array<double,8> squares{};
    for(unsigned i=0;i<frames;++i){
        std::array<float,8> a{};
        const float out=output_.next();
        if(mode_==SurroundMode::Direct){
            for(unsigned c=0;c<n;++c)a[c]=clean(p[c][i]);
        }else{
            const float l=clean(p[0][i]),r=clean(p[1][i]),m=(l+r)*.5f,s=(l-r)*.5f;
            const float delayed=side_delay_[pos_],delayed_mid=mid_delay_[pos_];
            side_delay_[pos_]=s;mid_delay_[pos_]=m;if(++pos_==delay_)pos_=0;
            const float center=center_.next(),spread=spread_.next();
            a[2]=center*m;
            a[3]=lfe_.next()*bass_.run(m,bass_coeff_);
            a[4]=spread*delayed*(n==8?.65f:1.f);a[5]=-a[4];
            if(n==8){a[6]=spread*s*.35f;a[7]=-a[6];}
            if(mode_==SurroundMode::StereoSafe){
                a[0]=l-surround_fold_gain*(a[2]+a[4]+a[6]);
                a[1]=r-surround_fold_gain*(a[2]+a[5]+a[7]);
            }else{
                // Intentional immersive variant: retain common material in
                // the rear, even for mono sources. Not a reconstruction mode.
                a[0]=l-surround_fold_gain*a[2];a[1]=r-surround_fold_gain*a[2];
                const float rear_mid=spread*delayed_mid;
                a[4]+=rear_mid*(n==8?.65f:1.f);a[5]+=rear_mid*(n==8?.65f:1.f);
                if(n==8){a[6]+=spread*m*.35f;a[7]+=spread*m*.35f;}
            }
        }
        const float left=left_.next(),right=right_.next(),front=front_.next(),rear=rear_.next();
        if(mode_==SurroundMode::Immersive){
            a[0]*=left*front;a[1]*=right*front;
            a[2]*=front*std::min(left,right);
            a[4]*=left*rear;a[5]*=right*rear;
            if(n==8){a[6]*=left*rear;a[7]*=right*rear;}
        }
        for(unsigned c=0;c<n;++c){
            float v=a[c]*gain_[c].next()*out;p[c][i]=v;
            meter_.peak[c]=std::max(meter_.peak[c],std::abs(v));squares[c]+=double(v)*v;
        }
    }
    for(unsigned c=0;c<n;++c)meter_.rms[c]=float(std::sqrt(squares[c]/frames));
    return true;
}
}
