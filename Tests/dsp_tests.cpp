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
// Fraction of steady-state power outside the expected harmonics: a regression
// proxy for synthetic voiced pitch artifacts, not a subjective listening score.
double nonHarmonicPower(const std::vector<float>& signal,double fundamental,double sr) {
    const int start=24000, count=int(signal.size())-start;
    double power=0.0, harmonic=0.0;
    for(int i=start;i<int(signal.size());++i) power+=double(signal[i])*signal[i];
    power/=count;
    for(int h=1;h<=50 && fundamental*h<sr*0.48;++h) {
        double a=0.0,b=0.0;
        for(int i=start;i<int(signal.size());++i) {
            const double phase=2.*double(pi)*fundamental*h*i/sr;
            a+=signal[i]*std::cos(phase); b+=signal[i]*std::sin(phase);
        }
        harmonic+=2.*(a*a+b*b)/(double(count)*count);
    }
    return std::max(0.,1.-harmonic/std::max(power,1.e-18));
}
int main() {
    constexpr double sr=48000; PitchFormant d; d.prepare(sr);
    int n=d.latency(); std::cout<<"Latency: "<<n<<" samples ("<<1000*n/sr<<" ms at 48 kHz)\n";
    check(n==256,"48 kHz latency is 256 samples");
    check(transposeTarget(7.49f)==7 && transposeTarget(7.5f)==8 &&
          transposeTarget(-7.5f)==-8 && transposeTarget(100)==24 &&
          transposeTarget(-100)==-24 &&
          transposeTarget(std::numeric_limits<float>::quiet_NaN())==0,
          "transpose target is a whole semitone with safe bounds");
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
    // Former issue: a fictitious DC peak captured the first real harmonic on downward shifts.
    for(float hz:{82.f,110.f,165.f}) {
        d.reset();
        for(int i=0;i<int(y.size());++i) y[i]=d.tick(0.3f*tone(hz,i,sr),-7,0);
        float expected=hz*semitoneRatio(-7), a=amplitude(y,expected,sr);
        float best=0,estimated=0;
        for(float f=expected*0.94f;f<=expected*1.06f;f+=0.25f){
            float b=amplitude(y,f,sr); if(b>best){best=b;estimated=f;}
        }
        std::cout<<"Low note "<<hz<<" Hz, -7 st: "<<estimated<<" Hz (target "<<expected<<") amplitude "<<a<<"\n";
        check(std::abs(estimated-expected)<1.f && a>0.05f,"low-frequency downward tracking");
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
    // Stationary vowel proxies at three fundamentals. Preserve harmonic energy
    // under upward pitch changes instead of generating strong frame-rate sidebands.
    std::vector<float> vowel(96000), shifted(vowel.size());
    for(float f0:{110.f,165.f,220.f}) {
        for(int i=0;i<int(vowel.size());++i) {
            float v=0.f;
            for(int h=1;h<=40;++h) {
                const double hz=double(f0)*h;
                const double env=.08+std::exp(-.5*std::pow((hz-700.)/170.,2))+.65*std::exp(-.5*std::pow((hz-1500.)/280.,2));
                v+=float(.035*env*std::sin(2.*double(pi)*hz*i/sr+.6*h));
            }
            vowel[i]=v;
        }
        for(float pitch:{7.f,12.f}) {
            d.reset();
            for(int i=0;i<int(vowel.size());++i) shifted[i]=d.tick(vowel[i],pitch,0);
            const double nonharm=nonHarmonicPower(shifted,f0*semitoneRatio(pitch),sr);
            std::cout<<"Voiced proxy "<<f0<<" + "<<pitch<<" st: non-harmonic fraction "<<nonharm<<"\n";
            const double threshold=f0==110.f?0.40:f0==165.f?0.20:0.12;
            check(nonharm<threshold,"upward transpose harmonic concentration");
        }
        d.reset();
        for(int i=0;i<int(vowel.size());++i) shifted[i]=d.tick(vowel[i],0,7);
        check(nonHarmonicPower(shifted,f0,sr)<0.03,"upward formant preserves harmonic frequencies");
    }
    // Alternate pitched vowels and unvoiced noise while moving both parameters.
    d.reset();
    unsigned rng=1234567; float peakDynamic=0.f, phase=0.f; bool dynamicFinite=true;
    for(int i=0;i<96000;++i) {
        rng=1664525u*rng+1013904223u;
        const float noise=2.f*float(rng>>8)/16777215.f-1.f;
        const float freq=90.f+260.f*float(i%24000)/24000.f;
        phase=wrap(phase+2*pi*freq/float(sr));
        const float input=(i/4800)%2?0.1f*noise:0.15f*std::sin(phase)+0.1f*std::sin(3*phase)+0.05f*std::sin(5*phase);
        const float out=d.tick(input,12.f*std::sin(float(i)*0.00025f),8.f*std::cos(float(i)*0.00019f));
        dynamicFinite&=std::isfinite(out); peakDynamic=std::max(peakDynamic,std::abs(out));
    }
    check(dynamicFinite&&peakDynamic<3.f,"voiced/unvoiced transitions and automation bounded");
    bool finite=true; float maxOutput=0;
    d.reset();
    for(int i=0;i<96000;++i) { float v=d.tick(i==100?std::numeric_limits<float>::quiet_NaN():0.2f*tone(180,i,sr),24*std::sin(i*0.0001f),12*std::cos(i*0.0002f)); finite&=std::isfinite(v); maxOutput=std::max(maxOutput,std::abs(v)); }
    check(finite&&maxOutput<10,"automation and nonfinite input remain bounded");
    d.reset(); float silent=0; for(int i=0;i<20000;++i) silent+=std::abs(d.tick(0,12,6)); check(silent==0,"silence");
    for(double rate:{44100.,48000.,88200.,96000.,192000.}) {
        d.prepare(rate); float e=0; int delay=d.latency();
        for(int i=0;i<delay*5;++i){float v=d.tick(tone(440,i,rate),0,0); if(i>=delay) e=std::max(e,std::abs(v-tone(440,i-delay,rate)));}
        check(e<1e-5f,"sample rate neutral reconstruction");
        check(double(delay)/rate<0.0065 && double(delay)/rate>=0.0045,"sample rate latency below 6.5 ms");
        d.reset(); float impulseError=0;
        for(int i=0;i<delay*4;++i) {
            const float v=d.tick(i==0?1.f:0.f,0,0);
            impulseError=std::max(impulseError,std::abs(v-(i==delay?1.f:0.f)));
        }
        check(impulseError<1e-5f,"neutral impulse confirms exact reported latency");
    }
    std::cout<<failures<<" failures\n"; return failures?1:0;
}
