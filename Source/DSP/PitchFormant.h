#pragma once
#include <algorithm>
#include <cmath>
#include <complex>
#include <vector>
#include <cstddef>
#include <stdexcept>

namespace formshift {
constexpr float pi = 3.14159265358979323846f;
inline float wrap(float p) noexcept { return std::remainder(p, 2.f*pi); }
inline float semitoneRatio(float s) noexcept { return std::exp2(s/12.f); }
inline float lerp(float a, float b, float t) noexcept { return a + (b-a)*t; }
// The exposed transpose target is discrete; the audio-rate smoother can use fractional values.
inline float transposeTarget(float semitones) noexcept {
    return std::isfinite(semitones) ? std::round(std::clamp(semitones,-24.f,24.f)) : 0.f;
}

// In-place radix-2 FFT; all tables and buffers are created during prepare().
class FFT {
    using C = std::complex<float>;
    std::vector<std::size_t> reverse;
    std::vector<C> twiddle;
public:
    void prepare(std::size_t n) {
        if(n<2 || (n&(n-1))) throw std::invalid_argument("FFT size");
        reverse.resize(n); twiddle.resize(n/2);
        for(std::size_t i=0,j=0;i<n;++i) {
            reverse[i]=j;
            auto bit=n>>1;
            while(bit && (j&bit)) { j^=bit; bit>>=1; }
            j^=bit;
        }
        for(std::size_t i=0;i<n/2;++i) twiddle[i]=std::polar(1.f,-2*pi*float(i)/float(n));
    }
    void run(std::vector<C>& data,bool inverse=false) const noexcept {
        const auto n=reverse.size();
        for(std::size_t i=0;i<n;++i) if(i<reverse[i]) std::swap(data[i],data[reverse[i]]);
        for(std::size_t len=2;len<=n;len*=2) {
            const auto half=len/2, stride=n/len;
            for(std::size_t i=0;i<n;i+=len) for(std::size_t j=0;j<half;++j) {
                const auto w=inverse?std::conj(twiddle[j*stride]):twiddle[j*stride];
                const auto u=data[i+j], v=data[i+j+half]*w;
                data[i+j]=u+v; data[i+j+half]=u-v;
            }
        }
        if(inverse) for(auto& v:data) v/=float(n);
    }
};

// One streaming channel. Fixed latency N/4 samples with asymmetric STFT synthesis.
// Phase-vocoder spectral remapping, with a liftered log-magnitude envelope.
class PitchFormant {
    using C = std::complex<float>;
    FFT fft;
    int n=0, hop=0, bins=0, pos=0, since=0;
    double rate=48000;
    bool first=true, wasUp=false, wasGentle=false;
    float envAlpha=0.f, noiseBlend=0.f;
    std::vector<float> pitchHistory, yin;
    int histPos=0, histCount=0, histSize=0, decim=4, decimCount=0, periodMin=0, periodMax=0, compareLen=0;
    float decimSum=0.f, fundamentalHz=0.f, voiceConfidence=0.f, lockConfidence=0.f, harmonicPhase=0.f;
    double analysisRate=12000.;
    void pushPitchSample(float x) noexcept {
        decimSum+=x;
        if(++decimCount==decim) {
            const float v=decimSum/float(decim);
            pitchHistory[histPos]=pitchHistory[histPos+histSize]=v;
            if(++histPos==histSize) histPos=0;
            histCount=std::min(histCount+1,histSize);
            decimSum=0.f; decimCount=0;
        }
    }
    void detectVoice() noexcept {
        const int maxLag=std::min(periodMax,histCount-compareLen-2);
        if(maxLag<=periodMin+2) {voiceConfidence=0.f; return;}
        const float* latest=pitchHistory.data()+histPos+histSize-1;
        float energy=0.f;
        for(int j=0;j<compareLen;++j) {float x=latest[-j];energy+=x*x;}
        if(energy<1.e-8f) {voiceConfidence=0.f;return;}
        float sum=0.f; yin[0]=1.f;
        for(int lag=1;lag<=maxLag+1;++lag) {
            float d=0.f;
            for(int j=0;j<compareLen;++j) { const float diff=latest[-j]-latest[-(j+lag)]; d+=diff*diff; }
            sum+=d;
            yin[lag]=sum>1.e-10f?d*float(lag)/sum:1.f;
        }
        int best=periodMin;
        for(int i=periodMin;i<=maxLag;++i) if(yin[i]<yin[best]) best=i;
        // Prefer the first sufficiently periodic trough to avoid octave-subharmonic errors.
        for(int i=periodMin;i<=maxLag;++i) if(yin[i]<0.18f && yin[i]<=yin[i-1] && yin[i]<=yin[i+1]) {best=i;break;}
        const float score=std::clamp((0.28f-yin[best])/0.23f,0.f,1.f);
        if(score<0.05f) {voiceConfidence=0.f;return;}
        float tau=float(best);
        const float a=yin[best-1],b=yin[best],c=yin[best+1],den=a-2.f*b+c;
        if(den>1.e-7f) tau+=std::clamp(0.5f*(a-c)/den,-0.5f,0.5f);
        float detected=float(analysisRate)/tau;
        // Smooth minor jitter, but accept a genuine note change quickly.
        if(voiceConfidence>0.25f && fundamentalHz>0.f && std::abs(detected-fundamentalHz)<0.08f*fundamentalHz)
            detected=lerp(fundamentalHz,detected,0.35f);
        fundamentalHz=detected;
        voiceConfidence=score;
    }
    std::vector<float> input, output, window, synthesis, magnitude, angle, lastAngle, omega, envelope, synth, shiftPhase, nextShift, gainMemory, lifter, anchorBins;
    std::vector<C> spectrum, cepstrum, result;
    std::vector<int> nearestPeak, previousPeak;
    float sample(const std::vector<float>& a,float x) const noexcept {
        x=std::clamp(x,0.f,float(bins-1));
        const int i=int(x), j=std::min(i+1,bins-1);
        return lerp(a[i],a[j],x-float(i));
    }
    float envelopeGain(int index,float src,float target,bool gentle) noexcept {
        float delta=sample(envelope,target)-sample(envelope,src);
        if(gentle) {
            // Soft-compress the envelope correction to avoid severe high-frequency
            // boosts / hollows and average successive corrections to reduce flutter.
            constexpr float limit=1.381551f; // 12 dB
            delta=limit*std::tanh(delta/limit);
            gainMemory[index]=wasGentle?lerp(gainMemory[index],delta,envAlpha):delta;
            delta=gainMemory[index];
        } else {
            delta=std::clamp(delta,-2.0723266f,2.0723266f);
            gainMemory[index]=delta;
        }
        float gain=std::exp(delta);
        if(target>float(bins-1)) gain*=std::max(0.f,1.f-(target-float(bins-1))/8.f);
        return gain;
    }
    void frame(float pitch,float formant) noexcept {
        for(int i=0;i<n;++i) spectrum[i]=C(input[(pos+i)&(n-1)]*window[i],0);
        fft.run(spectrum);
        const float binOmega=2*pi/float(n);
        float peak=0;
        for(int k=0;k<bins;++k) {
            magnitude[k]=std::abs(spectrum[k]);
            peak=std::max(peak,magnitude[k]);
            angle[k]=std::arg(spectrum[k]);
            const float expected=binOmega*float(k);
            omega[k]=first ? expected : expected+wrap(angle[k]-lastAngle[k]-expected*float(hop))/float(hop);
            lastAngle[k]=angle[k];
        }
        const float r=semitoneRatio(pitch), f=semitoneRatio(formant);
        const bool unityPitch=std::abs(pitch)<0.0001f;
        const bool unityFormant=std::abs(formant)<0.0001f;
        const bool upward=pitch>0.0001f;
        const bool gentle=upward || formant>0.0001f;
        if(upward!=wasUp) wasGentle=false;
        std::fill(result.begin(),result.end(),C{});
        if(unityPitch && unityFormant) {
            std::copy(spectrum.begin(),spectrum.end(),result.begin()); // exact phase and OLA at neutral
            for(int k=0;k<bins;++k) synth[k]=angle[k];
            noiseBlend=0.f;
        } else if(peak>1.0e-9f) {
            // Real cepstrum: smooth log spectrum with a tapered 1.0–2.0 ms lifter.
            const float floor=std::max(peak*0.0001f,1.0e-10f);
            for(int k=0;k<n;++k) {
                const int m=std::min(k,n-k);
                cepstrum[k]=C(std::log(std::max(magnitude[m],floor)),0);
            }
            fft.run(cepstrum,true);
            for(int k=0;k<n;++k) cepstrum[k]*=lifter[k];
            fft.run(cepstrum);
            for(int k=0;k<bins;++k) envelope[k]=cepstrum[k].real();
            // Assign each bin to its nearest actual spectral peak; DC is not a fictitious peak.
            int previous=-1;
            for(int k=0;k<bins;++k) {
                const bool left=(k==0 || magnitude[k]>=magnitude[k-1]);
                const bool right=(k==bins-1 || magnitude[k]>magnitude[k+1]);
                if(left && right) {
                    if(previous<0) std::fill(nearestPeak.begin(),nearestPeak.begin()+k+1,k);
                    else for(int j=previous;j<=k;++j) {
                        const int dl=j-previous, dr=k-j;
                        nearestPeak[j]=(dl<dr || (dl==dr && magnitude[previous]>=magnitude[k]))?previous:k;
                    }
                    previous=k;
                }
            }
            if(previous<0) previous=0;
            for(int j=previous;j<bins;++j) nearestPeak[j]=previous;
            if(upward) {
                // Translate peak-owned regions rather than stretching every bin.
                // Each translated component retains its original bandwidth.
                const float slope=-1.5f*pi;
                detectVoice();
                if(voiceConfidence>0.25f && fundamentalHz>0.f) {
                    const float coarseBins=fundamentalHz*float(n/rate);
                    double sum=0.0, weights=0.0;
                    for(int p=1;p<bins-1;++p) {
                        if(nearestPeak[p]!=p || magnitude[p]<peak*0.03f) continue;
                        const float inst=omega[p]/binOmega;
                        const int h=std::max(1,int(float(p)/coarseBins+0.5f));
                        if(std::abs(inst-float(h)*coarseBins)>0.18f*coarseBins) continue;
                        const double w=double(magnitude[p])*magnitude[p]*std::min(h,8);
                        sum+=w*double(inst)/double(h)*rate/double(n); weights+=w;
                    }
                    if(weights>1.e-12) fundamentalHz=lerp(fundamentalHz,float(sum/weights),0.95f);
                }
                if(!wasUp) { harmonicPhase=0.f; lockConfidence=0.f; }
                lockConfidence=lerp(lockConfidence,voiceConfidence,0.35f);
                if(fundamentalHz>0.f) harmonicPhase=wrap(harmonicPhase+(r-1.f)*2.f*pi*fundamentalHz/float(rate)*float(hop));
                const float fundamentalBins=fundamentalHz*float(n/rate);
                // Compute one phase/shift per actual peak. Carry the blended phase
                // forward so losing voicing confidence does not abruptly switch phase tracks.
                for(int p=0;p<bins;++p) {
                    if(nearestPeak[p]!=p) continue;
                    const float prior=wasUp?shiftPhase[previousPeak[p]]:0.f;
                    const float individual=std::clamp(omega[p]/binOmega,0.f,float(bins-1));
                    float anchor=individual;
                    float offsetPhase=wrap(prior+(r-1.f)*omega[p]*float(hop));
                    if(p>0 && fundamentalBins>0.f && lockConfidence>0.f) {
                        const int h=std::max(1,int(float(p)/fundamentalBins+0.5f));
                        const float locked=float(h)*fundamentalBins;
                        const float distance=std::abs(individual-locked)/fundamentalBins;
                        const float fit=std::clamp((0.45f-distance)/0.25f,0.f,1.f);
                        const float strength=std::clamp((lockConfidence-0.3f)/0.5f,0.f,1.f)*fit;
                        anchor=lerp(individual,locked,strength);
                        offsetPhase=wrap(offsetPhase+strength*wrap(float(h)*harmonicPhase-offsetPhase));
                    }
                    anchorBins[p]=anchor;
                    nextShift[p]=offsetPhase;
                }
                for(int j=0;j<bins;++j) {
                    const int p=nearestPeak[j];
                    const float shift=(r-1.f)*anchorBins[p];
                    const float dest=float(j)+shift;
                    if(dest>float(bins-1)) continue;
                    const float gain=envelopeGain(j,float(j),dest/f,true);
                    const float mag=magnitude[j]*gain;
                    const int lo=int(dest);
                    const float alpha=dest-float(lo);
                    const float phase=angle[j]+nextShift[p];
                    // Window-origin correction aligns both interpolation contributions.
                    result[lo]+=std::polar(mag*(1.f-alpha),phase+slope*(float(lo)-dest));
                    if(lo+1<bins) result[lo+1]+=std::polar(mag*alpha,phase+slope*(float(lo+1)-dest));
                }
                std::copy(nextShift.begin(),nextShift.end(),shiftPhase.begin());
                std::copy(nearestPeak.begin(),nearestPeak.end(),previousPeak.begin());
            } else {
                // Update phase of each output bin; mapped peak phases anchor neighboring bins.
                if(!unityPitch) for(int k=0;k<bins;++k) {
                    const float src=float(k)/r;
                    if(src>float(bins-1)) { synth[k]=0; continue; }
                    const int j=std::min(int(src),bins-1);
                    const int p=nearestPeak[std::min(int(src+0.5f),bins-1)];
                    if(first) synth[k]=angle[j];
                    else synth[k]=wrap(synth[k]+omega[p]*r*float(hop));
                }
                for(int k=0;k<bins;++k) {
                    const float src=float(k)/r;
                    if(src>float(bins-1)) { synth[k]=0; continue; }
                    const float mag=sample(magnitude,src);
                    const float target=float(k)/f;
                    // Envelope compensation: bound gain and fade where input has no spectral support.
                    const float gain=envelopeGain(k,src,target,gentle);
                    float phase=angle[k];
                    if(unityPitch) synth[k]=phase;
                    else {
                        const int j=std::min(int(src+0.5f),bins-1);
                        const int p=nearestPeak[j];
                        const int kp=std::clamp(int(float(p)*r+0.5f),0,bins-1);
                        // Place locked phase relationships at the asymmetric window peak (3N/4).
                        const float phaseSlope=-1.5f*pi;
                        const float residual=wrap(angle[j]-angle[p]-phaseSlope*float(j-p));
                        phase=wrap(synth[kp]+phaseSlope*float(k-kp)+residual);
                    }
                    result[k]=std::polar(mag*gain,phase);
                }
            }
            if(gentle) {
                // Keep high-frequency unvoiced consonants from being strongly repitched.
                // A spectral-flatness gate prevents mixing the dry voiced fundamental.
                float sum=0.f, logSum=0.f;
                const int lo=std::clamp(int(3500.*n/rate),1,bins-1);
                const int hi=std::clamp(int(10000.*n/rate),lo,bins-1);
                for(int k=lo;k<=hi;++k) {
                    const float m=std::max(magnitude[k],floor);
                    sum+=m; logSum+=std::log(m);
                }
                const float count=float(hi-lo+1);
                const float flat=std::exp(logSum/count)/std::max(sum/count,1.e-10f);
                const float active=std::clamp((sum/count)/(peak*0.015f),0.f,1.f);
                const float target=0.8f*active*std::clamp((flat-0.38f)/0.38f,0.f,1.f)*(upward?1.f-voiceConfidence:1.f);
                noiseBlend=lerp(noiseBlend,target,envAlpha);
                for(int k=lo;k<bins;++k) {
                    const float hz=float(k)*float(rate/n);
                    const float t=std::clamp((hz-3500.f)/3000.f,0.f,1.f);
                    const float dry=noiseBlend*t*t*(3.f-2.f*t);
                    result[k]=result[k]*(1.f-dry)+spectrum[k]*dry;
                }
            } else noiseBlend=0.f;
            if(upward) for(int k=0;k<bins;++k) synth[k]=std::arg(result[k]);
            result[0]=C(result[0].real(),0);
            result[n/2]=C(result[n/2].real(),0);
            for(int k=1;k<n/2;++k) result[n-k]=std::conj(result[k]);
        } else {
            for(int k=0;k<bins;++k) synth[k]=angle[k];
            noiseBlend=0.f;
        }
        first=false;
        wasUp=upward && peak>1.e-9f; wasGentle=gentle && peak>1.e-9f;
        fft.run(result,true);
        // Only synthesize the trailing quarter of each N-sample frame.
        // The precomputed analysis*synthesis products sum to unity at hop=N/8.
        // Mapping i=3N/4 to the next output sample gives exactly N/4 samples of delay.
        for(int i=3*n/4;i<n;++i) {
            const float v=result[i].real()*synthesis[i];
            if(std::isfinite(v)) output[(pos+i-3*n/4)&(n-1)]+=v;
        }
    }
public:
    void prepare(double sampleRate) {
        rate=sampleRate;
        // Analysis remains 1024 samples at 44.1/48 kHz; reported latency is 256.
        decim=std::max(1,int(std::round(rate/12000.)));
        analysisRate=rate/decim;
        periodMin=std::max(2,int(analysisRate/650.));
        periodMax=int(analysisRate/65.);
        compareLen=int(analysisRate*0.012);
        histSize=periodMax+compareLen+8;
        pitchHistory.assign(2*histSize,0.f);
        yin.assign(periodMax+2,1.f);
        n=1024;
        while(double(n)/rate<0.018 && n<8192) n*=2;
        hop=n/8; bins=n/2+1;
        fft.prepare(n);
        input.assign(n,0); output.assign(n,0); window.resize(n);
        magnitude.assign(bins,0); angle.assign(bins,0); lastAngle.assign(bins,0);
        omega.assign(bins,0); envelope.assign(bins,0); synth.assign(bins,0);
        nearestPeak.assign(bins,0); previousPeak.assign(bins,0);
        shiftPhase.assign(bins,0.f); nextShift.assign(bins,0.f); gainMemory.assign(bins,0.f); anchorBins.assign(bins,0.f);
        envAlpha=1.f-std::exp(-float(hop)/(float(rate)*0.012f));
        lifter.resize(n);
        for(int k=0;k<n;++k) {
            const float q=float(std::min(k,n-k))/float(rate);
            lifter[k]=q<=0.001f?1.f:q>=0.002f?0.f:0.5f+0.5f*std::cos(pi*(q-0.001f)/0.001f);
        }
        spectrum.assign(n,{}); cepstrum.assign(n,{}); result.assign(n,{});
        // Raised-cosine attack over 3/4 frame and decay over 1/4 frame.
        for(int i=0;i<n;++i) {
            const double x=i<3*n/4?double(i)/double(3*n/4):double(n-i)/double(n/4);
            const double a=std::sin(0.5*3.14159265358979323846*x);
            window[i]=float(a*a);
        }
        // Normalize the trailing-quarter product windows to exact unity overlap-add.
        synthesis.assign(n,0.f);
        // Normalize the two overlapping trailing blocks, with a gradual attack.
        // Weight toward the earlier, stronger analysis samples to limit late gain.
        const int start=3*n/4;
        for(int i=0;i<hop;++i) {
            const int a=start+i,b=start+hop+i;
            const double taper=std::sin(0.5*3.14159265358979323846*double(i)/hop);
            const double w1=double(window[a])*window[a]*taper*taper;
            const double w2=double(window[b])*window[b];
            const double denom=w1+w2;
            synthesis[a]=float(w1/(denom*window[a]));
            synthesis[b]=float(w2/(denom*window[b]));
        }
        reset();
    }
    void reset() noexcept {
        std::fill(input.begin(),input.end(),0); std::fill(output.begin(),output.end(),0);
        std::fill(lastAngle.begin(),lastAngle.end(),0); std::fill(synth.begin(),synth.end(),0);
        std::fill(shiftPhase.begin(),shiftPhase.end(),0.f);
        std::fill(gainMemory.begin(),gainMemory.end(),0.f);
        std::fill(previousPeak.begin(),previousPeak.end(),0);
        std::fill(pitchHistory.begin(),pitchHistory.end(),0.f);
        histPos=histCount=decimCount=0; decimSum=0.f; fundamentalHz=voiceConfidence=lockConfidence=harmonicPhase=0.f;
        pos=since=0; first=true; wasUp=wasGentle=false; noiseBlend=0.f;
    }
    int latency() const noexcept { return n/4; }
    float tick(float x,float pitch,float formant) noexcept {
        if(n==0) return 0;
        x=std::isfinite(x)?std::clamp(x,-32.f,32.f):0.f;
        pitch=std::isfinite(pitch)?std::clamp(pitch,-24.f,24.f):0.f;
        formant=std::isfinite(formant)?std::clamp(formant,-12.f,12.f):0.f;
        const float y=output[pos]; output[pos]=0;
        input[pos]=x;
        pushPitchSample(x);
        if(++pos==n) pos=0;
        if(++since==hop) { since=0; frame(pitch,formant); }
        return std::isfinite(y)?y:0.f;
    }
};
}
