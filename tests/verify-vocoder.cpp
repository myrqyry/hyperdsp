#include "framework/dsp/vocoder.hpp"
#include <cmath>
#include <cstdio>
#include <vector>
#include <numbers>
using namespace hyperdsp;
int main(){
    constexpr unsigned rate=48000,n=48000;
    VocoderSettings s;s.bands=24;s.low=150;s.high=6000;s.pitch=100;s.noise=0;
    s.attack=2;s.release=30;s.output_db=0;
    auto measure=[&](double hz){
        Vocoder v;v.apply(VocoderConfig::prepare(rate,s));
        std::vector<float> l(n),r(n,0);
        for(unsigned i=0;i<n;++i)l[i]=.4f*std::sin(2*std::numbers::pi*hz*i/rate);
        float* p[]={l.data(),r.data()};v.process(p,2,n);
        double a=0,b=0,as=0,bs=0,energy=0,right=0;bool finite=true;
        for(unsigned i=n/2;i<n;++i){
            finite&=std::isfinite(l[i])&&std::isfinite(r[i]);
            const double phase=2*std::numbers::pi*i/rate;
            a+=l[i]*std::cos(500*phase);b+=l[i]*std::cos(2000*phase);
            as+=l[i]*std::sin(500*phase);bs+=l[i]*std::sin(2000*phase);
            energy+=l[i]*l[i];right+=r[i]*r[i];
        }
        return std::array<double,5>{std::hypot(a,as),std::hypot(b,bs),energy,right,finite?1.:0.};
    };
    auto low=measure(500),high=measure(2000);
    bool ok=low[0]>4*low[1]&&high[1]>4*high[0]&&low[2]>1&&high[2]>1&&low[3]==0&&high[3]==0&&low[4]&&high[4];
    Vocoder a,b;a.apply(VocoderConfig::prepare(rate,s));b.apply(VocoderConfig::prepare(rate,s));
    std::vector<float> x(n),y(n);
    for(unsigned i=0;i<n;++i)x[i]=y[i]=.3f*std::sin(2*std::numbers::pi*780*i/rate);
    float* p[]={x.data()};a.process(p,1,n);
    for(unsigned i=0;i<n;i+=137){float* q[]={y.data()+i};b.process(q,1,std::min(137u,n-i));}
    const bool fixed_partition=x==y;
    ok=ok&&fixed_partition;
    std::fill(x.begin(),x.end(),0);a.process(p,1,n);
    double tail=0;for(unsigned i=n/2;i<n;++i)tail+=x[i]*x[i];
    ok=ok&&tail<1e-6;
    s.wet=0;Vocoder dry;dry.apply(VocoderConfig::prepare(rate,s));x=y;dry.process(p,1,n);ok=ok&&x==y;
    // Verify musical snapping in cents, not linear-Hz distance.
    auto close=[](float a,float b){return std::abs(a-b)<.8f;};
    bool tuning=close(nearest_note(224,0,0,440),220)&&
        close(nearest_note(235,0,0,440),233.0819f)&&
        close(nearest_note(235,0,1,440),246.9417f)&&
        close(nearest_note(219,0,0,432),216);
    // Independently enumerate scale degrees and check all keys over
    // four octaves, including both sides of every semitone boundary.
    const std::array<std::vector<int>,5> degrees={{{0,1,2,3,4,5,6,7,8,9,10,11},
        {0,2,4,5,7,9,11},{0,2,3,5,7,8,10},{0,2,4,7,9},{0,3,5,7,10}}};
    unsigned scale_cases=0;
    for(unsigned key=0;key<12;++key)for(unsigned scale=0;scale<degrees.size();++scale)
        for(int note=36;note<84;++note)for(double fraction:{-.49,.49}){
            double midi=note+fraction,best=1e9;int expected=0;
            for(int octave=1;octave<9;++octave)for(int degree:degrees[scale]){
                const int candidate=12*octave+int(key)+degree;
                if(std::abs(candidate-midi)<best){best=std::abs(candidate-midi);expected=candidate;}
            }
            const float hz=float(440*std::exp2((midi-69)/12));
            const float actual=nearest_note(hz,key,scale,440);
            tuning=tuning&&std::abs(12*std::log2(actual/440.)+69-expected)<.001;
            ++scale_cases;
        }
    PitchTracker tracker;tracker.reset(rate);
    auto track=[&](float hz){
        for(unsigned i=0;i<rate/2;++i){
            const double p=2*std::numbers::pi*hz*i/rate;
            tracker.push(float(.13*std::sin(p)+.35*std::sin(2*p)+.1*std::sin(3*p)));
        }
        return tracker.hz();
    };
    const float f1=track(224),f2=track(110),f3=track(350);
    tuning=tuning&&close(f1,224)&&close(f2,110)&&close(f3,350);
    for(unsigned i=0;i<rate/2;++i)tracker.push(0);
    tuning=tuning&&tracker.hz()==0;
    s.wet=1;s.pitch_mode=2;s.pitch=100;s.noise=0;s.glide=0;s.scale=0;s.root=0;
    Vocoder tuned;tuned.apply(VocoderConfig::prepare(rate,s));
    for(unsigned i=0;i<n;++i)x[i]=.4f*std::sin(2*std::numbers::pi*224*i/rate);
    tuned.process(p,1,n);
    auto amplitude=[&](double hz){
        double a=0,b=0;
        for(unsigned i=n/2;i<n;++i){double phase=2*std::numbers::pi*hz*i/rate;a+=x[i]*std::cos(phase);b+=x[i]*std::sin(phase);}
        return std::hypot(a,b);
    };
    auto snapped=amplitude(220),fixed=amplitude(200);
    tuning=tuning&&snapped>5*fixed&&snapped>10;
    Vocoder partitioned;partitioned.apply(VocoderConfig::prepare(rate,s));
    for(unsigned i=0;i<n;++i)y[i]=.4f*std::sin(2*std::numbers::pi*224*i/rate);
    for(unsigned i=0;i<n;i+=137){float* q[]={y.data()+i};partitioned.process(q,1,std::min(137u,n-i));}
    const bool tuned_partition=x==y;
    tuning=tuning&&tuned_partition;
    auto mode_amplitude=[&](unsigned mode,float correction,double target){
        auto settings=s;settings.pitch_mode=mode;settings.correction=correction;
        Vocoder v;v.apply(VocoderConfig::prepare(rate,settings));
        for(unsigned i=0;i<n;++i)x[i]=.4f*std::sin(2*std::numbers::pi*224*i/rate);
        v.process(p,1,n);
        return amplitude(target);
    };
    const auto follow=mode_amplitude(1,1,224),uncorrected=mode_amplitude(2,0,224);
    const auto partial=mode_amplitude(2,.5f,std::sqrt(220.*224));
    tuning=tuning&&follow>10&&uncorrected>10&&partial>10;
    std::printf("VOCODER_SCALE_CASES=%u follow=%g correction_zero=%g partial=%g\n",scale_cases,follow,uncorrected,partial);
    uint32_t random=12345;
    for(unsigned i=0;i<rate/2;++i){random^=random<<13;random^=random>>17;random^=random<<5;tracker.push(float(random>>8)/16777216.f-.5f);}
    tuning=tuning&&tracker.hz()==0;
    for(unsigned sr:{8000u,44100u,96000u,192000u}){
        tracker.reset(sr);
        for(unsigned i=0;i<sr/2;++i)tracker.push(.3f*std::sin(2*std::numbers::pi*110*i/sr));
        tuning=tuning&&close(tracker.hz(),110);
    }
    std::printf("VOCODER_TUNING detected=%g/%g/%g snapped=%g fixed=%g pass=%d\n",f1,f2,f3,snapped,fixed,tuning);
    // Independent harmony oscillators: a 220 Hz carrier plus an octave
    // below and a fifth above must produce additional spectral components.
    VocoderSettings chord;chord.pitch=220;chord.bands=24;chord.low=80;chord.noise=0;
    chord.harmony1_interval=-12;chord.harmony2_interval=7;
    chord.harmony1_level=.6f;chord.harmony2_level=.6f;
    auto chord_render=[&](VocoderSettings settings,std::vector<float>& output,bool partition){
        Vocoder v;v.apply(VocoderConfig::prepare(rate,settings));
        const double fifth=220*std::exp2(7./12);
        for(unsigned i=0;i<n;++i){double t=2*std::numbers::pi*i/rate;
            output[i]=.15f*(std::sin(110*t)+std::sin(220*t)+std::sin(fifth*t));}
        if(partition){for(unsigned i=0;i<n;i+=137){float* q[]={output.data()+i};v.process(q,1,std::min(137u,n-i));}}
        else {float* q[]={output.data()};v.process(q,1,n);}
    };
    chord_render(chord,x,false);
    const auto octave=amplitude(110),fifth=amplitude(220*std::exp2(7./12));
    chord_render(chord,y,true);bool harmonies=x==y;
    chord.harmony1_level=chord.harmony2_level=0;
    chord_render(chord,x,false);
    std::printf("HARMONY_BASELINE octave=%g fifth=%g\n",amplitude(110),amplitude(220*std::exp2(7./12)));
    harmonies=harmonies&&octave>5*amplitude(110)&&fifth>5*amplitude(220*std::exp2(7./12))&&octave>10&&fifth>10;
    chord.vibrato_depth=50;chord.vibrato_rate=4;
    chord_render(chord,x,false);
    const auto vibrato=amplitude(224);
    chord.vibrato_depth=0;chord_render(chord,x,false);
    std::printf("VIBRATO_BASELINE=%g\n",amplitude(224));
    harmonies=harmonies&&vibrato>5*amplitude(224)&&vibrato>5;
    std::printf("VOCODER_HARMONY octave=%g fifth=%g vibrato=%g pass=%d\n",octave,fifth,vibrato,harmonies);
    // A third above A in C major is C, but in A major it is C#.
    const float c5=523.2511f,csharp5=554.3653f;
    bool scale_harmony=close(scale_step_note(440,0,1,440,2),c5)&&
        close(scale_step_note(440,9,1,440,2),csharp5)&&
        close(scale_step_note(440,0,1,440,-2),349.2282f)&&
        close(scale_step_note(440,0,1,440,7),880);
    VocoderSettings diatonic;diatonic.pitch=220;diatonic.bands=24;diatonic.low=80;diatonic.noise=0;
    diatonic.harmony_mode=1;diatonic.harmony1_steps=2;diatonic.harmony1_level=1;diatonic.scale=1;
    auto third_render=[&](unsigned root){
        diatonic.root=root;
        Vocoder v;v.apply(VocoderConfig::prepare(rate,diatonic));
        for(unsigned i=0;i<n;++i){double t=2*std::numbers::pi*i/rate;
            x[i]=.15f*(std::sin(220*t)+std::sin(c5*.5*t)+std::sin(csharp5*.5*t));}
        v.process(p,1,n);
        return std::array<double,2>{amplitude(c5*.5),amplitude(csharp5*.5)};
    };
    const auto cmajor=third_render(0),amajor=third_render(9);
    scale_harmony=scale_harmony&&cmajor[0]>5*cmajor[1]&&amajor[1]>5*amajor[0];
    std::printf("VOCODER_SCALE_HARMONY C=%g/%g A=%g/%g pass=%d\n",cmajor[0],cmajor[1],amajor[0],amajor[1],scale_harmony);
    // Custom note mask uses absolute pitch classes. Only C and G are
    // available, regardless of the selected key. Empty masks are bounded.
    bool custom=close(nearest_note(224,9,5,440,0x81),195.9977f)&&
        close(nearest_note(224,9,5,440,0),220)&&
        close(scale_step_note(195.9977f,9,5,440,1,0x81),261.6256f);
    auto customSettings=s;customSettings.scale=5;customSettings.note_mask=0x200; // A only
    Vocoder customVoice;customVoice.apply(VocoderConfig::prepare(rate,customSettings));
    for(unsigned i=0;i<n;++i)x[i]=.4f*std::sin(2*std::numbers::pi*235*i/rate);
    customVoice.process(p,1,n);
    custom=custom&&amplitude(220)>5*amplitude(233.0819)&&amplitude(220)>10;
    std::printf("VOCODER_CUSTOM_NOTES pass=%d\n",custom);
    // A voiced vowel surrogate, high-passed noise consonant and silence.
    // Preserve the vowel spectrum; add broadband excitation only to the
    // consonant. Check actual output energy away from carrier harmonics.
    VocoderSettings articulation;articulation.pitch=220;articulation.noise=0;
    articulation.bands=24;articulation.attack=2;articulation.release=30;
    articulation.consonants=1;
    auto articulate=[&](float amount,bool partition){
        articulation.consonants=amount;
        Vocoder v;v.apply(VocoderConfig::prepare(rate,articulation));
        uint32_t rng=123456;float previous=0;
        for(unsigned i=0;i<n;++i){
            rng^=rng<<13;rng^=rng>>17;rng^=rng<<5;
            float white=float(rng>>8)/16777216.f-.5f;
            x[i]=i<n/3?.3f*std::sin(2*std::numbers::pi*220*i/rate):
                 i<2*n/3?.4f*(white-previous):0.f;
            previous=white;
        }
        std::vector<float> right(n,0);
        auto process=[&](unsigned offset,unsigned length){float* q[]={x.data()+offset,right.data()+offset};v.process(q,2,length);};
        if(partition)for(unsigned i=0;i<n;i+=137)process(i,std::min(137u,n-i));else process(0,n);
        double vowel=0,noise=0,tail=0,leak=0;
        // Difference from a copy delayed by exactly one carrier period:
        // harmonic energy cancels (use 200 Hz below for integral period).
        for(unsigned i=4000;i<14000;++i)vowel+=x[i]*x[i];
        for(unsigned i=20000;i<30000;++i){const double d=x[i]-x[i-240];noise+=d*d;}
        for(unsigned i=44000;i<n;++i)tail+=x[i]*x[i];
        for(float value:right)leak+=value*value;
        return std::array<double,4>{vowel,noise,tail,leak};
    };
    articulation.pitch=200;
    const auto plain=articulate(0,false);
    const auto autoNoise=articulate(1,false);y=x;
    const auto partitionNoise=articulate(1,true);
    bool consonants=x==y&&autoNoise==partitionNoise&&autoNoise[1]>2*plain[1]&&
        std::abs(autoNoise[0]-plain[0])<.01*plain[0]&&autoNoise[2]<.01&&autoNoise[3]==0;
    std::printf("VOCODER_CONSONANTS vowel=%g/%g broadband=%g/%g tail=%g leak=%g pass=%d\n",plain[0],autoNoise[0],plain[1],autoNoise[1],autoNoise[2],autoNoise[3],consonants);
    ok=ok&&consonants;
    ok=ok&&custom;
    ok=ok&&scale_harmony;
    ok=ok&&harmonies;
    ok=ok&&tuning;
    std::printf("VOCODER low=%g/%g high=%g/%g energy=%g/%g tail=%g partition=%d pass=%d\n",low[0],low[1],high[0],high[1],low[2],high[2],tail,int(fixed_partition&&tuned_partition),ok);
    return ok?0:1;
}
