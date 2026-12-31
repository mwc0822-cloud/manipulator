#include "../Source/DSP/PitchFormant.h"
#include <iostream>
#include <vector>
#include <numeric>
#include <limits>
#include <chrono>
using namespace formshift;
static int failures=0;
void check(bool ok,const char* label) { std::cout<<(ok?"PASS ":"FAIL ")<<label<<"\n"; if(!ok) ++failures; }
float tone(float hz,int i,double sr) { return std::sin(2*pi*hz*float(double(i)/sr)); }
float amplitude(const std::vector<float>& x,float hz,double sr) {
    double a=0,b=0; int start=int(x.size()/2);
    for(int i=start;i<int(x.size());++i){ double p=2*double(pi)*hz*i/sr; a+=x[i]*std::cos(p); b+=x[i]*std::sin(p); }
    return float(2*std::hypot(a,b)/(x.size()-start));
}
int main() {
    constexpr double sr=48000; PitchFormant d; d.prepare(sr);
    int n=d.latency(); std::cout<<"Latency: "<<n<<" samples ("<<1000*n/sr<<" ms at 48 kHz)\n";
    std::vector<float> x(48000),y(x.size());
    for(int i=0;i<int(x.size());++i) x[i]=0.3f*tone(173,i,sr)+0.1f*tone(831,i,sr);
    float error=0;
    for(int i=0;i<int(x.size());++i){ y[i]=d.tick(x[i],0,0); if(i>=n) error=std::max(error,std::abs(y[i]-x[i-n])); }
    std::cout<<"Neutral max error: "<<error<<"\n"; check(error<1e-5f,"neutral reconstructs delayed input");
    for(float shift:{-24.f,-12.f,7.f,12.f,24.f}) {
        d.reset();
        for(int i=0;i<int(y.size());++i) y[i]=d.tick(0.3f*tone(220,i,sr),shift,0);
        float expected=220*semitoneRatio(shift), a=amplitude(y,expected,sr);
        float best=0,hz=0;
        for(float f=expected*0.94f;f<=expected*1.06f;f+=0.5f) {float b=amplitude(y,f,sr); if(b>best){best=b;hz=f;}}
        std::cout<<"Pitch "<<shift<<": peak "<<hz<<" Hz (target "<<expected<<"), amplitude "<<a<<"\n";
        check(std::abs(hz-expected)<std::max(2.f,expected*0.015f)&&a>0.005f,"pitch expected frequency");
    }
    // Synthetic vowel with harmonic excitation and a broad resonance near 800 Hz.
    for(int i=0;i<int(x.size());++i) {
        float v=0; for(int h=1;h<=40;++h) { float hz=110.f*h; float env=0.1f+std::exp(-0.5f*std::pow((hz-800)/220,2)); v+=0.025f*env*tone(hz,i,sr); } x[i]=v;
    }
    for(float formant:{-7.f,0.f,7.f}) {
        d.reset();
        for(int i=0;i<int(y.size());++i) y[i]=d.tick(x[i],0,formant);
        float low=amplitude(y,550,sr), high=amplitude(y,1320,sr), fundamental=amplitude(y,110,sr);
        std::cout<<"Formant "<<formant<<": 550/1320 ratio "<<low/std::max(high,1e-9f)<<" fundamental "<<fundamental<<"\n";
        check(fundamental>0.0001f,"formant retains fundamental");
        if(formant<0) check(low>high,"downward envelope emphasis");
        if(formant>0) check(high>low,"upward envelope emphasis");
    }
    // Verify independent envelope movement while pitch is already transposed.
    float ratios[2]{};
    for(int mode=0;mode<2;++mode) {
        const float formant=mode==0?-7.f:7.f;
        const float r=semitoneRatio(7);
        d.reset();
        for(int i=0;i<int(y.size());++i) y[i]=d.tick(x[i],7,formant);
        const float fundamental=amplitude(y,110*r,sr);
        const float low=amplitude(y,330*r,sr), high=amplitude(y,880*r,sr);
        ratios[mode]=low/std::max(high,1e-9f);
        std::cout<<"Combined pitch +7/formant "<<formant<<": fundamental "<<fundamental<<", low/high "<<ratios[mode]<<"\n";
        check(fundamental>0.0001f,"combined pitch/formant retains shifted fundamental");
    }
    check(ratios[0]>ratios[1],"formant remains independent during pitch shift");
    bool finite=true; float maxOutput=0;
    d.reset();
    for(int i=0;i<96000;++i) { float v=d.tick(i==100?std::numeric_limits<float>::quiet_NaN():0.2f*tone(180,i,sr),24*std::sin(i*0.0001f),12*std::cos(i*0.0002f)); finite&=std::isfinite(v); maxOutput=std::max(maxOutput,std::abs(v)); }
    check(finite&&maxOutput<10,"automation and nonfinite input remain bounded");
    d.reset(); float silent=0; for(int i=0;i<20000;++i) silent+=std::abs(d.tick(0,12,6)); check(silent==0,"silence");
    for(double rate:{44100.,48000.,88200.,96000.,192000.}) {
        d.prepare(rate); float e=0; int delay=d.latency();
        for(int i=0;i<delay*5;++i){float v=d.tick(tone(440,i,rate),0,0); if(i>=delay) e=std::max(e,std::abs(v-tone(440,i-delay,rate)));}
        check(e<1e-5f,"sample rate neutral reconstruction");
    }
    std::cout<<failures<<" failures\n"; return failures?1:0;
}
