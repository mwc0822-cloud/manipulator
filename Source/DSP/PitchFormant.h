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

// One streaming channel. Fixed latency N/2 samples with asymmetric STFT synthesis.
// Phase-vocoder spectral remapping, with a liftered log-magnitude envelope.
class PitchFormant {
    using C = std::complex<float>;
    FFT fft;
    int n=0, hop=0, bins=0, pos=0, since=0;
    double rate=48000;
    bool first=true;
    std::vector<float> input, output, window, synthesis, magnitude, angle, lastAngle, omega, envelope, synth;
    std::vector<C> spectrum, cepstrum, result;
    std::vector<int> nearestPeak;
    float sample(const std::vector<float>& a,float x) const noexcept {
        x=std::clamp(x,0.f,float(bins-1));
        const int i=int(x), j=std::min(i+1,bins-1);
        return lerp(a[i],a[j],x-float(i));
    }
    void frame(float pitch,float formant) noexcept {
        for(int i=0;i<n;++i) spectrum[i]=C(input[(pos+i)%n]*window[i],0);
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
        std::fill(result.begin(),result.end(),C{});
        if(unityPitch && unityFormant) {
            std::copy(spectrum.begin(),spectrum.end(),result.begin()); // exact phase and OLA at neutral
            for(int k=0;k<bins;++k) synth[k]=angle[k];
        } else if(peak>1.0e-9f) {
            // Real cepstrum: smooth log spectrum with a tapered 1.0–2.0 ms lifter.
            const float floor=std::max(peak*0.0001f,1.0e-10f);
            for(int k=0;k<n;++k) {
                const int m=std::min(k,n-k);
                cepstrum[k]=C(std::log(std::max(magnitude[m],floor)),0);
            }
            fft.run(cepstrum,true);
            for(int k=0;k<n;++k) {
                const float q=float(std::min(k,n-k))/float(rate);
                const float w=q<=0.001f?1.f:q>=0.002f?0.f:0.5f+0.5f*std::cos(pi*(q-0.001f)/0.001f);
                cepstrum[k]*=w;
            }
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
                const float delta=std::clamp(sample(envelope,target)-sample(envelope,src),-2.0723266f,2.0723266f);
                float gain=std::exp(delta);
                if(target>float(bins-1)) gain*=std::max(0.f,1.f-(target-float(bins-1))/8.f);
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
            result[0]=C(result[0].real(),0);
            result[n/2]=C(result[n/2].real(),0);
            for(int k=1;k<n/2;++k) result[n-k]=std::conj(result[k]);
        } else {
            for(int k=0;k<bins;++k) synth[k]=angle[k];
        }
        first=false;
        fft.run(result,true);
        // Only synthesize the trailing half of each N-sample frame.
        // The analysis*synthesis window product is a periodic Hann of length N/2,
        // so two overlapping products sum to unity (hop=N/4).
        // Mapping i=N/2 to the next output sample gives exactly N/2 samples of delay.
        for(int i=n/2;i<n;++i) {
            const float v=result[i].real()*synthesis[i];
            if(std::isfinite(v)) output[(pos+i-n/2)%n]+=v;
        }
    }
public:
    void prepare(double sampleRate) {
        rate=sampleRate;
        // Analysis uses 1024 samples at 44.1/48 kHz; reported latency is only 512.
        n=1024;
        while(double(n)/rate<0.018 && n<8192) n*=2;
        hop=n/4; bins=n/2+1;
        fft.prepare(n);
        input.assign(n,0); output.assign(n,0); window.resize(n);
        magnitude.assign(bins,0); angle.assign(bins,0); lastAngle.assign(bins,0);
        omega.assign(bins,0); envelope.assign(bins,0); synth.assign(bins,0);
        nearestPeak.assign(bins,0);
        spectrum.assign(n,{}); cepstrum.assign(n,{}); result.assign(n,{});
        // Raised-cosine attack over 3/4 frame and decay over 1/4 frame.
        for(int i=0;i<n;++i) {
            const double x=i<3*n/4?double(i)/double(3*n/4):double(n-i)/double(n/4);
            const double a=std::sin(0.5*3.14159265358979323846*x);
            window[i]=float(a*a);
        }
        // Trailing-half Hann divided by analysis window gives exact COLA normalization.
        synthesis.assign(n,0.f);
        for(int i=n/2;i<n;++i) {
            constexpr double piD=3.14159265358979323846;
            const double b=std::sin(2*piD*double(i-n/2)/n);
            synthesis[i]=float(b*b/window[i]);
        }
        reset();
    }
    void reset() noexcept {
        std::fill(input.begin(),input.end(),0); std::fill(output.begin(),output.end(),0);
        std::fill(lastAngle.begin(),lastAngle.end(),0); std::fill(synth.begin(),synth.end(),0);
        pos=since=0; first=true;
    }
    int latency() const noexcept { return n/2; }
    float tick(float x,float pitch,float formant) noexcept {
        if(n==0) return 0;
        x=std::isfinite(x)?std::clamp(x,-32.f,32.f):0.f;
        pitch=std::isfinite(pitch)?std::clamp(pitch,-24.f,24.f):0.f;
        formant=std::isfinite(formant)?std::clamp(formant,-12.f,12.f):0.f;
        const float y=output[pos]; output[pos]=0;
        input[pos]=x;
        if(++pos==n) pos=0;
        if(++since==hop) { since=0; frame(pitch,formant); }
        return std::isfinite(y)?y:0.f;
    }
};
}
