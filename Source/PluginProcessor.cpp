#include "PluginProcessor.h"
#include "PluginEditor.h"

juce::AudioProcessorValueTreeState::ParameterLayout FormShiftAudioProcessor::makeParameters() {
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    const auto add=[&layout](const char* id,const char* name,float min,float max,float step,float initial,const char* unit) {
        layout.add(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{id,1}, name, juce::NormalisableRange<float>{min,max,step}, initial,
            juce::AudioParameterFloatAttributes().withLabel(unit)));
    };
    layout.add(std::make_unique<juce::AudioParameterInt>(
        juce::ParameterID{"pitch",1}, "Transpose", -24,24,0,
        juce::AudioParameterIntAttributes().withLabel("st")));
    add("formant","Formant",-12,12,0.01f,0,"st");
    add("mix","Mix",0,100,0.1f,100,"%");
    add("output","Output",-24,12,0.1f,0,"dB");
    return layout;
}
FormShiftAudioProcessor::FormShiftAudioProcessor()
    : AudioProcessor(BusesProperties().withInput("Input",juce::AudioChannelSet::stereo(),true)
                                      .withOutput("Output",juce::AudioChannelSet::stereo(),true)),
      parameters(*this,nullptr,"FORM_SHIFT_STATE",makeParameters()) {
    pPitch=parameters.getRawParameterValue("pitch");
    pFormant=parameters.getRawParameterValue("formant");
    pMix=parameters.getRawParameterValue("mix");
    pGain=parameters.getRawParameterValue("output");
}
bool FormShiftAudioProcessor::isBusesLayoutSupported(const BusesLayout& b) const {
    const auto out=b.getMainOutputChannelSet();
    return (out==juce::AudioChannelSet::mono() || out==juce::AudioChannelSet::stereo())
        && b.getMainInputChannelSet()==out;
}
void FormShiftAudioProcessor::prepareToPlay(double sr,int) {
    for(auto& e:engine) e.prepare(sr);
    delayLength=engine[0].latency();
    for(auto& d:delay) d.assign(size_t(delayLength),0);
    setLatencySamples(delayLength);
    pitch.reset(sr,0.035); formant.reset(sr,0.035);
    mix.reset(sr,0.015); gain.reset(sr,0.015); bypassMix.reset(sr,0.015);
    pitch.setCurrentAndTargetValue(formshift::transposeTarget(pPitch->load()));
    formant.setCurrentAndTargetValue(pFormant->load());
    mix.setCurrentAndTargetValue(pMix->load()*0.01f);
    gain.setCurrentAndTargetValue(juce::Decibels::decibelsToGain(pGain->load()));
    bypassMix.setCurrentAndTargetValue(1);
    reset();
}
void FormShiftAudioProcessor::reset() {
    for(auto& e:engine) e.reset();
    for(auto& d:delay) std::fill(d.begin(),d.end(),0);
    delayPos=0; inputPeak.store(0); outputPeak.store(0);
}
void FormShiftAudioProcessor::processBlock(juce::AudioBuffer<float>& b,juce::MidiBuffer&) { process(b,false); }
void FormShiftAudioProcessor::processBlockBypassed(juce::AudioBuffer<float>& b,juce::MidiBuffer&) { process(b,true); }
void FormShiftAudioProcessor::process(juce::AudioBuffer<float>& b,bool bypass) {
    juce::ScopedNoDenormals noDenormals;
    const int channels=std::min({2,getTotalNumInputChannels(),b.getNumChannels()});
    for(int c=channels;c<b.getNumChannels();++c) b.clear(c,0,b.getNumSamples());
    if(delayLength<=0) return;
    pitch.setTargetValue(formshift::transposeTarget(pPitch->load(std::memory_order_relaxed)));
    formant.setTargetValue(pFormant->load(std::memory_order_relaxed));
    mix.setTargetValue(pMix->load(std::memory_order_relaxed)*0.01f);
    gain.setTargetValue(juce::Decibels::decibelsToGain(pGain->load(std::memory_order_relaxed)));
    bypassMix.setTargetValue(bypass?0.f:1.f);
    float inMax=0, outMax=0;
    for(int i=0;i<b.getNumSamples();++i) {
        const float p=pitch.getNextValue(), f=formant.getNextValue();
        const float m=mix.getNextValue(), g=gain.getNextValue(), enabled=bypassMix.getNextValue();
        for(int c=0;c<channels;++c) {
            auto* samples=b.getWritePointer(c);
            const float raw=samples[i];
            const float x=std::isfinite(raw)?std::clamp(raw,-32.f,32.f):0.f;
            const float dry=delay[size_t(c)][size_t(delayPos)];
            delay[size_t(c)][size_t(delayPos)]=x;
            const float wet=engine[size_t(c)].tick(x,p,f);
            const float effected=(dry+(wet-dry)*m)*g;
            const float y=dry+(effected-dry)*enabled;
            samples[i]=std::isfinite(y)?y:0.f;
            inMax=std::max(inMax,std::abs(x)); outMax=std::max(outMax,std::abs(samples[i]));
        }
        if(++delayPos==delayLength) delayPos=0;
    }
    // Atomic peak-hold with time-based decay; consumed by GUI timer.
    const float decay=std::exp(-float(b.getNumSamples())/float(std::max(1.0,getSampleRate())*0.18));
    inputPeak.store(std::max(inMax,inputPeak.load(std::memory_order_relaxed)*decay),std::memory_order_relaxed);
    outputPeak.store(std::max(outMax,outputPeak.load(std::memory_order_relaxed)*decay),std::memory_order_relaxed);
}
void FormShiftAudioProcessor::getStateInformation(juce::MemoryBlock& out) {
    if(auto xml=parameters.copyState().createXml()) copyXmlToBinary(*xml,out);
}
void FormShiftAudioProcessor::setStateInformation(const void* data,int size) {
    if(auto xml=getXmlFromBinary(data,size))
        if(xml->hasTagName(parameters.state.getType())) parameters.replaceState(juce::ValueTree::fromXml(*xml));
}
juce::AudioProcessorEditor* FormShiftAudioProcessor::createEditor() { return new FormShiftEditor(*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new FormShiftAudioProcessor(); }
